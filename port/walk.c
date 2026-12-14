// Stage 5: our own walk of the scene (docs/plan-60fps-big-city.md). The game prepares each frame in Scene::Prepare
// (0x5CEB70): skeletons (0x666A60), the bounds of models that reported a change (0x5D0000), then a visitor walks a
// loose quadtree of the top-level models and turns every visible geometry entry into a 64-byte item per view (main
// and shadow camera), put in buckets that are sorted and handed to the draw loop (0x65F200). Nothing of that output
// is kept between frames, though in a still city almost all of it repeats.
//
// The hooks: port/patch_runtime.py lists game functions of the walk that our code may wrap or replace; port_hooks
// switches each on at run time. Off, they cost one load at those functions' starts.
//
// TRACE=walk measures, every 60 frames: the time of each part of the preparing, the models queued for new bounds,
// skeleton updates, objects and cells visited, items emitted (and how many under an animated model), and how many
// of the items handed to the draw loop are byte for byte the same as in the frame before, at the same place or
// anywhere in that view.
//
// All three below are on unless their variable says otherwise: =0 gives the game's own code back.
//
// Culling (WALK_CULL): each node of the walk is tested against each view (0x5BE450: camera, node, plane mask), through
// five virtual calls down to an SSE test of the node's box against the frustum's planes. Ours does the same sums in the
// same order, in single precision without fused multiply-adds, so it decides bit for bit as the game does, for the
// classes it knows: any other camera, node or box class, a node whose world or bounds are marked changed (the game
// updates it first), or a camera whose frustum must be refreshed, goes the game's way. WALK_CULL=1 uses ours,
// =0 the game's, =alt ours every other frame (with TRACE=walk, paused frames then compare our walk's output with the game's, and the
// first difference is logged), =check runs both at every test and logs any difference.
//
// Visits (WALK_VISIT): the visitor's functions for groups, transforms, skeletal models and geometry nodes (0x6618B0,
// 0x661C40, 0x661B10, 0x661260) and its loop over children (0x66DB90), done here. They keep the visitor's state where
// the game keeps it, in its stacks in game memory (view masks, world matrices, bounds, each view's plane masks and
// light scopes), so a class we don't know goes through the game's own visit and comes back to ours for its children.
// What lies below a geometry entry (attribute sets, renderables, the items and their buckets) is still the game's.
// WALK_VISIT=1 uses ours, =0 the game's, =alt ours every other frame (checked as for culling).
//
// Items (WALK_ITEMS, with WALK_VISIT): below a geometry entry, the attribute set (0x662C20) and its attributes fill an
// item per view, the renderable's visit (0x666510, 0x666450, 0x6665D0) asks each view's camera whether it takes it,
// and the emit (0x6662B0) sets its world matrix, distance to the camera and instancing key, finds its bucket (the
// game's, 0x665F10 and 0x6661B0, the first time in a walk), picks its two nearest point lights (0x6A2B90) and adds it to the bucket.
#include "port.h"
#include <time.h>
#pragma clang fp contract(off)              // the game's sums are separate multiplies and adds: no fused ones here

port_hook_t port_hooks[PORT_NHOOKS];
int port_hook_pass;
extern uint32_t port_frames;                // d3d9.c

void sub_005CEB70(void); void sub_005D0000(void); void sub_0065ECF0(void); void sub_0065F200(void); void sub_00666A60(void);
void sub_00661B10(void); void sub_005BE450(void);
void sub_00606640(void); void sub_00606670(void); void sub_00626EB0(void); void sub_0065FC00(void); void sub_00666790(void);
void sub_006610F0(void); void sub_005EEFC0(void); void sub_0066DB90(void);
void sub_0065ED80(void); void sub_00665F10(void); void sub_006661B0(void); void sub_006A2B90(void); void sub_00663920(void);
recomp_func_t recomp_lookup(uint32_t va); recomp_func_t recomp_lookup_import(uint32_t va);
static uint32_t animated_depth;

// Calls a game function from ours: arguments, a return address, ecx; the stack as it was afterwards, whoever pops.
static uint32_t gcall4(recomp_func_t f, uint32_t ecx, int n, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    uint32_t sp = g_esp;
    if (n > 3) g_esp -= 4, MEM32(g_esp) = a3;
    if (n > 2) g_esp -= 4, MEM32(g_esp) = a2;
    if (n > 1) g_esp -= 4, MEM32(g_esp) = a1;
    if (n > 0) g_esp -= 4, MEM32(g_esp) = a0;
    g_esp -= 4; MEM32(g_esp) = RECOMP_RETADDR;
    g_ecx = ecx; f();
    g_esp = sp;
    return g_eax;
}
static uint32_t gcall(recomp_func_t f, uint32_t ecx, int n, uint32_t a0, uint32_t a1, uint32_t a2) { return gcall4(f, ecx, n, a0, a1, a2, 0); }
static recomp_func_t fn_at(uint32_t va) {   // a virtual function's translation
    static struct { uint32_t va; recomp_func_t f; } c[1024];
    unsigned i = (va >> 4) & 1023;
    if (c[i].va != va) {
        recomp_func_t f = recomp_lookup(va);
        if (!f) f = recomp_lookup_import(va);
        if (!f) { port_log("walk: no translated function at %08X", va); abort(); }
        c[i].va = va; c[i].f = f;
    }
    return c[i].f;
}

static float F(uint32_t a) { uint32_t u = MEM32(a); float f; memcpy(&f, &u, 4); return f; }

// ---- Culling
static int cull_mode;                       // 0 the game's, 1 ours, 2 ours on odd frames, 3 both, compared
static uint64_t cull_ours, cull_game, cull_differ;

