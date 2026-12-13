// Stage 4 of the plan towards 60 frames a second (docs/plan-60fps-big-city.md): less work in sending the game's draw list.
// The game's loop (0x624270) walks a sorted list of items. Consecutive items with the same Effect make a run, about 733 a
// frame in Roma et Nero paused, about 8 draws each. Per run it sets 20 to 40 effect parameters that are the same all frame,
// and per item 10 to 15 more (world matrices, material, textures, bones), through D3DX's ID3DXEffect Set* methods. Neither
// the game nor D3DX compares a new value with the one already set (D3DX does for textures only), so every Set copies the
// value, marks it changed, and CommitChanges uploads it to the device again: 9.9% of a paused Roma frame.
//
// The filter (DRAW_FILTER=1, off by default): keep the last value set for each parameter of each effect, and skip a Set that repeats it.
// D3DX then holds the same value as if the Set had run. What it may lose is D3DX's mark that the value changed; the state
// check TRACE=d3dstate (port/d3d9.c) shows whether any draw sees different device state. DRAW_FILTER=alt filters every
// other frame only, for that check: a paused frame must hash the same either way. TRACE=draw logs the share skipped.
// Not filtered: shared parameters (the game's effect pool shares shadow maps and transforms between effects: a Set in one
// effect changes the others), and anything while a parameter block records. Set* methods this doesn't know, a parameter
// block applied, a lost or reset device and the effect's release forget that effect's values.
// Result, 13 December 2026, paused Roma: it skips 44% of 8,900 Sets a frame and every draw sees the same state, but frames
// are no faster: D3DX's Set methods and CommitChanges are under 5% of the frame. The time is in the game's 37 binders
// (8.8%, 39,600 calls a frame, about 130 ns each), which TRACE=binders counts.
//
// Saving state is not touched: D3DX captures five state blocks at each Begin and applies them at End, to restore the
// device. Begin with D3DXFX_DONOTSAVESTATE turns trees white: some passes rely on the texture the restore puts back (3,956
// of 5,901 draws in a paused Roma frame see different state). It would only save about 1% of the frame.
#include "port.h"

extern uint32_t port_frames;                // d3d9.c
enum {
    EFFECT_VTABLE = 0x51013EB0,             // D3DX's ID3DXEffect, in d3dx9_29 loaded at 0x51000000 (Feb 2006 SDK)
    GET_PARAMETER_DESC = 0x510FE239,        // slot 4: HRESULT GetParameterDesc(this, D3DXHANDLE, D3DXPARAMETER_DESC *)
    DESC_FLAGS = 36, DESC_SIZE = 44, PARAMETER_SHARED = 1,
};
static int filter, recording_block, tracing;
uint32_t port_effect_now;                   // the effect between Begin and End, for TRACE=d3dstate (logged where a draw differs)
static uint64_t n_sets, n_skipped; static uint32_t last_frame, first_frame;

// ---- the last value of each (effect, parameter): open addressing; keys stay when an effect forgets its values
typedef struct { uint32_t fx, h, len, cap; uint8_t slot, shared, valid; uint8_t *data; } kept_t;
static kept_t *kept; static uint32_t kept_size, kept_used;
static uint32_t hash2(uint32_t a, uint32_t b) { uint64_t x = ((uint64_t)a << 32 | b) * 0x9E3779B97F4A7C15ull; return (uint32_t)(x >> 40); }
static kept_t *find(uint32_t fx, uint32_t h, int make) {
    if (make && (kept_used + 1) * 2 > kept_size) {
        kept_t *old = kept; uint32_t n = kept_size; kept_size = n ? 2 * n : 4096; kept = calloc(kept_size, sizeof *kept); kept_used = 0;
        for (uint32_t i = 0; i < n; i++) if (old[i].fx) { kept_t *k = find(old[i].fx, old[i].h, 1); *k = old[i]; }
        free(old);
    }
    if (!kept_size) return NULL;
    for (uint32_t i = hash2(fx, h) & (kept_size - 1); ; i = (i + 1) & (kept_size - 1)) {
        kept_t *k = &kept[i];
        if (k->fx == fx && k->h == h) return k;
        if (!k->fx) { if (!make) return NULL; k->fx = fx, k->h = h; kept_used++; return k; }
    }
}
static void forget(uint32_t fx) { for (uint32_t i = 0; i < kept_size; i++) if (kept[i].fx == fx) kept[i].valid = 0; }
static int is_shared(uint32_t fx, uint32_t h) {
    uint32_t m = hle_scratch_mark(), d = hle_scratch(DESC_SIZE), a[3] = { fx, h, d };
    uint32_t hr = hle_call_guest(GET_PARAMETER_DESC, 3, a), flags = MEM32(d + DESC_FLAGS); hle_scratch_release(m);
    return hr != 0 || (flags & PARAMETER_SHARED);           // unknown counts as shared: never filtered
}
static void count(void) {
    if (port_frames == last_frame) return;
    if (tracing && port_frames / 300 != last_frame / 300 && port_frames > first_frame) {
        port_log("draw: %.0f effect Sets a frame, %.1f%% skipped as repeats", (double)n_sets / (port_frames - first_frame), n_sets ? 100.0 * n_skipped / n_sets : 0.0);
        n_sets = n_skipped = 0, first_frame = port_frames;
    }
    last_frame = port_frames;
}

