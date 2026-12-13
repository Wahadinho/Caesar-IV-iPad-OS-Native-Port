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
#include "port.h"
#include <time.h>

port_hook_t port_hooks[PORT_NHOOKS];
int port_hook_pass;
extern uint32_t port_frames;                // d3d9.c

void sub_005CEB70(void); void sub_005D0000(void); void sub_0065ECF0(void); void sub_0065F200(void); void sub_00666A60(void);
void sub_00661B10(void);

enum { VIRTUAL_GROUP = 0xD1A0E0, VG_FIRST = 0xD1A114, VG_END = 0xD1A118 };

static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

// ---- TRACE=walk
static struct stats {
    uint64_t prep, skel, bounds, quad, sort;                // ns
    uint64_t queued, updates, dirtied, registered, replaced, rootq, cells, vgroups, objects, pushes, animated;
    uint64_t items, same_place, same_any, groups, prepares;
} cur, sum;
static uint32_t frames_summed, last_frame, animated_depth;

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
static int count_children(void) {
    if (MEM32(g_esp + 4) == VIRTUAL_GROUP) cur.vgroups++, cur.objects += (MEM32(VG_END) - MEM32(VG_FIRST)) / 4;
    return 0;
}
static int count_push(void) { cur.pushes++; if (animated_depth) cur.animated++; return 0; }
static int visit_skeletal(void) { animated_depth++; port_hook_pass = 1; sub_00661B10(); animated_depth--; return 1; }

// The items of one visitor's last output, as hashes in output order, and as a set.
typedef struct { uint32_t vis, n, cap, setcap; uint64_t *h, *set; } rec_t;
static rec_t recs[2][4];                    // [this frame or the last][visitor]
static int nrecs[2];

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
    r->n = 0;
    uint32_t views = MEM32(vis + 0x1718);
    for (uint32_t j = 0; j < views && j < 16; j++) {
        uint32_t list = vis + 0xD8 + 12 * j, entries = MEM32(list), top = MEM32(list + 4);
        for (uint32_t k = 0; k <= top && top != 0xFFFFFFFFu; k++) {
            uint32_t groups = MEM32(entries + 8 * k), ng = MEM32(entries + 8 * k + 4);
            cur.groups += ng;
            for (uint32_t g = 0; g < ng; g++) {
                uint32_t grp = groups + 0x40 * g;
                for (uint32_t p = MEM32(grp + 0x30), e = MEM32(grp + 0x34); p < e; p += 4) {
                    if (r->n == r->cap) r->cap = r->cap ? 2 * r->cap : 8192, r->h = realloc(r->h, r->cap * 8);
                    uint64_t h = item_hash(MEM32(p), j);
                    if (old && r->n < old->n && old->h[r->n] == h) cur.same_place++;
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
    memset(&sum, 0, sizeof sum); frames_summed = 0;
}

static int time_prepare(void) {
    if (port_frames != last_frame) { if (last_frame) frame_done(); last_frame = port_frames; }
    cur.prepares++;
    uint64_t t = now(); port_hook_pass = 1; sub_005CEB70(); cur.prep += now() - t; return 1;
}

void port_walk_init(void) {
    if (port_trace("walk")) {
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
        port_hooks[HOOK_0066DB90] = count_children;
        port_hooks[HOOK_00663920] = count_push;
        port_hooks[HOOK_00661B10] = visit_skeletal;
        port_log("walk: measuring the scene walk");
    }
}