// The game's test of node against camera: -1 when the game must do it, else visible or not; *write and *mask_out tell
// whether and what the game writes to the plane mask (only when the box is tested and not outside).
static int cull(uint32_t cam, uint32_t node, int has_pm, uint32_t pm_in, uint32_t *mask_out, int *write) {
    *write = 0;
    uint32_t cvt = MEM32(cam), nvt = MEM32(node), s9 = MEM32(cvt + 9 * 4);
    if (s9 != 0x5BE830 && s9 != 0x86C3C0) return -1;                       // slot 9: PerspectiveCamera's, ShadowCamera's jumps to it
    if (MEM32(nvt + 12 * 4) != 0x606370 || MEM32(nvt + 7 * 4) != 0x6062F0) return -1;   // "changed?": bit 1, then bit 0 of +0x1A
    if (MEM8(node + 0x1A) & 3) return -1;                                   // changed: the game brings it up to date first
    uint32_t s14 = MEM32(nvt + 14 * 4), b;                                  // the node's bounds
    if (s14 == 0x5CD140) b = MEM32(node + 0x20); else if (s14 == 0x5EF060) b = MEM32(node + 0x30); else return -1;
    if (MEM32(cvt + 12 * 4) != 0x5BE530) return -1;
    uint32_t bvt = MEM32(b);
    if (MEM32(bvt + 37 * 4) != 0x62C640 || MEM32(bvt + 6 * 4) != 0x62C920) return -1;   // BoundingAABox
    if (!MEM8(b + 0x28)) return 1;                                          // no box: visible
    uint32_t s78 = MEM32(cvt + 78 * 4);                                     // frustum to be refreshed?
    if (s78 == 0x5E5C80 ? MEM8(cam + 0x204) : s78 == 0x86C3D0 ? MEM8(cam + 0x39C) : 1) return -1;
    if (MEM32(cvt + 59 * 4) != 0x5E6230) return -1;                         // the frustum, at +0x198
    uint32_t fr = cam + 0x198, last = MEM32(fr + 4), planes = MEM32(fr);
    uint32_t mask = has_pm ? pm_in : 0xFFFFFFFFu;
    if (!(mask & (0xFFFFFFFFu >> ((31 - last) & 31)))) return 1;           // inside every plane already
    float B[4], A[4];
    for (int l = 0; l < 4; l++) B[l] = F(b + 8 + 4 * l), A[l] = F(b + 0x18 + 4 * l);
    for (int i = 0; i < (int)(last + 1); i++) {
        uint32_t bit = 1u << (i & 31);
        if (!(mask & bit)) continue;
        uint32_t p = planes + 32 * i;
        float P[4], S[4], c1[4], c2[4];                                     // the plane, and which corner to take per axis
        for (int l = 0; l < 4; l++) P[l] = F(p + 4 * l), S[l] = F(p + 16 + 4 * l);
        for (int l = 0; l < 4; l++) {
            float t = 1.0f - S[l];
            c1[l] = t * B[l] + S[l] * A[l];
            c2[l] = t * A[l] + S[l] * B[l];
        }
        float d1 = (c1[2] * P[2] + c1[0] * P[0]) + (c1[3] * P[3] + c1[1] * P[1]);
        float d2 = (c2[2] * P[2] + c2[0] * P[0]) + (c2[3] * P[3] + c2[1] * P[1]);
        if (d1 < 0) return 0;                                               // wholly outside this plane
        if (!(d2 < 0)) mask &= ~bit;                                        // wholly inside: children needn't test it
    }
    *write = 1; *mask_out = mask; return 1;
}

static int hook_cull(void) {
    if (cull_mode == 2 && !(port_frames & 1)) return 0;
    uint32_t cam = g_ecx, node = MEM32(g_esp + 4), pm = MEM32(g_esp + 8), m;
    int w, v = cull(cam, node, pm != 0, pm ? MEM32(pm) : 0, &m, &w);
    if (v < 0) { cull_game++; return 0; }
    cull_ours++;
    if (cull_mode == 3) {
        uint32_t before = pm ? MEM32(pm) : 0;
        port_hook_pass = 1; sub_005BE450();
        uint32_t gv = g_eax & 0xFF, after = pm ? MEM32(pm) : 0;
        if (gv != (uint32_t)v || after != (w ? m : before))
            if (cull_differ++ < 10) port_log("walk: cull of node %08X by camera %08X: the game says %u, mask %08X; ours %d, mask %08X", node, cam, gv, after, v, w ? m : before);
        return 1;
    }
    if (w && pm) MEM32(pm) = m;
    g_eax = (uint32_t)v; g_esp += 12;                                       // ret 8
    return 1;
}

enum { VIRTUAL_GROUP = 0xD1A0E0, VG_FIRST = 0xD1A114, VG_END = 0xD1A118 };

// ---- Visits
enum { DLV_VTABLE = 0x9AEC14 };             // DisplayListVisitor's own table: a subclass would have another
static int visit_mode, tracing, item_mode;                      // 0 the game's, 1 ours, 2 ours on odd frames
static uint64_t visits_ours;
static uint64_t vg_ranges, vg_objects;     // TRACE=walk: the quadtree cells' object ranges, counted here when ours
static int ours_now(void) { return visit_mode == 1 || (visit_mode == 2 && (port_frames & 1)); }

// A game vector {ptr, top, cap} whose top starts at -1: room made as the game does, then one more entry.
static uint32_t spush(uint32_t s, recomp_func_t grow) {
    uint32_t top = MEM32(s + 4);
    if (MEM32(s + 8) < top + 2) gcall(grow, s, 2, top + 2, top, 0);
    MEM32(s + 4) = top + 1;
    return MEM32(s) + 4 * (top + 1);        // the new entry (4 bytes; the light scopes compute their own)
}
static uint32_t stop(uint32_t s) { return MEM32(MEM32(s) + 4 * MEM32(s + 4)); }