// One Set: skip it when it repeats the value kept, else keep the new value and let D3DX run.
static void set(int slot, uint32_t real, int argc, const void *p, uint32_t len) {
    uint32_t fx = A32(0), h = A32(1);
    count(); n_sets++;
    if (!filter) { recomp_lookup(real)(); return; }
    if (!p || !len || len > 65536 || recording_block) { kept_t *k = find(fx, h, 0); if (k) k->valid = 0; recomp_lookup(real)(); return; }
    kept_t *k = find(fx, h, 1);
    if (!k->valid) k->shared = (uint8_t)is_shared(fx, h);
    if (k->shared) { recomp_lookup(real)(); return; }
    int on = filter == 1 || (port_frames & 1);
    if (on && k->valid && k->slot == slot && k->len == len && !memcmp(k->data, p, len)) { n_skipped++; RET(0, argc); }
    if (k->cap < len) k->cap = len < 64 ? 64 : len, k->data = realloc(k->data, k->cap);
    memcpy(k->data, p, len); k->len = len, k->slot = (uint8_t)slot, k->valid = 1;
    recomp_lookup(real)();
}
#define VALUE(n, slot, real) static void n(void) { uint32_t v = A32(2); set(slot, real, 3, &v, 4); }                    // Bool, Int, Float
#define FIXED(n, slot, real, bytes) static void n(void) { set(slot, real, 3, A32(2) ? APTR(2) : NULL, bytes); }         // Vector, Matrix
#define ARRAY(n, slot, real, each) static void n(void) { set(slot, real, 4, A32(2) ? APTR(2) : NULL, A32(3) * (each)); }  // *Array
VALUE(set_bool, 22, 0x511055E1) VALUE(set_int, 26, 0x51105430) VALUE(set_float, 30, 0x511061D6)
ARRAY(set_bool_array, 24, 0x51105710, 4) ARRAY(set_int_array, 28, 0x51105A92, 4) ARRAY(set_float_array, 32, 0x51105E16, 4)
FIXED(set_vector, 34, 0x51104E4E, 16) ARRAY(set_vector_array, 36, 0x511047EE, 16)
FIXED(set_matrix, 38, 0x51104CC7, 64) ARRAY(set_matrix_array, 40, 0x511049AB, 64)
static void set_value(void) { set(20, 0x511073C6, 4, A32(2) ? APTR(2) : NULL, A32(3)); }

// Everything else that can change a value forgets the effect's values; a release to nothing forgets them too.
#define FORGET(n, real) static void n(void) { if (filter) forget(A32(0)); recomp_lookup(real)(); }
FORGET(matrix_pointer_array, 0x51104A72) FORGET(matrix_transpose, 0x51104D86) FORGET(matrix_transpose_array, 0x51104B39)
FORGET(matrix_transpose_pointer_array, 0x51104C00) FORGET(set_string, 0x511050D8) FORGET(set_array_range, 0x510FE7E8)
FORGET(lost_device, 0x510FA9DA) FORGET(reset_device, 0x511A9F9D) FORGET(apply_block, 0x51109018)
FORGET(slot76, 0x511097E5) FORGET(slot77, 0x510FDA6F) FORGET(slot78, 0x51104759)
static void begin_block(void) { recording_block = 1; recomp_lookup(0x5110A5A0)(); }
static void end_block(void) { recording_block = 0; recomp_lookup(0x511092FA)(); }
static void release(void) { uint32_t fx = A32(0); recomp_lookup(0x510FA359)(); if (!g_eax && filter) forget(fx); }
static void begin(void) { port_effect_now = A32(0); recomp_lookup(0x51106CD3)(); }
static void end(void) { port_effect_now = 0; recomp_lookup(0x510FE3E1)(); }