static int changed(uint32_t node) {         // slot 12
    uint32_t vt = MEM32(node), s = MEM32(vt + 12 * 4);
    if (s == 0x606370) {
        if (MEM8(node + 0x1A) & 2) return 1;
        uint32_t s7 = MEM32(vt + 7 * 4);
        if (s7 == 0x6062F0) return MEM8(node + 0x1A) & 1;
        return gcall(fn_at(s7), node, 0, 0, 0, 0) & 0xFF;
    }
    if (s == 0x599620) return 0;
    return gcall(fn_at(s), node, 0, 0, 0, 0) & 0xFF;
}
static uint32_t bounds_of(uint32_t node) {  // slot 14
    uint32_t s = MEM32(MEM32(node) + 14 * 4);
    if (s == 0x5CD140) return MEM32(node + 0x20);
    if (s == 0x5EF060) return MEM32(node + 0x30);
    if (s == 0x65D360) return MEM32(node + 0x3C);
    return gcall(fn_at(s), node, 0, 0, 0, 0);
}
static int needs_update(uint32_t node) {    // slot 20
    uint32_t s = MEM32(MEM32(node) + 20 * 4);
    if (s == 0x6063B0) return (MEM8(node + 0x1A) & 4) != 0;
    if (s == 0x599620) return 0;
    return gcall(fn_at(s), node, 0, 0, 0, 0) & 0xFF;
}
static void set_mask(uint32_t node, uint32_t m) {   // slot 21; a group seen no more hides its children
    uint32_t s = MEM32(MEM32(node) + 21 * 4);
    if (s == 0x606440) { MEM32(node + 0x10) = m; return; }
    if (s == 0x5CD710) {
        if (MEM32(node + 0x10) && !m)
            for (uint32_t p = MEM32(node + 0x28); p != MEM32(node + 0x2C); p += 4) set_mask(MEM32(p), 0);
        MEM32(node + 0x10) = m; return;
    }
    gcall(fn_at(s), node, 1, m, 0, 0);
}
static uint32_t world_of(uint32_t node) {   // 0x606670: the world matrix, brought up to date first if marked
    uint32_t vt = MEM32(node);
    if (MEM32(vt + 7 * 4) == 0x6062F0 && MEM32(vt + 22 * 4) == 0x605500 && !(MEM8(node + 0x1A) & 1)) return node + 0x80;
    return gcall(sub_00606670, node, 0, 0, 0, 0);
}

static void light_push(uint32_t view) {     // 0x65EA20: a light scope of 16-byte records {hash, points, spots, suns}
    uint32_t s = view + 0x3C, top = MEM32(s + 4);
    if (MEM32(s + 8) < top + 2) gcall(sub_0065FC00, s, 2, top + 2, top, 0);
    MEM32(s + 4) = ++top;
    uint32_t r = MEM32(s) + 16 * top;
    MEM32(r) = top == 0 ? 0x811C9DC5u : MEM32(r - 16);
    MEM32(r + 4) = 0; MEM32(r + 8) = 0; MEM32(r + 12) = 0;
}

// One view's test of a node (0x661490 groups, 0x661400 skeletal models, 0x660590 geometry nodes): the mask without
// view j if the node is outside; else its plane mask pushed, and for groups a light scope.
enum { K_GROUP, K_TRANSFORM, K_SKELETAL, K_GEOMETRY };
static uint32_t view_cull(uint32_t vis, uint32_t node, uint32_t j, uint32_t m, int kind) {
    uint32_t view = vis + 0x198 + 0x158 * j, ps = view + 8, pm = stop(ps);
    if (pm) {
        uint32_t out; int w, v = cull(MEM32(view + 4), node, 1, pm, &out, &w);
        if (v < 0) {                        // the game's test, given a mask in game memory
            cull_game++;
            g_esp -= 4; uint32_t at = g_esp; MEM32(at) = pm;
            v = gcall(sub_005BE450, MEM32(view + 4), 2, node, at, 0) & 0xFF;
            pm = MEM32(at); g_esp += 4;
        } else {
            cull_ours++;
            if (w) pm = out;
        }
        if (!v) return m & ~(1u << j);
    }
    MEM32(spush(ps, sub_00626EB0)) = pm;
    if (kind == K_SKELETAL) gcall(sub_006610F0, 0, 3, vis, node, view);    // its light scope, and its distance
    else if (kind != K_GEOMETRY) light_push(view);
    return m;
}
static void view_pops(uint32_t vis, uint32_t m, int lights) {
    for (uint32_t j = 0, n = MEM32(vis + 0x1718); j < n; j++) {
        if (!(m & (1u << j))) continue;
        uint32_t view = vis + 0x198 + 0x158 * j, lt = MEM32(view + 0x40);
        if (lights && lt != 0xFFFFFFFFu) {
            uint32_t r = MEM32(view + 0x3C) + 16 * lt;
            MEM32(view + 0x1C) -= MEM32(r + 4); MEM32(view + 0x28) -= MEM32(r + 8); MEM32(view + 0x34) -= MEM32(r + 12);
            MEM32(view + 0x40) = lt - 1;
        }
        MEM32(view + 0xC) -= 1;
    }
}

static void nv_accept(uint32_t vis, uint32_t x);
static uint64_t cur_pushes, cur_animated;   // TRACE=walk: items added to buckets here (the game's own adds are counted at 0x663920)

static void nv_children(uint32_t vis, uint32_t node) {      // 0x66DB90
    uint32_t vt = MEM32(node), s31 = MEM32(vt + 31 * 4), s38 = MEM32(vt + 38 * 4), s40 = MEM32(vt + 40 * 4), b, e;
    if (s31 == 0x5CD170 && s38 == 0x5CD6F0 && s40 == 0x5CD700) { b = MEM32(node + 0x28); e = b ? MEM32(node + 0x2C) : b; }
    else if (s31 == 0x65D790 && s38 == 0x65D340 && s40 == 0x65D350) b = MEM32(node + 0x34), e = MEM32(node + 0x38);
    else { if (port_hooks[HOOK_0066DB90]) port_hook_pass = 1; gcall(sub_0066DB90, vis, 1, node, 0, 0); return; }
    uint32_t n = (e - b) / 4;
    if (node == VIRTUAL_GROUP) vg_ranges++, vg_objects += n;
    if (!n) return;
    uint32_t local[256], *c = n <= 256 ? local : malloc(4 * n);     // as the game, a copy: a visit may change the list
    for (uint32_t i = 0; i < n; i++) c[i] = MEM32(b + 4 * i);
    for (uint32_t i = 0; i < n; i++) nv_accept(vis, c[i]);
    if (c != local) free(c);
}

// Groups (0x6618B0), transforms (0x661C40) and skeletal models (0x661B10).
static void nv_group(uint32_t vis, uint32_t node, int kind) {
    visits_ours++;
    uint32_t m = stop(vis + 0x84);
    if (kind != K_GROUP) { uint32_t slot = spush(vis + 0xA4, sub_00626EB0); MEM32(slot) = world_of(node); }   // 0x661520
    if (changed(node)) gcall(sub_00606640, node, 0, 0, 0, 0);
    MEM32(MEM32(vis + 0x171C) + 4 * MEM32(vis + 0x1720)) = bounds_of(node);
    for (uint32_t j = 0, n = MEM32(vis + 0x1718); j < n; j++)
        if (m & (1u << j)) m = view_cull(vis, node, j, m, kind);
    if (m) {                                // 0x6607E0, 0x660730
        spush(vis + 0x171C, sub_00626EB0);
        MEM32(spush(vis + 0x84, sub_00626EB0)) = m;
        if (needs_update(node)) gcall(sub_00666790, MEM32(vis + 0xA0), 1, node, 0, 0);
        if (kind == K_SKELETAL) MEM32(node + 0x138) = F(0xA72120) > F(vis + 0x80) ? MEM32(vis + 0x80) : 0;
        nv_children(vis, node);
        MEM32(vis + 0x88) -= 1; MEM32(vis + 0x1720) -= 1;
    }
    view_pops(vis, m, 1);
    if (kind != K_GROUP) MEM32(vis + 0xA8) -= 1;
    set_mask(node, m);
}

static void nv_geometry(uint32_t vis, uint32_t node) {     // 0x661260
    visits_ours++;
    uint32_t m = stop(vis + 0x84);
    if (changed(node)) gcall(sub_00606640, node, 0, 0, 0, 0);
    MEM32(MEM32(vis + 0x171C) + 4 * MEM32(vis + 0x1720)) = bounds_of(node);
    for (uint32_t j = 0, n = MEM32(vis + 0x1718); j < n; j++)
        if (m & (1u << j)) m = view_cull(vis, node, j, m, K_GEOMETRY);
    if (m) {                                // 0x660610
        spush(vis + 0x171C, sub_00626EB0);
        MEM32(spush(vis + 0x84, sub_00626EB0)) = m;
        if (needs_update(node)) gcall(sub_00666790, MEM32(vis + 0xA0), 1, node, 0, 0);
        for (uint32_t e = MEM32(node + 0x24), end = MEM32(node + 0x28); e != end; e += 0x28) {     // 0x65E790
            MEM32(vis + 0xD4) = MEM8(e + 0x20) ? gcall(sub_005EEFC0, e, 0, 0, 0, 0) : e + 0x10;      // its instancing key
            MEM32(vis + 0xB4) = MEM32(e + 8);
            nv_accept(vis, MEM32(e));       // the attribute set, then the renderable: the game's
            nv_accept(vis, MEM32(e + 4));
        }
        MEM32(vis + 0x88) -= 1; MEM32(vis + 0x1720) -= 1;
    }
    view_pops(vis, m, 0);
    set_mask(node, m);
}