// ---- TRACE=binders: which of the game's parameter binders run, and how often, over the frames from 1300 to 1310
// (BINDERS_AT moves the start). Binders are reached through EffectConnectionPoint (vtable 0x9AB460) slot 0, 0x626410:
// this+0x10 is the binder, +0xc its scope (0 per run, 2 per item).
enum { ECP_VTABLE = 0x009AB460, ECP_CALL = 0x00626410 };
typedef struct { uint32_t fn, scope, n; } binder_t;
static binder_t binders[512]; static uint32_t n_binders, binders_at = 1300;
static void ecp_call(void) {
    uint32_t e = g_ecx, fn = MEM32(e + 0x10), scope = MEM16(e + 0xc);
    if (port_frames >= binders_at && port_frames < binders_at + 10) {
        uint32_t i = 0; while (i < n_binders && (binders[i].fn != fn || binders[i].scope != scope)) i++;
        if (i == n_binders && n_binders < 512) binders[n_binders++] = (binder_t){ fn, scope, 0 };
        if (i < n_binders) binders[i].n++;
    } else if (port_frames == binders_at + 10 && n_binders) {
        uint64_t all = 0; for (uint32_t i = 0; i < n_binders; i++) all += binders[i].n;
        for (uint32_t i = 0; i < n_binders; i++) for (uint32_t j = i + 1; j < n_binders; j++) if (binders[j].n > binders[i].n) { binder_t t = binders[i]; binders[i] = binders[j]; binders[j] = t; }
        port_log("binders, frames %u to %u: %llu calls a frame, %u binders", binders_at, binders_at + 9, (unsigned long long)all / 10, n_binders);
        uint64_t sum = 0; for (uint32_t i = 0; i < n_binders; i++) { sum += binders[i].n; port_log("binder %08X scope %u: %u a frame, %.1f%% of calls so far", binders[i].fn, binders[i].scope, binders[i].n / 10, 100.0 * sum / all); }
        n_binders = 0;
    }
    recomp_lookup(ECP_CALL)();
}

// ---- TRACE=techniques: per frame from BINDERS_AT, technique choices (the shadow and technique managers' slot 2, called
// with {instanced, effect, viewport}), how many effects, and how often an effect's technique map (+0xe8, size at +0xf0) grew.
enum { SHADOW_PICK_SLOT = 0x00A4FD88, SHADOW_PICK = 0x0041B6C0, TECH_PICK_SLOT = 0x00A503F0, TECH_PICK = 0x00423070 };
static uint32_t pick_calls, pick_grew, pick_fx[4096], pick_n, pick_new, pick_seen[8192], seen_n;
static void pick(uint32_t real) {
    uint32_t fx = MEM32(A32(0) + 4), before = fx ? MEM32(fx + 0xf0) : 0, f = port_frames;
    recomp_lookup(real)();
    if (f < binders_at || f >= binders_at + 4) return;
    static uint32_t frame; if (f != frame) {
        if (frame) port_log("techniques, frame %u: %u choices, %u grew a map, %u effects, %u never seen before", frame, pick_calls, pick_grew, pick_n, pick_new);
        frame = f, pick_calls = pick_grew = pick_n = pick_new = 0;
    }
    pick_calls++; if (fx && MEM32(fx + 0xf0) != before) pick_grew++;
    uint32_t i = 0; while (i < pick_n && pick_fx[i] != fx) i++; if (i == pick_n && pick_n < 4096) pick_fx[pick_n++] = fx;
    i = 0; while (i < seen_n && pick_seen[i] != fx) i++; if (i == seen_n) { pick_new++; if (seen_n < 8192) pick_seen[seen_n++] = fx; }
}
static void shadow_pick(void) { pick(SHADOW_PICK); }
static void tech_pick(void) { pick(TECH_PICK); }