// ---- Items
static uint32_t item_new(uint32_t view) {   // 0x65ED80: zeroed, from the view's pool; past its end the game's own list
    uint32_t top = MEM32(view + 0x144);
    if (!(MEM32(view + 0x148) > top + 1)) return gcall(sub_0065ED80, view, 0, 0, 0, 0);
    MEM32(view + 0x144) = ++top;
    uint32_t it = MEM32(view + 0x140) + 64 * top;
    for (int i = 0; i < 16; i++) MEM32(it + 4 * i) = 0;
    return it;
}
static void nv_attrset(uint32_t vis, uint32_t as) {        // 0x662C20
    uint32_t m = stop(vis + 0x84);
    for (uint32_t j = 0, n = MEM32(vis + 0x1718); j < n; j++) {
        if (!(m & (1u << j))) continue;
        uint32_t view = vis + 0x198 + 0x158 * j;
        MEM32(vis + 0xB0) = MEM32(as + 0x44);
        if (!MEM32(view)) MEM32(view) = item_new(view);
    }
    if (m) for (uint32_t p = MEM32(as + 0x38), e = MEM32(as + 0x3C); p != e; p += 4) nv_accept(vis, MEM32(p));
}
static void nv_attr(uint32_t vis, uint32_t a, uint32_t off) {   // material, constant, sampler, flags: a field; 0: the effect
    uint32_t m = stop(vis + 0x84);
    for (uint32_t j = 0, n = MEM32(vis + 0x1718); j < n; j++) {
        if (!(m & (1u << j))) continue;
        uint32_t it = MEM32(vis + 0x198 + 0x158 * j);
        if (off) { MEM32(it + off) = a; continue; }
        uint32_t e = MEM32(a + 0x44);       // 0x6A2B60
        MEM32(it + 0xC) = e;
        if ((int32_t)MEM32(e + 0x4C) > 0) MEM8(it + 4) |= 1; else MEM8(it + 4) &= 0xFE;
    }
}
static int cam_takes(uint32_t cam, uint32_t flags, uint32_t bounds) {      // camera slot 7
    uint32_t s = MEM32(MEM32(cam) + 7 * 4);
    if (s == 0x434520) return 1;
    if (s == 0x86C460) return flags == 0xFFFFFFFFu ? 1 : flags == 0xFFFFFFFEu || !flags ? 0 : MEM8(flags + 0x44) & 1;   // the shadow's: casts shadows?
    return gcall(fn_at(s), cam, 2, flags, bounds, 0) & 0xFF;
}
static uint64_t items_ours;
static void centre(uint32_t bounds, float c[3]) {          // bounds slot 34; the box's (0x6DB0D0)
    uint32_t s = MEM32(MEM32(bounds) + 34 * 4);
    if (s == 0x62C650) {
        float k = F(0x99A760);
        for (int i = 0; i < 3; i++) c[i] = (F(bounds + 0x18 + 4 * i) + F(bounds + 8 + 4 * i)) * k;
        return;
    }
    g_esp -= 12; uint32_t at = g_esp;
    gcall(fn_at(s), bounds, 1, at, 0, 0);
    for (int i = 0; i < 3; i++) c[i] = F(at + 4 * i);
    g_esp += 12;
}
static double sq_len(float x, float y, float z) {           // 0x555FF0's x87 sums, in doubles as translated
    double s = (double)y * y + (double)x * x;
    return (double)z * z + s;
}
// 0x6A2B90: the bucket's two point lights nearest the bounds' centre, as (second << 4) | nearest; 0x10 with two or
// fewer. The game works on a copy of the bucket's list, made and freed on the heap each time; this reads it in place.
static void light_pick(uint32_t it, uint32_t bucket, uint32_t bounds) {
    if (MEM32(MEM32(bucket)) != 0x5B3190) { gcall(sub_006A2B90, it, 2, bucket, bounds, 0); return; }
    uint32_t list = bucket + 4, p = MEM32(list), top = MEM32(list + 4);
    if (top + 1 < 3) { MEM16(it + 2) = 0x10; return; }
    float c[3]; centre(bounds, c);
    float best = 3.40282347e38f, second = best;
    uint32_t bi = 0, si = 1;
    for (uint32_t i = 0; i <= top; i++) {
        uint32_t l = MEM32(p + 4 * i), s = MEM32(MEM32(l) + 32 * 4);
        uint32_t lp = s == 0x605EC0 || s == 0x692110 ? l + 0x78 : gcall(fn_at(s), l, 0, 0, 0, 0);
        double dd = sq_len(F(lp) - c[0], F(lp + 4) - c[1], F(lp + 8) - c[2]);
        float df = (float)dd;
        if ((double)best > dd) second = best, si = bi, best = df, bi = i;     // the game compares the unrounded sum here
        else if (second > df) second = df, si = i;                             // and the rounded one here
    }
    MEM16(it + 2) = (uint16_t)(si << 4 | bi);
}
// Buckets (0x665F10 opaque, 0x6661B0 transparent): a layer from (priority, layer key) through a one-entry cache and a
// hash map, then the bucket for the light scope's hash from that layer's hash map, numbered on first use in a walk.
// Found again in the same walk, a bucket needs no change to the game's state but the layer cache, unless a map is
// growing (0x628950 moves part of it at each call then), so those are remembered here: layer and bucket numbers.
static uint32_t memo_gen;
static uint64_t memo_hits, memo_misses;
static struct memo { uint32_t gen, list, key, hash, li, gi; } memo[4096];
static int map_idle(uint32_t m) { return MEM32(m + 0x24) > (MEM32(m + 0xC) >> 2); }
static uint32_t bucket_of(uint32_t list, uint32_t layer, uint32_t prio, uint32_t lights, uint32_t rt, int transparent) {
    uint32_t key = prio << 16 | layer, lt = MEM32(lights + 0x2C);
    uint32_t hash = lt == 0xFFFFFFFFu ? 0x811C9DC5u : MEM32(MEM32(lights + 0x28) + 16 * lt);
    uint32_t h = list * 0x9E3779B1u ^ key * 0x85EBCA6Bu ^ hash * 0xC2B2AE35u;
    struct memo *e = &memo[(h ^ h >> 15 ^ h >> 27) & 4095];
    if (e->gen == memo_gen && e->list == list && e->key == key && e->hash == hash) {
        int cached = MEM32(list + 0x24) == key;
        uint32_t rec = MEM32(list + 0x14) + 0x2C * e->li;
        if ((cached || map_idle(list + 0x2C)) && map_idle(rec + 4)) {
            if (!cached) MEM32(list + 0x24) = key, MEM32(list + 0x28) = e->li;
            memo_hits++;
            return MEM32(MEM32(list + 4) + 12 * e->li) + 64 * e->gi;
        }
    }
    memo_misses++;
    uint32_t g = gcall4(transparent ? sub_006661B0 : sub_00665F10, list, 4, layer, prio, lights, rt);
    uint32_t li = MEM32(list + 0x28);
    *e = (struct memo){ memo_gen, list, key, hash, li, (g - MEM32(MEM32(list + 4) + 12 * li)) / 64 };
    return g;
}
static int new_walk(void) { memo_gen++; return 0; }     // 0x5CF1D0: each view's buckets are numbered afresh

static void emit(uint32_t vis, uint32_t view) {            // 0x6662B0
    uint32_t it = MEM32(view);
    if (!it || !MEM32(it + 0x10)) return;
    items_ours++;
    MEM32(it + 0x28) = stop(vis + 0xA4);
    uint32_t bounds = stop(vis + 0x171C), cam = MEM32(view + 4), pos, s = MEM32(MEM32(cam) + 15 * 4);
    pos = s == 0x5E5C90 ? cam + 0x60 : gcall(fn_at(s), cam, 0, 0, 0, 0);
    float c[3]; centre(bounds, c);
    float d = (float)sq_len(c[0] - F(pos), c[1] - F(pos + 4), c[2] - F(pos + 8));
    memcpy((void *)ADDR(it + 8), &d, 4);
    uint32_t key = MEM32(vis + 0xD4);
    for (int i = 0; i < 4; i++) MEM32(it + 0x18 + 4 * i) = MEM32(key + 4 * i);
    uint32_t fl = MEM32(vis + 0xB0), prio = MEM16(it), rt = stop(vis + 0xC8);
    uint32_t layer = MEM16(MEM32(vis + 0xB8) + 2 * MEM32(vis + 0xBC));
    int tr = fl && (MEM32(fl + 0x44) >> 2 & 1);
    uint32_t bucket = bucket_of(view + (tr ? 0xC4 : 0x48), layer, prio, view + 0x14, rt, tr);
    light_pick(it, bucket, stop(vis + 0x171C));
    uint32_t v = bucket + 0x2C, b = MEM32(v + 4), e = MEM32(v + 8);              // 0x663920: added to the bucket
    if (b && (e - b) / 4 < (MEM32(v + 0xC) - b) / 4) {
        MEM32(e) = it; MEM32(v + 8) = e + 4;
        cur_pushes++; if (animated_depth) cur_animated++;
    } else gcall(sub_00663920, bucket, 1, it, 0, 0);
    MEM32(view) = 0;
}
static void nv_renderable(uint32_t vis, uint32_t r, uint32_t kind) {     // 0x666510, 0x666450, 0x6665D0
    uint32_t m = stop(vis + 0x84), n = MEM32(vis + 0x1718);
    MEM32(MEM32(vis + 0x171C) + 4 * MEM32(vis + 0x1720)) = MEM32(vis + 0xB4);
    for (uint32_t j = 0; j < n; j++) {
        if (!(m & (1u << j))) continue;
        uint32_t view = vis + 0x198 + 0x158 * j;
        if (!cam_takes(MEM32(view + 4), MEM32(vis + 0xB0), MEM32(vis + 0xB4))) { m &= ~(1u << j); continue; }
        if (!MEM32(view)) MEM32(view) = item_new(view);
        uint32_t it = MEM32(view);
        MEM8(it + 4) |= kind; MEM32(it + 0x3C) = r; MEM32(it + 0x10) = r; MEM16(it) = MEM16(r + 0x10);
    }
    for (uint32_t j = 0; j < n; j++) if (m & (1u << j)) emit(vis, vis + 0x198 + 0x158 * j);
}

static void nv_accept(uint32_t vis, uint32_t x) {
    uint32_t acc = MEM32(MEM32(x) + 3 * 4);
    if (item_mode) switch (acc) {
    case 0x438E20: case 0x626390: nv_attrset(vis, x); return;     // attribute sets, ImplData
    case 0x5FC0E0: nv_attr(vis, x, 0x2C); return;                  // material
    case 0x5F8C20: nv_attr(vis, x, 0x30); return;                  // constant
    case 0x5EC140: nv_attr(vis, x, 0x34); return;                  // sampler
    case 0x605BC0: nv_attr(vis, x, 0x38); return;                  // flags
    case 0x5EB570: nv_attr(vis, x, 0); return;                     // effect
    case 0x438FA0: case 0x638540: nv_renderable(vis, x, 2); return;    // triangles, lines
    case 0x691E80: nv_renderable(vis, x, 4); return;               // skinned triangles
    case 0x5EE8D0: nv_renderable(vis, x, 8); return;               // sprites
    }
    switch (acc) {
    case 0x437E00: nv_group(vis, x, K_TRANSFORM); return;
    case 0x63D6E0: animated_depth++; nv_group(vis, x, K_SKELETAL); animated_depth--; return;
    case 0x5CDF00: nv_group(vis, x, K_GROUP); return;
    case 0x5F0F50: nv_geometry(vis, x); return;
    }
    gcall(fn_at(acc), x, 1, vis, 0, 0);
}

// The hooks: the visitor in ecx, the node first of three arguments (ret 0xC); the child loop takes one (ret 4).
static int visit_skeletal(void);
#define VISIT_HOOK(name, call) static int name(void) { \
    uint32_t vis = g_ecx, node = MEM32(g_esp + 4); \
    if (!ours_now() || MEM32(vis) != DLV_VTABLE) return 0; \
    call; g_esp += 16; return 1; }
VISIT_HOOK(hook_group, nv_group(vis, node, K_GROUP))
VISIT_HOOK(hook_transform, nv_group(vis, node, K_TRANSFORM))
VISIT_HOOK(hook_geometry, nv_geometry(vis, node))
static int hook_skeletal(void) {
    uint32_t vis = g_ecx, node = MEM32(g_esp + 4);
    if (!ours_now() || MEM32(vis) != DLV_VTABLE) return tracing ? visit_skeletal() : 0;
    animated_depth++; nv_group(vis, node, K_SKELETAL); animated_depth--;
    g_esp += 16; return 1;
}
static int hook_children(void) {
    uint32_t vis = g_ecx, node = MEM32(g_esp + 4);
    if (!ours_now() || MEM32(vis) != DLV_VTABLE) {
        if (node == VIRTUAL_GROUP) vg_ranges++, vg_objects += (MEM32(VG_END) - MEM32(VG_FIRST)) / 4;
        return 0;
    }
    nv_children(vis, node);
    g_esp += 8; return 1;
}