#define HOOKS(X) X(2, 0x510FA359, Release, release) X(20, 0x511073C6, SetValue, set_value) X(22, 0x511055E1, SetBool, set_bool) \
    X(24, 0x51105710, SetBoolArray, set_bool_array) X(26, 0x51105430, SetInt, set_int) X(28, 0x51105A92, SetIntArray, set_int_array) \
    X(30, 0x511061D6, SetFloat, set_float) X(32, 0x51105E16, SetFloatArray, set_float_array) X(34, 0x51104E4E, SetVector, set_vector) \
    X(36, 0x511047EE, SetVectorArray, set_vector_array) X(38, 0x51104CC7, SetMatrix, set_matrix) X(40, 0x511049AB, SetMatrixArray, set_matrix_array) \
    X(42, 0x51104A72, SetMatrixPointerArray, matrix_pointer_array) X(44, 0x51104D86, SetMatrixTranspose, matrix_transpose) \
    X(46, 0x51104B39, SetMatrixTransposeArray, matrix_transpose_array) X(48, 0x51104C00, SetMatrixTransposePointerArray, matrix_transpose_pointer_array) \
    X(50, 0x511050D8, SetString, set_string) X(56, 0x510FE7E8, SetArrayRange, set_array_range) X(63, 0x51106CD3, Begin, begin) \
    X(67, 0x510FE3E1, End, end) X(69, 0x510FA9DA, OnLostDevice, lost_device) X(70, 0x511A9F9D, OnResetDevice, reset_device) \
    X(73, 0x5110A5A0, BeginParameterBlock, begin_block) X(74, 0x511092FA, EndParameterBlock, end_block) \
    X(75, 0x51109018, ApplyParameterBlock, apply_block) X(76, 0x511097E5, Effect76, slot76) X(77, 0x510FDA6F, Effect77, slot77) \
    X(78, 0x51104759, Effect78, slot78)
#define SHIM(slot, real, name, fn) { "Draw::" #name, fn },
#define HOOK(slot, real, name, fn) { slot, real, "Draw::" #name },
const win32hle_shim port_draw_shims[] = { HOOKS(SHIM) { "Draw::binder", ecp_call }, { "Draw::shadow_pick", shadow_pick }, { "Draw::tech_pick", tech_pick }, { 0, 0 } };
static const struct { int slot; uint32_t real; const char *name; } hooks[] = { HOOKS(HOOK) };

void port_draw_init(void) {                 // after the DLLs are loaded
    const char *e = getenv("DRAW_FILTER"); if (e) filter = !strcmp(e, "alt") ? 2 : atoi(e) != 0;
    tracing = port_trace("draw");
    int known = 1;
    for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) if (MEM32(EFFECT_VTABLE + 4 * hooks[i].slot) != hooks[i].real) known = 0;
    if (filter || tracing || port_trace("d3dstate")) {           // otherwise D3DX is left as it is: the hooks cost a little at each call
        if (!known) { port_log("draw: not the D3DX we know; effects are left alone"); filter = tracing = 0; }
        else for (size_t i = 0; i < sizeof hooks / sizeof *hooks; i++) MEM32(EFFECT_VTABLE + 4 * hooks[i].slot) = hle_resolve(hooks[i].name);
        port_log("draw: effect parameters %s", filter == 2 ? "filtered every other frame" : filter ? "filtered" : "not filtered");
    }
    if (port_trace("binders") && MEM32(ECP_VTABLE) == ECP_CALL) {
        const char *b = getenv("BINDERS_AT"); if (b) binders_at = (uint32_t)atoi(b);
        MEM32(ECP_VTABLE) = hle_resolve("Draw::binder");
    }
    if (port_trace("techniques") && MEM32(SHADOW_PICK_SLOT) == SHADOW_PICK && MEM32(TECH_PICK_SLOT) == TECH_PICK) {
        const char *b = getenv("BINDERS_AT"); if (b) binders_at = (uint32_t)atoi(b);
        MEM32(SHADOW_PICK_SLOT) = hle_resolve("Draw::shadow_pick"), MEM32(TECH_PICK_SLOT) = hle_resolve("Draw::tech_pick");
    }
}