static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

// ---- TRACE=walk
static struct stats {
    uint64_t prep, skel, bounds, quad, sort;                // ns
    uint64_t queued, updates, dirtied, registered, replaced, rootq, cells, vgroups, objects, pushes, animated;
    uint64_t items, same_place, same_any, groups, prepares;
} cur, sum;
static uint32_t frames_summed, last_frame;

#define WRAP(name, va, field) static int name(void) { uint64_t t = now(); port_hook_pass = 1; sub_##va(); cur.field += now() - t; return 1; }
WRAP(time_skel, 00666A60, skel)
WRAP(time_quad, 0065ECF0, quad)

static int count_bounds(void) {
    cur.queued += (MEM32(g_ecx + 0xE0) - MEM32(g_ecx + 0xDC)) / 4;
    uint64_t t = now(); port_hook_pass = 1; sub_005D0000(); cur.bounds += now() - t; return 1;
}
static int count_update(void) { cur.updates++; return 0; }
static int count_dirty(void) { cur.dirtied++; return 0; }
static int count_register(void) { cur.registered++; return 0; }
static int count_replace(void) { cur.replaced++; return 0; }
static int count_rootq(void) { cur.rootq++; return 0; }
static int count_cell(void) { cur.cells++; return 0; }
static int count_push(void) { cur.pushes++; if (animated_depth) cur.animated++; return 0; }
static int visit_skeletal(void) { animated_depth++; port_hook_pass = 1; sub_00661B10(); animated_depth--; return 1; }

// The items of one visitor's last output, as hashes in output order, and as a set.
typedef struct { uint32_t vis, n, cap, setcap; uint64_t *h, *set; uint32_t *w; } rec_t;     // w: the items' words, for naming a difference
static rec_t recs[2][4];                    // [this frame or the last][visitor]
static int nrecs[2];
static uint32_t diffs_logged;

static uint64_t item_hash(uint32_t item, uint32_t view) {
    uint64_t h = 0xcbf29ce484222325ull ^ view;
    for (int i = 0; i < 16; i++) h = (h ^ MEM32(item + 4 * i)) * 0x100000001b3ull;
    return h | 1;                           // 0 marks an empty slot of the set
}
static void set_put(rec_t *r, uint64_t h) {
    for (uint32_t i = (uint32_t)(h >> 20) & (r->setcap - 1);; i = (i + 1) & (r->setcap - 1)) {
        if (r->set[i] == h) return;
        if (!r->set[i]) { r->set[i] = h; return; }
    }
}
static int set_has(const rec_t *r, uint64_t h) {
    if (!r->setcap) return 0;
    for (uint32_t i = (uint32_t)(h >> 20) & (r->setcap - 1);; i = (i + 1) & (r->setcap - 1)) {
        if (r->set[i] == h) return 1;
        if (!r->set[i]) return 0;
    }
}
static rec_t *rec_for(int which, uint32_t vis) {
    for (int i = 0; i < nrecs[which]; i++) if (recs[which][i].vis == vis) return &recs[which][i];
    if (nrecs[which] == 4) return 0;
    rec_t *r = &recs[which][nrecs[which]++]; r->vis = vis; r->n = 0; return r;
}

// After the sort: per view j, the output list {ptr, top} at vis+0xD8+12j holds {DisplayGroup array, count} pairs;
// a DisplayGroup is 0x40 bytes with its item vector at +0x30..+0x34.
static int record_output(void) {
    uint32_t vis = g_ecx;
    uint64_t t = now(); port_hook_pass = 1; sub_0065F200(); cur.sort += now() - t;
    rec_t *r = rec_for(0, vis), *old = 0;
    if (!r) return 1;
    for (int i = 0; i < nrecs[1]; i++) if (recs[1][i].vis == vis) old = &recs[1][i];
    r->n = 0; int logged = 0;
    uint32_t views = MEM32(vis + 0x1718);
    for (uint32_t j = 0; j < views && j < 16; j++) {
        uint32_t list = vis + 0xD8 + 12 * j, entries = MEM32(list), top = MEM32(list + 4);
        for (uint32_t k = 0; k <= top && top != 0xFFFFFFFFu; k++) {
            uint32_t groups = MEM32(entries + 8 * k), ng = MEM32(entries + 8 * k + 4);
            cur.groups += ng;
            for (uint32_t g = 0; g < ng; g++) {
                uint32_t grp = groups + 0x40 * g;
                for (uint32_t p = MEM32(grp + 0x30), e = MEM32(grp + 0x34); p < e; p += 4) {
                    if (r->n == r->cap) r->cap = r->cap ? 2 * r->cap : 8192, r->h = realloc(r->h, r->cap * 8), r->w = realloc(r->w, r->cap * 68);
                    uint32_t item = MEM32(p); uint64_t h = item_hash(item, j);
                    if (old && r->n < old->n && old->h[r->n] == h) cur.same_place++;
                    else if (old && r->n < old->n && (cull_mode == 2 || visit_mode == 2) && diffs_logged < 10 && !logged) {      // A/B frames: name the first difference
                        char d[400]; int o = 0; const uint32_t *ow = old->w + 17 * r->n;
                        for (int i = 0; i < 16 && o < 360; i++) if (ow[i] != MEM32(item + 4 * i)) o += snprintf(d + o, sizeof d - o, " +%02X %08X/%08X", 4 * i, ow[i], MEM32(item + 4 * i));
                        port_log("walk, frame %u: item %u (view %u, before view %u) differs from the frame before:%s", port_frames, r->n, j, ow[16], o ? d : " only its view");
                        diffs_logged++; logged = 1;
                    }
                    for (int i = 0; i < 16; i++) r->w[17 * r->n + i] = MEM32(item + 4 * i);
                    r->w[17 * r->n + 16] = j;
                    if (old && set_has(old, h)) cur.same_any++;
                    r->h[r->n++] = h;
                }
            }
        }
    }
    cur.items += r->n;
    uint32_t want = 16; while (want < 2 * r->n) want *= 2;
    if (r->setcap != want) free(r->set), r->set = 0, r->setcap = want;
    if (!r->set) r->set = malloc(want * 8);
    memset(r->set, 0, want * 8);
    for (uint32_t i = 0; i < r->n; i++) set_put(r, r->h[i]);
    return 1;
}

static void frame_done(void) {
    // this frame's records become the last frame's
    for (int i = 0; i < 4; i++) { rec_t t = recs[1][i]; recs[1][i] = recs[0][i]; recs[0][i] = t; }
    int t = nrecs[1]; nrecs[1] = nrecs[0]; nrecs[0] = t; nrecs[0] = 0;
    cur.vgroups = vg_ranges; cur.objects = vg_objects; vg_ranges = vg_objects = 0;
    cur.pushes += cur_pushes; cur.animated += cur_animated; cur_pushes = cur_animated = 0;
    uint64_t *a = (uint64_t *)&cur, *s = (uint64_t *)&sum;
    for (size_t i = 0; i < sizeof cur / 8; i++) s[i] += a[i];
    memset(&cur, 0, sizeof cur);
    if (++frames_summed < 60) return;
    double n = frames_summed, ms = 1e6 * n;
    port_log("walk, frame %u: preparing %.2f ms a frame (skeletons %.2f, bounds %.2f, quadtree walk %.2f, sort %.2f), %.1f prepares",
             port_frames, (sum.prep) / ms, sum.skel / ms, sum.bounds / ms, sum.quad / ms, sum.sort / ms, sum.prepares / n);
    port_log("walk, frame %u: %.0f models queued for bounds, %.0f skeleton updates, %.0f dirtied, %.0f registered, %.0f re-placed, %.0f root queue calls",
             port_frames, sum.queued / n, sum.updates / n, sum.dirtied / n, sum.registered / n, sum.replaced / n, sum.rootq / n);
    port_log("walk, frame %u: %.0f cells, %.0f object ranges, %.0f objects, %.0f items emitted (%.0f under a skeleton), %.0f handed over in %.0f groups: %.1f%% the same at the same place, %.1f%% somewhere",
             port_frames, sum.cells / n, sum.vgroups / n, sum.objects / n, sum.pushes / n, sum.animated / n, sum.items / n, sum.groups / n,
             sum.items ? 100.0 * sum.same_place / sum.items : 0, sum.items ? 100.0 * sum.same_any / sum.items : 0);
    if (cull_mode || visit_mode) port_log("walk, frame %u: culling: %.0f tests a frame ours, %.0f the game's; %llu differed so far; %.0f visits ours, %.0f items, buckets %.0f remembered %.0f the game's", port_frames, cull_ours / n, cull_game / n, (unsigned long long)cull_differ, visits_ours / n, items_ours / n, memo_hits / n, memo_misses / n);
    cull_ours = cull_game = visits_ours = items_ours = memo_hits = memo_misses = 0;
    memset(&sum, 0, sizeof sum); frames_summed = 0;
}

static int time_prepare(void) {
    if (port_frames != last_frame) { if (last_frame) frame_done(); last_frame = port_frames; }
    cur.prepares++;
    uint64_t t = now(); port_hook_pass = 1; sub_005CEB70(); cur.prep += now() - t; return 1;
}

void port_walk_init(void) {
    const char *e = getenv("WALK_CULL"); if (!e) e = "1";
    if (e) cull_mode = !strcmp(e, "alt") ? 2 : !strcmp(e, "check") ? 3 : atoi(e) ? 1 : 0;
    if (cull_mode) port_hooks[HOOK_005BE450] = hook_cull, port_log("walk: our culling%s", cull_mode == 2 ? " on odd frames" : cull_mode == 3 ? ", checked against the game's" : "");
    if ((tracing = port_trace("walk"))) {
        port_hooks[HOOK_005CEB70] = time_prepare;
        port_hooks[HOOK_00666A60] = time_skel;
        port_hooks[HOOK_005D0000] = count_bounds;
        port_hooks[HOOK_0065ECF0] = time_quad;
        port_hooks[HOOK_0065F200] = record_output;
        port_hooks[HOOK_0063B1B0] = count_update;
        port_hooks[HOOK_0063A280] = count_dirty;
        port_hooks[HOOK_00666790] = count_register;
        port_hooks[HOOK_0065C620] = count_replace;
        port_hooks[HOOK_005CFE50] = count_rootq;
        port_hooks[HOOK_0065EAD0] = count_cell;
        port_hooks[HOOK_00663920] = count_push;
        port_hooks[HOOK_00661B10] = visit_skeletal;
        port_hooks[HOOK_0066DB90] = hook_children;
        port_log("walk: measuring the scene walk");
    }
    e = getenv("WALK_VISIT"); if (!e) e = "1";
    if (e) visit_mode = !strcmp(e, "alt") ? 2 : atoi(e) ? 1 : 0;
    if (visit_mode) {
        port_hooks[HOOK_006618B0] = hook_group; port_hooks[HOOK_00661C40] = hook_transform;
        port_hooks[HOOK_00661B10] = hook_skeletal; port_hooks[HOOK_00661260] = hook_geometry;
        port_hooks[HOOK_0066DB90] = hook_children;
        port_log("walk: our visits of groups, transforms, skeletal models and geometry nodes%s", visit_mode == 2 ? " on odd frames" : "");
        e = getenv("WALK_ITEMS"); if (!e) e = "1";
        if (atoi(e)) item_mode = 1, port_hooks[HOOK_005CF1D0] = new_walk, port_log("walk: our items");
    }
}
