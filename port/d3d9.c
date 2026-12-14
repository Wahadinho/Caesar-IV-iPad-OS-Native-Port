// The game's Direct3D 9: 32-bit COM objects standing for mtld3d's 64-bit ones, which draw with Metal.
// A guest object is { vtable, kind, 64-bit host pointer }; reference counts are mtld3d's own.
#include <pthread.h>
#include <time.h>
#include <execinfo.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include "port.h"
void *Direct3DCreate9(uint32_t sdk);
int32_t mtld3d_set_lock_memory_source(void *(*reserve)(void *, size_t, size_t), void *user);
void *port_view(uint32_t hwnd);
void port_frame(void *device); double port_refresh(void);
uint32_t port_frames, port_draws;     // draws: counted for TRACE=counts
static uint32_t wrap(void *host, int kind);
static void *host_of(uint32_t g) { return g ? *(void **)hle_ptr(g + 8) : NULL; }
static void *this_host(void) { return host_of(A32(0)); }
#define VT(o, slot) ((*(void ***)(o))[slot])
static float AF(int i) { float f; memcpy(&f, hle_ptr(g_esp + 4 + 4 * i), 4); return f; }
static void failed(const char *what, uint32_t r) { static int n; if (port_trace("d3d") || n++ < 40) port_log("d3d %s -> %08X (from sub_%08X)", what, r, g_cur_func); }
#define CHECK(what, r) do { if ((int32_t)(r) < 0) failed(what, r); else if (port_trace("d3dcalls")) fprintf(stderr, "[d3d] %s %08X %08X %08X %08X\n", what, A32(1), A32(2), A32(3), A32(4)); } while (0)
static int tex_kind(void *o);
static void m_QueryInterface(void); static void m_AddRef(void); static void m_Release(void);
static int counting, tracking; static void count_call(int kind, int slot); static void track(int kind, int slot, int after);      // TRACE=d3dcount, d3dstate
#define COUNTED(k, s) do { if (counting) count_call(k, s); if (tracking) track(k, s, 0); } while (0)
#define AFTER(k, s) do { if (tracking) track(k, s, 1); } while (0)
#include "gen/d3d9_gen.inc"

// ---- TRACE=d3dstate: the device state as Direct3D 9 defines it, with the state blocks the game's effects record, capture and
// apply, and at each draw a hash of what that draw reads (below), folded into a hash of the frame. Two frames that set up
// every draw the same way get the same hash, however the calls got there: the check for stage 4 of the plan, our own
// sending of the draw list. Each frame logs "d3d state, frame N: hash, draws". Fixed-function calls (transforms, lights,
// clears) go into the frame's hash in order. Buffer and texture contents are not hashed, only which ones are bound.
// CreateStateBlock is taken as all of the state, whatever its type.
enum { W_RS = 0, W_SS = 256, W_TSS = W_SS + 21 * 16, W_TEX = W_TSS + 8 * 33, W_VS = W_TEX + 21, W_PS, W_DECL, W_FVF, W_IB, W_STRM, W_FREQ = W_STRM + 12,
       W_SCISSOR = W_FREQ + 4, W_VIEWPORT = W_SCISSOR + 4, W_RT = W_VIEWPORT + 6, W_DS = W_RT + 4, W_VSF = 1024, W_PSF = W_VSF + 1024, W_VSI = W_PSF + 896,
       W_PSI = W_VSI + 64, W_VSB = W_PSI + 64, W_PSB = W_VSB + 16, W_ALL = W_PSB + 16 };
static uint32_t cur[W_ALL];
typedef struct { uint32_t guest, n; uint16_t *at; uint32_t *v; } sblock;
static sblock *sbs; static uint32_t n_sbs; static uint16_t *rec_at; static uint32_t *rec_v, rec_n, rec_cap; static int recording;
static uint64_t frame_hash; static uint32_t frame_draws; static void diff_draw(uint64_t h);
static int d_rs, d_ss, d_tss, d_tex, d_vs, d_ps, d_decl, d_fvf, d_ib, d_strm, d_freq, d_scissor, d_viewport, d_rt, d_ds, d_vsf, d_psf, d_vsi, d_psi, d_vsb, d_psb,
           d_begin_sb, d_end_sb, d_create_sb, d_make_vs, d_make_ps, d_dp, d_dip, d_dpup, d_dipup, d_clear, d_transform, d_material, d_light, d_light_on, d_clip;
// What a shader reads, from its constant table (the CTAB comment D3DX's compiler writes): float, int and bool registers and
// samplers. At a draw only these count, with the render states and what is bound: a register the shader doesn't read may
// hold anything. A shader without a table counts all of them.
typedef struct { uint32_t guest; uint64_t f[4], i, b, smp; } reads_t;
static reads_t *reads; static uint32_t n_reads;
static reads_t *reads_of(uint32_t g) { for (uint32_t i = 0; i < n_reads; i++) if (reads[i].guest == g) return &reads[i]; return NULL; }
static void shader_made(uint32_t g, const uint32_t *t) {
    if (!g || !t) return;
    reads = realloc(reads, (n_reads + 1) * sizeof *reads); reads_t *r = &reads[n_reads++]; memset(r, 0xFF, sizeof *r); r->guest = g;
    for (uint32_t i = 1; i < 65536 && t[i] != 0x0000FFFF; ) {
        uint32_t op = t[i] & 0xFFFF;
        if (op != 0xFFFE) { i++; continue; }
        uint32_t len = (t[i] >> 16) & 0x7FFF; const uint32_t *c = t + i + 1;
        if (len >= 7 && c[0] == 0x42415443) {                     // 'CTAB'
            const uint8_t *base = (const uint8_t *)(c + 1); uint32_t n = c[4], at = c[5];
            memset(r->f, 0, sizeof r->f), r->i = r->b = r->smp = 0;
            for (uint32_t k = 0; k < n; k++) {
                const uint8_t *e = base + at + 20 * k; uint16_t set, idx, cnt; memcpy(&set, e + 4, 2), memcpy(&idx, e + 6, 2), memcpy(&cnt, e + 8, 2);
                for (uint32_t x = idx; x < (uint32_t)idx + cnt && x < 256; x++) {
                    if (set == 2) r->f[x / 64] |= 1ull << (x % 64); else if (set == 1 && x < 64) r->i |= 1ull << x;
                    else if (set == 0 && x < 64) r->b |= 1ull << x; else if (set == 3 && x < 64) r->smp |= 1ull << x;
                }
            }
            return;
        }
        i += 1 + len;
    }
}
static int slot_named(int k, const char *n) { for (int i = 0; V_all[k][i].name; i++) if (!strcmp(strchr(V_all[k][i].name, '.') + 1, n)) return i; return -1; }
static int sampler(uint32_t s) { return s < 16 ? (int)s : s >= 256 && s <= 260 ? 16 + (int)(s - 256) : -1; }
static void put(uint32_t at, uint32_t v) {
    if (at >= W_ALL) return;
    if (!recording) { cur[at] = v; return; }
    if (rec_n == rec_cap) rec_cap = rec_cap ? 2 * rec_cap : 4096, rec_at = realloc(rec_at, rec_cap * sizeof *rec_at), rec_v = realloc(rec_v, rec_cap * sizeof *rec_v);
    rec_at[rec_n] = (uint16_t)at, rec_v[rec_n++] = v;
}
static void put_n(uint32_t at, const void *p, uint32_t n) { const uint32_t *v = p; if (p) for (uint32_t i = 0; i < n; i++) put(at + i, v[i]); }
static uint64_t mix(uint64_t h, uint64_t w) { h = (h ^ w) * 0x9E3779B97F4A7C15ull; return h ^ h >> 29; }
static void fold(uint32_t what, int n) { uint64_t h = mix(0, what); for (int i = 1; i <= n; i++) h = mix(h, A32(i)); frame_hash = mix(frame_hash, h); }
static void fold_data(const void *p, uint32_t bytes) { const uint8_t *b = p; uint64_t h = 0, w; for (uint32_t i = 0; p && i + 8 <= bytes; i += 8) memcpy(&w, b + i, 8), h = mix(h, w); frame_hash = mix(frame_hash, h); }
static sblock *sb_of(uint32_t g, int make) {
    for (uint32_t i = 0; i < n_sbs; i++) if (sbs[i].guest == g) return &sbs[i];
    if (!make) return NULL;
    sbs = realloc(sbs, (n_sbs + 1) * sizeof *sbs); sblock *b = &sbs[n_sbs++]; memset(b, 0, sizeof *b); b->guest = g; return b;
}
static void sb_set(sblock *b, const uint16_t *at, const uint32_t *v, uint32_t n) {     // the last value for each word wins
    static int32_t last[W_ALL]; for (uint32_t i = 0; i < n; i++) last[at[i]] = (int32_t)i + 1;
    free(b->at), free(b->v); b->at = malloc(n * sizeof *b->at + 2), b->v = malloc(n * sizeof *b->v + 4); b->n = 0;
    for (uint32_t i = 0; i < n; i++) if (last[at[i]] == (int32_t)i + 1) b->at[b->n] = at[i], b->v[b->n++] = v[i];
    for (uint32_t i = 0; i < n; i++) last[at[i]] = 0;
}
static void track(int k, int s, int after) {
    if (!d_rs) {
        d_rs = slot_named(K_dev, "SetRenderState"), d_ss = slot_named(K_dev, "SetSamplerState"), d_tss = slot_named(K_dev, "SetTextureStageState"), d_tex = slot_named(K_dev, "SetTexture");
        d_vs = slot_named(K_dev, "SetVertexShader"), d_ps = slot_named(K_dev, "SetPixelShader"), d_decl = slot_named(K_dev, "SetVertexDeclaration"), d_fvf = slot_named(K_dev, "SetFVF");
        d_ib = slot_named(K_dev, "SetIndices"), d_strm = slot_named(K_dev, "SetStreamSource"), d_freq = slot_named(K_dev, "SetStreamSourceFreq"), d_scissor = slot_named(K_dev, "SetScissorRect");
        d_viewport = slot_named(K_dev, "SetViewport"), d_rt = slot_named(K_dev, "SetRenderTarget"), d_ds = slot_named(K_dev, "SetDepthStencilSurface");
        d_vsf = slot_named(K_dev, "SetVertexShaderConstantF"), d_psf = slot_named(K_dev, "SetPixelShaderConstantF"), d_vsi = slot_named(K_dev, "SetVertexShaderConstantI");
        d_psi = slot_named(K_dev, "SetPixelShaderConstantI"), d_vsb = slot_named(K_dev, "SetVertexShaderConstantB"), d_psb = slot_named(K_dev, "SetPixelShaderConstantB");
        d_make_vs = slot_named(K_dev, "CreateVertexShader"), d_make_ps = slot_named(K_dev, "CreatePixelShader");
        d_begin_sb = slot_named(K_dev, "BeginStateBlock"), d_end_sb = slot_named(K_dev, "EndStateBlock"), d_create_sb = slot_named(K_dev, "CreateStateBlock");
        d_dp = slot_named(K_dev, "DrawPrimitive"), d_dip = slot_named(K_dev, "DrawIndexedPrimitive"), d_dpup = slot_named(K_dev, "DrawPrimitiveUP"), d_dipup = slot_named(K_dev, "DrawIndexedPrimitiveUP");
        d_clear = slot_named(K_dev, "Clear"), d_transform = slot_named(K_dev, "SetTransform"), d_material = slot_named(K_dev, "SetMaterial"), d_light = slot_named(K_dev, "SetLight");
        d_light_on = slot_named(K_dev, "LightEnable"), d_clip = slot_named(K_dev, "SetClipPlane");
    }
    if (k == K_sb && !after) {
        sblock *b = sb_of(A32(0), 0); if (!b) return;
        if (s == 4) for (uint32_t i = 0; i < b->n; i++) b->v[i] = cur[b->at[i]];          // Capture
        if (s == 5) for (uint32_t i = 0; i < b->n; i++) put(b->at[i], b->v[i]);           // Apply
        return;
    }
    if (k != K_dev) return;
    uint32_t a = A32(1), b = A32(2), c = A32(3); int i;
    if (after) {
        if (s == d_end_sb) { recording = 0; if (a && MEM32(a)) sb_set(sb_of(MEM32(a), 1), rec_at, rec_v, rec_n); rec_n = 0; }
        else if ((s == d_make_vs || s == d_make_ps) && b && MEM32(b)) shader_made(MEM32(b), APTR(1));
        else if (s == d_create_sb && b && MEM32(b)) {                          // all of the state, as it is now (any type: all is the safe guess)
            static uint16_t all[W_ALL]; for (uint32_t w = 0; w < W_ALL; w++) all[w] = (uint16_t)w;
            sb_set(sb_of(MEM32(b), 1), all, cur, W_ALL);
        }
        return;
    }
    if (s == d_rs) put(W_RS + (a & 255), b);
    else if (s == d_ss) { if ((i = sampler(a)) >= 0 && b < 16) put(W_SS + i * 16 + b, c); }
    else if (s == d_tss) { if (a < 8 && b < 33) put(W_TSS + a * 33 + b, c); }
    else if (s == d_tex) { if ((i = sampler(a)) >= 0) put(W_TEX + i, b); }
    else if (s == d_vs) put(W_VS, a); else if (s == d_ps) put(W_PS, a); else if (s == d_decl) put(W_DECL, a); else if (s == d_fvf) put(W_FVF, a); else if (s == d_ib) put(W_IB, a);
    else if (s == d_strm) { if (a < 4) put(W_STRM + 3 * a, b), put(W_STRM + 3 * a + 1, c), put(W_STRM + 3 * a + 2, A32(4)); }
    else if (s == d_freq) { if (a < 4) put(W_FREQ + a, b); }
    else if (s == d_scissor) put_n(W_SCISSOR, APTR(1), 4);
    else if (s == d_viewport) put_n(W_VIEWPORT, APTR(1), 6);
    else if (s == d_rt) { if (a < 4) cur[W_RT + a] = b; }
    else if (s == d_ds) cur[W_DS] = a;
    else if (s == d_vsf) { if (a + c <= 256) put_n(W_VSF + 4 * a, APTR(2), 4 * c); }
    else if (s == d_psf) { if (a + c <= 224) put_n(W_PSF + 4 * a, APTR(2), 4 * c); }
    else if (s == d_vsi) { if (a + c <= 16) put_n(W_VSI + 4 * a, APTR(2), 4 * c); }
    else if (s == d_psi) { if (a + c <= 16) put_n(W_PSI + 4 * a, APTR(2), 4 * c); }
    else if (s == d_vsb) { if (a + c <= 16) put_n(W_VSB + a, APTR(2), c); }
    else if (s == d_psb) { if (a + c <= 16) put_n(W_PSB + a, APTR(2), c); }
    else if (s == d_begin_sb) recording = 1, rec_n = 0;
    else if (s == d_dp || s == d_dip || s == d_dpup || s == d_dipup) {
        uint64_t h = 0, w; for (uint32_t x = 0; x < W_SS; x += 2) memcpy(&w, &cur[x], 8), h = mix(h, w);       // render states
        for (uint32_t x = W_VS; x < W_VSF; x++) h = mix(h, cur[x]);                                                 // shaders, buffers, view
        reads_t *v = reads_of(cur[W_VS]), *p = reads_of(cur[W_PS]); static reads_t all; if (!all.guest) memset(&all, 0xFF, sizeof all), all.guest = 1;
        if (!v) v = &all; if (!p) p = cur[W_PS] ? &all : NULL;
        for (uint32_t x = 0; x < 256; x++) if (v->f[x / 64] >> (x % 64) & 1) for (int y = 0; y < 4; y++) h = mix(h, cur[W_VSF + 4 * x + y]);
        for (uint32_t x = 0; x < 16; x++) { if (v->i >> x & 1) for (int y = 0; y < 4; y++) h = mix(h, cur[W_VSI + 4 * x + y]); if (v->b >> x & 1) h = mix(h, cur[W_VSB + x]); }
        if (p) {
            for (uint32_t x = 0; x < 224; x++) if (p->f[x / 64] >> (x % 64) & 1) for (int y = 0; y < 4; y++) h = mix(h, cur[W_PSF + 4 * x + y]);
            for (uint32_t x = 0; x < 16; x++) { if (p->i >> x & 1) for (int y = 0; y < 4; y++) h = mix(h, cur[W_PSI + 4 * x + y]); if (p->b >> x & 1) h = mix(h, cur[W_PSB + x]); }
            for (uint32_t x = 0; x < 16; x++) if (p->smp >> x & 1) { h = mix(h, cur[W_TEX + x]); for (int y = 0; y < 16; y++) h = mix(h, cur[W_SS + 16 * x + y]); }
        } else for (uint32_t x = W_SS; x < W_VS; x++) h = mix(h, cur[x]);                                       // fixed function: all stages
        diff_draw(h); frame_hash = mix(frame_hash, h); fold((uint32_t)s, s == d_dip ? 6 : s == d_dp ? 3 : s == d_dpup ? 2 : 4); frame_draws++;
    }
    else if (recording) return;
    else if (s == d_clear) fold((uint32_t)s, 6);
    else if (s == d_transform) { fold((uint32_t)s, 1); fold_data(APTR(2), 64); }
    else if (s == d_material) fold_data(APTR(1), 68);
    else if (s == d_light) { fold((uint32_t)s, 1); fold_data(APTR(2), 104); }
    else if (s == d_light_on || s == d_clip) fold((uint32_t)s, 2);
}
// D3DSTATE_DIFF=1 (with an A/B switch that alternates frames, such as DRAW_NOSAVE=alt): find the first draw whose state
// differs between an even and an odd frame, then log which words of the state differ there.
static int diff_phase = -1; static uint32_t *draw_hash, draw_cap, diff_at, diff_count; static uint32_t *snap;
static const char *word_name(uint32_t w, char *b) {
    if (w < W_SS) sprintf(b, "render state %u", w); else if (w < W_TSS) sprintf(b, "sampler %u state %u", (w - W_SS) / 16, (w - W_SS) % 16);
    else if (w < W_TEX) sprintf(b, "texture stage %u state %u", (w - W_TSS) / 33, (w - W_TSS) % 33); else if (w < W_VS) sprintf(b, "texture %u", w - W_TEX);
    else if (w < W_VSF) sprintf(b, "word %u (shaders, buffers, view)", w); else if (w < W_PSF) sprintf(b, "vertex constant %u.%u", (w - W_VSF) / 4, (w - W_VSF) % 4);
    else if (w < W_VSI) sprintf(b, "pixel constant %u.%u", (w - W_PSF) / 4, (w - W_PSF) % 4); else sprintf(b, "int/bool constant word %u", w);
    return b;
}
static int is_read(uint32_t w) {                // does the draw now bound read this word of the state?
    reads_t *v = reads_of(cur[W_VS]), *p = reads_of(cur[W_PS]);
    if (w < W_SS || (w >= W_VS && w < W_VSF)) return 1;
    if (w >= W_VSF && w < W_PSF) { uint32_t x = (w - W_VSF) / 4; return !v || v->f[x / 64] >> (x % 64) & 1; }
    if (w >= W_PSF && w < W_VSI) { uint32_t x = (w - W_PSF) / 4; return cur[W_PS] && (!p || p->f[x / 64] >> (x % 64) & 1); }
    if (!cur[W_PS]) return 1;
    if (w >= W_SS && w < W_TSS) { uint32_t x = (w - W_SS) / 16; return !p || p->smp >> x & 1; }
    if (w >= W_TEX && w < W_VS) { uint32_t x = w - W_TEX; return !p || p->smp >> x & 1; }
    return w >= W_VSI;
}
static void diff_draw(uint64_t h) {
    if (diff_phase < 0) return;
    uint32_t d = frame_draws, odd = port_frames & 1;
    if (diff_phase == 0 && !odd) { if (d >= draw_cap) draw_cap = d + 4096, draw_hash = realloc(draw_hash, draw_cap * 4); draw_hash[d] = (uint32_t)h; }
    else if (diff_phase == 1 && odd && d < draw_cap && draw_hash[d] != (uint32_t)h) { if (diff_at == ~0u) diff_at = d; diff_count++; }
    else if (diff_phase == 2 && !odd && d == diff_at) { snap = malloc(sizeof cur); memcpy(snap, cur, sizeof cur); }
    else if (diff_phase == 3 && odd && d == diff_at && snap) {
        int n = 0; char b[64];
        extern uint32_t port_effect_now;
        port_log("d3d state at draw %u: effect %08X, vertex shader %08X, pixel shader %08X (%s)", d, port_effect_now, cur[W_VS], cur[W_PS], reads_of(cur[W_PS]) ? "table read" : "no table");
        for (uint32_t w = 0; w < W_ALL; w++) if (cur[w] != snap[w] && is_read(w) && n++ < 60) port_log("d3d state differs at draw %u: %s is %08X on the odd frame, %08X on the even", d, word_name(w, b), cur[w], snap[w]);
        port_log("d3d state: %d words that the draw reads differ at draw %u", n, d);
    }
}
static void diff_frame(void) {
    if (diff_phase < 0 || port_frames < 1300) return;
    int odd = port_frames & 1;
    if (diff_phase == 0 && !odd) diff_phase = 1, diff_at = ~0u, diff_count = 0;
    else if (diff_phase == 1 && odd) { port_log("d3d state: %u of %u draws differ, the first is %d", diff_count, frame_draws, (int)diff_at); diff_phase = diff_at == ~0u ? -1 : 2; }
    else if (diff_phase == 2 && !odd) diff_phase = 3;
    else if (diff_phase == 3 && odd) diff_phase = -1;
}
static void track_frame(void) {
    if (!tracking) return;
    diff_frame();
    port_log("d3d state, frame %u: %016llX, %u draws", port_frames, (unsigned long long)frame_hash, frame_draws);
    frame_hash = 0, frame_draws = 0;
}

// ---- TRACE=d3dcount: the game's Direct3D calls a frame, by method, and how many set what is already set (as far as we can
// tell: a state block's Apply or a Reset makes our copy unknown). Every 300 frames, the 24 most called. For stage 4 of the plan.
static uint32_t calls[K_count][128], same[K_count][128], sb_apply, counted_from;
static uint32_t rs[256], ss[20][16], tx[24], strm[4][3], one[5]; static float vsc[256 * 4], psc[224 * 4];
static int s_rs, s_ss, s_tx, s_vsc, s_psc, s_strm, s_ib, s_decl, s_vs, s_ps, s_fvf;
static void forget_state(void) { memset(rs, 0xEE, sizeof rs); memset(ss, 0xEE, sizeof ss); memset(tx, 0xEE, sizeof tx); memset(strm, 0xEE, sizeof strm); memset(one, 0xEE, sizeof one); memset(vsc, 0xEE, sizeof vsc); memset(psc, 0xEE, sizeof psc); }
static int set1(uint32_t *was, uint32_t v) { int s = *was == v; *was = v; return s; }
static int setf(float *was, uint32_t at, uint32_t n, uint32_t most) { if (at + n > most) return 0; float *v = (float *)APTR(2); int s = !memcmp(was + 4 * at, v, 16 * n); memcpy(was + 4 * at, v, 16 * n); return s; }
static void count_call(int k, int s) {
    if (s >= 128) return;
    calls[k][s]++; if (k == K_sb && s == 5) sb_apply++, forget_state();
    if (k != K_dev) return;
    uint32_t a = A32(1), b = A32(2), c = A32(3); int r = 0;
    if (s == s_rs) r = a < 256 && set1(&rs[a], b);
    else if (s == s_ss) r = a < 20 && b < 16 && set1(&ss[a][b], c);
    else if (s == s_tx) r = a < 24 && set1(&tx[a], b);
    else if (s == s_vsc) r = setf(vsc, a, c, 256);
    else if (s == s_psc) r = setf(psc, a, c, 224);
    else if (s == s_strm) r = a < 4 && set1(&strm[a][0], b) & set1(&strm[a][1], c) & set1(&strm[a][2], A32(4));
    else if (s == s_ib) r = set1(&one[0], a); else if (s == s_decl) r = set1(&one[1], a); else if (s == s_vs) r = set1(&one[2], a);
    else if (s == s_ps) r = set1(&one[3], a); else if (s == s_fvf) r = set1(&one[4], a);
    same[k][s] += r;
}
static void count_frame(void) {
    if (!counting) return;
    if (!counted_from) {
        counted_from = port_frames, forget_state();
        s_rs = slot_named(K_dev, "SetRenderState"), s_ss = slot_named(K_dev, "SetSamplerState"), s_tx = slot_named(K_dev, "SetTexture"), s_vsc = slot_named(K_dev, "SetVertexShaderConstantF");
        s_psc = slot_named(K_dev, "SetPixelShaderConstantF"), s_strm = slot_named(K_dev, "SetStreamSource"), s_ib = slot_named(K_dev, "SetIndices"), s_decl = slot_named(K_dev, "SetVertexDeclaration");
        s_vs = slot_named(K_dev, "SetVertexShader"), s_ps = slot_named(K_dev, "SetPixelShader"), s_fvf = slot_named(K_dev, "SetFVF");
        memset(calls, 0, sizeof calls), memset(same, 0, sizeof same), sb_apply = 0; return;
    }
    uint32_t n = port_frames - counted_from; if (n < 300) return;
    char line[3000]; int at = 0; uint64_t all = 0, all_same = 0;
    for (int k = 0; k < K_count; k++) for (int s = 0; s < 128; s++) all += calls[k][s], all_same += same[k][s];
    for (int top = 0; top < 24; top++) {
        int bk = -1, bs = -1; uint32_t most = 0;
        for (int k = 0; k < K_count; k++) for (int s = 0; s < 128; s++) if (calls[k][s] > most) most = calls[k][s], bk = k, bs = s;
        if (bk < 0) break;
        at += snprintf(line + at, sizeof line - at, "%s %s %.0f", top ? "," : "", V_all[bk][bs].name, (double)most / n);
        if (same[bk][bs]) at += snprintf(line + at, sizeof line - at, " (%.0f%% same)", 100.0 * same[bk][bs] / most);
        calls[bk][bs] = 0;
    }
    port_log("d3d calls, frames %u-%u: %.0f a frame, %.0f%% setting what was set, %.1f state block applies a frame; %s", counted_from, port_frames, (double)all / n, all ? 100.0 * all_same / all : 0, (double)sb_apply / n, line);
    memset(calls, 0, sizeof calls), memset(same, 0, sizeof same), sb_apply = 0, counted_from = port_frames;
}

// ---- wrappers, found again by host pointer so the game sees one object per object
static uint32_t vtables[K_count]; enum { NB = 1 << 16 };
typedef struct node { struct node *next; void *host; uint32_t guest; int kind; uint64_t bytes; int pool; void *who[10]; } node_t;
static node_t *bucket[NB]; static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static node_t **slot_of(void *h) { return &bucket[(uintptr_t)h * 0x9E3779B97F4A7C15ull >> 48]; }
static void lock_count(node_t *n, int sign);
static uint32_t wrap(void *host, int kind) {
    if (!host) return 0;
    pthread_mutex_lock(&mx); node_t *n = *slot_of(host); while (n && n->host != host) n = n->next;
    if (!n || n->kind != kind) {                         // new, or an address reused by another kind of object
        if (!vtables[kind]) vtables[kind] = hle_com_vtable(V_all[kind]);
        uint32_t g = hle_va(hle_alloc(16)); MEM32(g) = vtables[kind]; MEM32(g + 4) = (uint32_t)kind; *(void **)hle_ptr(g + 8) = host;
        if (!n) { n = malloc(sizeof *n); n->host = host; n->next = *slot_of(host); *slot_of(host) = n; } else lock_count(n, -1);
        n->guest = g; n->kind = kind; lock_count(n, 1);
    }
    uint32_t g = n->guest; pthread_mutex_unlock(&mx); return g;
}
static void m_AddRef(void) { void *h = this_host(); RET(((uint32_t (*)(void *))VT(h, 1))(h), 1); }
static void m_Release(void) {
    uint32_t g = A32(0); void *h = host_of(g); uint32_t r = ((uint32_t (*)(void *))VT(h, 2))(h);
    if (!r) { pthread_mutex_lock(&mx); node_t **p = slot_of(h); while (*p && (*p)->host != h) p = &(*p)->next; if (*p && (*p)->guest == g) { node_t *d = *p; *p = d->next; lock_count(d, -1); free(d); hle_free(hle_ptr(g)); } pthread_mutex_unlock(&mx); }
    RET(r, 1);
}
static int tex_kind(void *o) { if (!o) return K_tex; uint32_t t = ((uint32_t (*)(void *))VT(o, 10))(o); return t == 4 ? K_voltex : t == 5 ? K_cube : K_tex; }   // GetType
static int iid_kind(const uint8_t *iid, int self) {      // which interface a GUID names, by its first word
    static const struct { uint32_t d; int k; } T[] = { { 0x81BDCBCA, K_d3d }, { 0xD0223B96, K_dev }, { 0x85C31227, K_tex }, { 0x2518526C, K_voltex }, { 0x24F416E6, K_vol }, { 0xFFF32F81, K_cube }, { 0x0CFBAF3A, K_surf }, { 0xB64BB1B5, K_vb }, { 0x7C9DD65E, K_ib }, { 0xEFC5557E, K_vs }, { 0x6D3BDBDC, K_ps }, { 0xB07C4FE5, K_sb }, { 0xD9771460, K_query }, { 0xDD13C59C, K_decl }, { 0x794950F2, K_swap } };
    uint32_t d; memcpy(&d, iid, 4); for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (T[i].d == d) return T[i].k;
    return self;
}
static void m_QueryInterface(void) {
    uint32_t g = A32(0), out = A32(2); void *h = host_of(g), *o = NULL; uint32_t r = ((uint32_t (*)(void *, void *, void **))VT(h, 0))(h, APTR(1), &o);
    if (out) MEM32(out) = (int32_t)r < 0 ? 0 : o == h ? g : wrap(o, iid_kind(APTR(1), (int)MEM32(g + 4)));
    RET(r, 3);
}
static void container(int slot) {
    void *h = this_host(), *o = NULL; uint32_t out = A32(2); uint32_t r = ((uint32_t (*)(void *, void *, void **))VT(h, slot))(h, APTR(1), &o);
    int k = iid_kind(APTR(1), -1); if (k < 0 && o) { uint32_t d = MEM32(A32(1)); k = d == 0x580CA87E || d == 0x05EEC05D ? tex_kind(o) : K_dev; }   // BaseTexture9, Resource9
    if (out) MEM32(out) = (int32_t)r < 0 ? 0 : wrap(o, k); RET(r, 3);
}
static void m_surf_GetContainer(void) { container(S_surf_GetContainer); }
static void m_vol_GetContainer(void) { container(S_vol_GetContainer); }

// ---- Lock: the pointers come from guest memory (reserve below), so they only lose their upper half
static uint32_t guest_ptr(void *p) { uint64_t g = (uint64_t)p - RECOMP_MEM_BASE; if (p && g >> 32) hle_fatal("Lock returned %p, outside guest memory", p); return p ? (uint32_t)g : 0; }
typedef struct { int32_t pitch; void *bits; } hrect; typedef struct { int32_t row, slice; void *bits; } hbox;
static void put_rect(uint32_t g, uint32_t r, hrect *l) { if (g && (int32_t)r >= 0) MEM32(g) = (uint32_t)l->pitch, MEM32(g + 4) = guest_ptr(l->bits); else if (g) MEM32(g) = MEM32(g + 4) = 0; }
static void put_box(uint32_t g, uint32_t r, hbox *l) { if (g && (int32_t)r >= 0) MEM32(g) = (uint32_t)l->row, MEM32(g + 4) = (uint32_t)l->slice, MEM32(g + 8) = guest_ptr(l->bits); }
static void m_tex_LockRect(void) { void *h = this_host(); hrect l = { 0 }; uint32_t r = ((uint32_t (*)(void *, uint32_t, hrect *, void *, uint32_t))VT(h, S_tex_LockRect))(h, A32(1), &l, APTR(3), A32(4)); put_rect(A32(2), r, &l); CHECK("tex.LockRect", r); RET(r, 5); }
static void m_cube_LockRect(void) { void *h = this_host(); hrect l = { 0 }; uint32_t r = ((uint32_t (*)(void *, uint32_t, uint32_t, hrect *, void *, uint32_t))VT(h, S_cube_LockRect))(h, A32(1), A32(2), &l, APTR(4), A32(5)); put_rect(A32(3), r, &l); CHECK("cube.LockRect", r); RET(r, 6); }
static void m_surf_LockRect(void) { void *h = this_host(); hrect l = { 0 }; uint32_t r = ((uint32_t (*)(void *, hrect *, void *, uint32_t))VT(h, S_surf_LockRect))(h, &l, APTR(2), A32(3)); put_rect(A32(1), r, &l); CHECK("surf.LockRect", r); RET(r, 4); }
static void m_voltex_LockBox(void) { void *h = this_host(); hbox l = { 0 }; uint32_t r = ((uint32_t (*)(void *, uint32_t, hbox *, void *, uint32_t))VT(h, S_voltex_LockBox))(h, A32(1), &l, APTR(3), A32(4)); put_box(A32(2), r, &l); CHECK("voltex.LockBox", r); RET(r, 5); }
static void m_vol_LockBox(void) { void *h = this_host(); hbox l = { 0 }; uint32_t r = ((uint32_t (*)(void *, hbox *, void *, uint32_t))VT(h, S_vol_LockBox))(h, &l, APTR(2), A32(3)); put_box(A32(1), r, &l); CHECK("vol.LockBox", r); RET(r, 4); }
static void buffer_lock(int slot, const char *what) { void *h = this_host(), *p = NULL; uint32_t r = ((uint32_t (*)(void *, uint32_t, uint32_t, void **, uint32_t))VT(h, slot))(h, A32(1), A32(2), &p, A32(4)); if (A32(3)) MEM32(A32(3)) = (int32_t)r < 0 ? 0 : guest_ptr(p); CHECK(what, r); RET(r, 5); }
static void m_vb_Lock(void) { buffer_lock(S_vb_Lock, "vb.Lock"); }
static void m_ib_Lock(void) { buffer_lock(S_ib_Lock, "ib.Lock"); }
static void m_surf_GetDC(void) { if (A32(1)) MEM32(A32(1)) = 0; failed("surf.GetDC is not supported", 0x8876086C); RET(0x8876086Cu, 2); }
static void m_surf_ReleaseDC(void) { RET(0x8876086Cu, 2); }

// ---- devices: the window handle is an NSView on the other side, and the picture is always in a window
typedef struct { uint32_t w, h, fmt, count, ms, msq, swap, pad; void *wnd; uint32_t windowed, autods, dsfmt, flags, hz, interval; } hpp;
static uint32_t last_hwnd, asked_windowed = 1, asked_hz;
void port_fullscreen(int on);
static void pp_in(uint32_t g, hpp *p, uint32_t hwnd) {
    memset(p, 0, sizeof *p); for (int i = 0; i < 7; i++) (&p->w)[i] = MEM32(g + 4 * i);
    uint32_t w = MEM32(g + 28) ? MEM32(g + 28) : hwnd; if (w) last_hwnd = w; asked_windowed = MEM32(g + 32); asked_hz = MEM32(g + 48);
    if (!asked_windowed && p->w && hwnd != 0xFFFFFFFF) {        // full screen: Direct3D makes the window cover the mode
        int l, t, r, b; if (hle_window_screen_rect(last_hwnd, &l, &t, &r, &b) && (l || t || r - l != (int)p->w || b - t != (int)p->h)) { uint32_t x[6] = { last_hwnd, 0, 0, p->w, p->h, 0 }; hle_call_guest(hle_resolve("MoveWindow"), 6, x); }
    }
    p->wnd = port_view(last_hwnd); static int first = 1; if (first) port_fullscreen(!asked_windowed), first = 0;     // the game's setting at start; later the player's switch decides
    p->windowed = 1; p->autods = MEM32(g + 36); p->dsfmt = MEM32(g + 40); p->flags = MEM32(g + 44); p->interval = MEM32(g + 52);
    port_log("present parameters: %ux%u format %u, %u back buffers, multisample %u, swap %u, %s, depth %u/%u, interval %X", p->w, p->h, p->fmt, p->count, p->ms, p->swap, asked_windowed ? "windowed" : "full screen", p->autods, p->dsfmt, p->interval);
}
static void pp_out(uint32_t g, hpp *p) { for (int i = 0; i < 7; i++) MEM32(g + 4 * i) = (&p->w)[i]; MEM32(g + 28) = last_hwnd; MEM32(g + 32) = asked_windowed; MEM32(g + 36) = p->autods; MEM32(g + 40) = p->dsfmt; MEM32(g + 44) = p->flags; MEM32(g + 48) = asked_hz; MEM32(g + 52) = p->interval; }
static void m_d3d_CreateDevice(void) {                   // (adapter, type, focus window, flags, &pp, &out)
    void *h = this_host(), *o = NULL; hpp p; pp_in(A32(5), &p, A32(3));
    uint32_t r = ((uint32_t (*)(void *, uint32_t, uint32_t, void *, uint32_t, hpp *, void **))VT(h, S_d3d_CreateDevice))(h, A32(1), A32(2), p.wnd, A32(4), &p, &o);
    port_log("CreateDevice(flags %X) -> %08X", A32(4), r); pp_out(A32(5), &p); if (A32(6)) MEM32(A32(6)) = (int32_t)r < 0 ? 0 : wrap(o, K_dev); RET(r, 7);
}
static void m_d3d_GetAdapterMonitor(void) { RET(0x10001, 2); }
// The game's resolution list: every size the screen the game is on shows with its own pixels (screen.m), the same list
// as the Settings window's, in 32 bits (X8R8G8B8) and 16 (R5G6B5) as mtld3d gave it. mtld3d's own list is the main
// display's alone, from 1920 x 1200 up.
int port_screen_sizes(int (*out)[2], int max); void port_screen_panel(int *w, int *h); int port_screen_hz(void);
static int listed_format(uint32_t f) { return f == 22 || f == 23; }
static void m_d3d_GetAdapterModeCount(void) { int s[96][2]; RET(!A32(1) && listed_format(A32(2)) ? port_screen_sizes(s, 96) : 0, 3); }
static void m_d3d_EnumAdapterModes(void) {               // (adapter, format, mode, &D3DDISPLAYMODE)
    int s[96][2], n = port_screen_sizes(s, 96); uint32_t i = A32(3), p = A32(4);
    if (A32(1) || !listed_format(A32(2)) || i >= (uint32_t)n || !p) RET(0x8876086Cu, 5);
    MEM32(p) = (uint32_t)s[i][0], MEM32(p + 4) = (uint32_t)s[i][1], MEM32(p + 8) = (uint32_t)port_screen_hz(), MEM32(p + 12) = A32(2); RET(0, 5);
}
static void m_d3d_GetAdapterDisplayMode(void) {          // (adapter, &D3DDISPLAYMODE): the panel, as the desktop's mode
    uint32_t p = A32(2); int w, h; if (A32(1) || !p) RET(0x8876086Cu, 3);
    port_screen_panel(&w, &h); MEM32(p) = (uint32_t)w, MEM32(p + 4) = (uint32_t)h, MEM32(p + 8) = (uint32_t)port_screen_hz(), MEM32(p + 12) = 22; RET(0, 3);
}
static void m_dev_Reset(void) { void *h = this_host(); hpp p; pp_in(A32(1), &p, 0); uint32_t r = ((uint32_t (*)(void *, hpp *))VT(h, S_dev_Reset))(h, &p); port_log("Reset -> %08X", r); pp_out(A32(1), &p); RET(r, 2); }
// The game draws as fast as it can, so we hold it to 60 frames a second, or to 30 on battery when the player's setting asks for it and the camera stands still.
// A slower display sets its own pace; we also hold to it when the window is covered and presenting doesn't wait. FPS=n sets another limit, FPS=0 none
// Rest: in a city, with the game paused, the camera still and no input for a second, the picture doesn't change (Roma et Nero
// gave the same picture, pixel for pixel, for 18 s), yet the game draws it as fast as it can. Then we hold it to port_rest_rate()
// (5) frames a second, waiting for input instead of sleeping, so a click or a key wakes it at once. Not with FPS set (tests).
// port_pace_work and port_pace_period: how long the game takes for a frame, averaged over recent frames, and the time a frame
// may take (0: no limit), in ns; skeletons.c samples ahead on all cores only when the game falls behind
double port_frame_limit(void); int port_camera_moved(void); uint32_t port_moved_at; double port_pace_work, port_pace_period;
static void pace(int moved) {
    static double limit, top, fixed, rest, game_was; static uint64_t next, asked, moved_at, back, changed_at; uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (back) port_pace_work += ((double)(now - back) - port_pace_work) / 16;
    if (now - asked > 1000000000u) { const char *e = getenv("FPS"); fixed = e ? atof(e) : -1; limit = port_frame_limit(); top = port_refresh() * 1.02; rest = port_rest_rate(); asked = now; }      // a power cable is noticed within a second
    if (moved) moved_at = now;
    double game = port_game_time(); if (game != game_was || port_frames - port_scene_frame > 2) changed_at = now; game_was = game;     // running, or not in a city
    uint64_t last = changed_at > moved_at ? changed_at : moved_at; if (port_input_ns > last) last = port_input_ns;
    int resting = fixed < 0 && rest > 0 && now - last > 1000000000u;
    double rate = fixed >= 0 ? fixed : resting ? fmin(rest, limit) : fmin(now - moved_at < 300000000u ? fmax(limit, 60) : limit, top);
    static double was; if (rate != was && port_trace("pace")) port_log("frame limit %.1f from frame %u", rate, port_frames); was = rate;
    port_pace_period = rate > 0 ? 1e9 / rate : 0; if (rate <= 0) { back = now; return; }
    uint64_t per = (uint64_t)(1e9 / rate);
    if (now >= next) next = now + per;
    else if (resting && port_wait_event((next - now) / 1e9)) next = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);      // input: on at once, at the full rate
    else { if (!resting) { struct timespec t = { 0, (long)(next - now) }; nanosleep(&t, NULL); } next += per; }
    back = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}
static void m_dev_Present(void) { void *h = this_host(); count_frame(); track_frame(); port_frames++; port_frame(h); void *a = APTR(1), *b = APTR(2); int moved = port_camera_moved(); if (moved) port_moved_at = port_frames; hle_block_begin(); pace(moved); uint32_t r = ((uint32_t (*)(void *, void *, void *, void *, void *))VT(h, S_dev_Present))(h, a, b, NULL, NULL); hle_block_end(); CHECK("dev.Present", r); RET(r, 5); }
static void m_dev_GetCreationParameters(void) { uint32_t p = A32(1); struct { uint32_t a, t; void *w; uint32_t f; } c = { 0 }; void *h = this_host(); uint32_t r = ((uint32_t (*)(void *, void *))VT(h, S_dev_GetCreationParameters))(h, &c); MEM32(p) = c.a, MEM32(p + 4) = c.t, MEM32(p + 8) = last_hwnd, MEM32(p + 12) = c.f; RET(r, 2); }
static void m_dev_CreateAdditionalSwapChain(void) { void *h = this_host(), *o = NULL; hpp p; uint32_t w = last_hwnd; pp_in(A32(1), &p, 0); last_hwnd = w; uint32_t r = ((uint32_t (*)(void *, hpp *, void **))VT(h, S_dev_CreateAdditionalSwapChain))(h, &p, &o); if (A32(2)) MEM32(A32(2)) = (int32_t)r < 0 ? 0 : wrap(o, K_swap); CHECK("dev.CreateAdditionalSwapChain", r); RET(r, 3); }
static void m_swap_Present(void) { void *h = this_host(), *dev = NULL; ((uint32_t (*)(void *, void **))VT(h, 8))(h, &dev); count_frame(); track_frame(); port_frames++; if (dev) port_frame(dev), ((uint32_t (*)(void *))VT(dev, 2))(dev); void *a = APTR(1), *b = APTR(2); uint32_t f = A32(5); int moved = port_camera_moved(); if (moved) port_moved_at = port_frames; hle_block_begin(); pace(moved); uint32_t r = ((uint32_t (*)(void *, void *, void *, void *, void *, uint32_t))VT(h, S_swap_Present))(h, a, b, NULL, NULL, f); hle_block_end(); CHECK("swap.Present", r); RET(r, 6); }
static void m_swap_GetPresentParameters(void) { void *h = this_host(); hpp p = { 0 }; uint32_t r = ((uint32_t (*)(void *, hpp *))VT(h, S_swap_GetPresentParameters))(h, &p); if ((int32_t)r >= 0) pp_out(A32(1), &p); RET(r, 2); }

// ---- screenshots, through the game's own device: SHOT=frame[,frame...] writes work/port/shot-<frame>.bmp; an entry ending in
// s is seconds since the start instead (100s writes shot-t0100.bmp), so runs at different frame rates show the same game time
static void shoot(void *dev, uint32_t frame, int secs) {
    void *bb = NULL, *cp = NULL; struct { uint32_t fmt, type, usage, pool, ms, msq, w, h; } d;
    uint32_t r = ((uint32_t (*)(void *, uint32_t, uint32_t, uint32_t, void **))VT(dev, 18))(dev, 0, 0, 0, &bb); if ((int32_t)r < 0) { port_log("shot: GetBackBuffer %08X", r); return; }
    ((uint32_t (*)(void *, void *))VT(bb, 12))(bb, &d);
    if (d.ms) {                                                                    // anti-aliased: copy it to a plain target first (CreateRenderTarget, StretchRect)
        void *rt = NULL; r = ((uint32_t (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void **, void *))VT(dev, 28))(dev, d.w, d.h, d.fmt, 0, 0, 0, &rt, NULL);
        if ((int32_t)r >= 0) r = ((uint32_t (*)(void *, void *, void *, void *, void *, uint32_t))VT(dev, 34))(dev, bb, NULL, rt, NULL, 0);
        if ((int32_t)r < 0) { port_log("shot: resolve failed %08X", r); if (rt) ((uint32_t (*)(void *))VT(rt, 2))(rt); ((uint32_t (*)(void *))VT(bb, 2))(bb); return; }
        ((uint32_t (*)(void *))VT(bb, 2))(bb); bb = rt;
    }
    r = ((uint32_t (*)(void *, uint32_t, uint32_t, uint32_t, uint32_t, void **, void *))VT(dev, 36))(dev, d.w, d.h, d.fmt, 2, &cp, NULL);
    if ((int32_t)r >= 0) r = ((uint32_t (*)(void *, void *, void *))VT(dev, 32))(dev, bb, cp);
    hrect l = { 0 }; if ((int32_t)r >= 0) r = ((uint32_t (*)(void *, hrect *, void *, uint32_t))VT(cp, 13))(cp, &l, NULL, 0x10);
    if ((int32_t)r < 0) port_log("shot: copy failed %08X", r);
    else {
        char n[300]; extern char port_root[]; if (secs >= 0) snprintf(n, sizeof n, "%s/work/port/shot-t%04d.bmp", port_root, secs); else snprintf(n, sizeof n, "%s/work/port/shot-%05u.bmp", port_root, frame); FILE *f = fopen(n, "wb"); uint32_t z = d.w * d.h * 4;
        uint8_t hd[54] = { 'B', 'M' }; uint32_t v[] = { 54 + z, 0, 54, 40, d.w, (uint32_t)-(int32_t)d.h, 1 | 32 << 16, 0, z, 2835, 2835, 0, 0 }; memcpy(hd + 2, v, 52); fwrite(hd, 54, 1, f);
        uint64_t sum = 0; for (uint32_t y = 0; y < d.h; y++) { uint8_t *p = (uint8_t *)l.bits + y * l.pitch; for (uint32_t x = 0; x < d.w; x++) { sum += p[4 * x] + p[4 * x + 1] + p[4 * x + 2]; p[4 * x + 3] = 255; } fwrite(p, 4, d.w, f); }
        fclose(f); ((uint32_t (*)(void *))VT(cp, 14))(cp); port_log("shot of frame %u, %.1f s: %ux%u, mean brightness %.2f of 255", frame, port_seconds(), d.w, d.h, (double)sum / (3.0 * d.w * d.h));
    }
    if (cp) ((uint32_t (*)(void *))VT(cp, 2))(cp); ((uint32_t (*)(void *))VT(bb, 2))(bb);
}
static void lock_census(void);
void port_frame(void *dev) {
    port_count_frame(); if (port_trace("lockmem")) lock_census();
    static const char *e = (const char *)1; if (e == (const char *)1) e = getenv("SHOT");
    static uint64_t taken;                      // the timed entries done, by position
    int i = 0; for (const char *p = e; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL, i++) {
        char *end; long v = strtol(p, &end, 10);
        if (*end == 's') { if (i < 64 && !(taken >> i & 1) && port_seconds() >= v) taken |= 1ull << i, shoot(dev, port_frames, (int)v); }
        else if ((uint32_t)v == port_frames) shoot(dev, port_frames, -1);
    }
    if (port_frames == 1) port_log("first frame presented"); else if (port_trace("frames") && port_frames % 60 == 0) { static uint64_t was; uint64_t t = clock_gettime_nsec_np(CLOCK_UPTIME_RAW); if (!was) was = t; static uint64_t cpu; uint64_t c = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID); port_log("frame %u: %.2f s since the last line, %.2f s of it busy", port_frames, (double)(t - was) / 1e9, (double)(c - cpu) / 1e9); was = t; cpu = c; }
}

// ---- TRACE=lockmem: each reserve below, and after it and every 30 s the live resources by kind and pool (bytes worked out
// from their descriptions when first wrapped), the paths that made the most buffers still alive, how the pages of the
// Lock memory window above 2 GB stand and how much the game holds below 2 GB
static uint64_t lock_at = 0x80000000u, low_at = 0x7F000000u; static volatile int lock_grew;
enum { ANY_LO = 0x10000000u };       // where the game's reservations at any address start (guest_mem.c)
static uint64_t game_holds(uint32_t below, uint32_t *top, int *regions) {         // the game's reservations from ANY_LO up to below
    uint64_t held = 0; *top = ANY_LO; *regions = 0;
    for (mach_vm_address_t r = ADDR(ANY_LO); r < ADDR(below); ) {
        mach_vm_size_t sz; vm_region_basic_info_data_64_t bi; mach_msg_type_number_t c = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t on;
        if (mach_vm_region(mach_task_self(), &r, &sz, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&bi, &c, &on) != KERN_SUCCESS || r >= ADDR(below)) break;
        if (bi.protection != VM_PROT_NONE) { uint64_t s0 = r < ADDR(ANY_LO) ? ADDR(ANY_LO) : r, e = r + sz < ADDR(below) ? r + sz : ADDR(below); held += e - s0; *top = (uint32_t)(e - ADDR(0)); ++*regions; }
        r += sz;
    }
    return held;
}
static struct { uint64_t n[4], bytes[4], made, gone; } live[K_count];
static uint64_t fmt_bytes(uint32_t f, uint64_t w, uint64_t h, uint64_t d) {
    if (f >= 0x31545844 && f <= 0x35545844 && (f & 0xFFFFFF) == 0x545844) return ((w + 3) / 4) * ((h + 3) / 4) * d * (f == 0x31545844 ? 8 : 16);   // DXT1-5
    int b = f == 28 || f == 50 || f == 41 ? 1 : (f >= 23 && f <= 26) || f == 51 || f == 60 || f == 80 || f == 81 || f == 111 ? 2 : f == 36 || f == 113 || f == 115 ? 8 : f == 116 ? 16 : 4;
    return w * h * d * b;
}
static void lock_count(node_t *n, int sign) {
    if (!port_trace("lockmem")) return;
    int k = n->kind; void *o = n->host;
    if (sign > 0) {
        uint32_t d[8] = { 0 }; n->bytes = 0; n->pool = 0;
        if (k == K_tex || k == K_cube || k == K_voltex) {
            uint32_t levels = ((uint32_t (*)(void *))VT(o, 13))(o);
            for (uint32_t l = 0; l < levels; l++) {
                memset(d, 0, sizeof d); ((uint32_t (*)(void *, uint32_t, void *))VT(o, 17))(o, l, d);
                n->bytes += k == K_voltex ? fmt_bytes(d[0], d[4], d[5], d[6]) : fmt_bytes(d[0], d[6], d[7], 1) * (k == K_cube ? 6 : 1);
            }
            n->pool = d[3] & 3;
        } else if (k == K_vb || k == K_ib) { ((uint32_t (*)(void *, void *))VT(o, 13))(o, d); n->bytes = d[4]; n->pool = d[3] & 3; }
        else if (k == K_surf) { ((uint32_t (*)(void *, void *))VT(o, 12))(o, d); n->bytes = fmt_bytes(d[0], d[6], d[7], 1); n->pool = d[3] & 3; }
        memset(n->who, 0, sizeof n->who);
        if (k == K_vb || k == K_ib || k == K_tex) { void *f[13]; int m = backtrace(f, 13); for (int i = 3; i < m; i++) n->who[i - 3] = f[i]; }
        live[k].made++;
    } else live[k].gone++;
    live[k].n[n->pool] += sign; live[k].bytes[n->pool] += sign * n->bytes;
}
static void lock_census(void) {
    static double next; int grew = lock_grew; if (!grew && port_seconds() < next) return;
    lock_grew = 0; next = port_seconds() + 30;
    enum { CHUNK = 4096 }; static int d[CHUNK]; uint64_t used = 0, reusable = 0, none = 0, ps = vm_page_size, len = lock_at - 0x80000000u;
    for (uint64_t off = 0; off < len; ) {
        mach_vm_size_t n = (len - off) / ps < CHUNK ? (len - off) / ps : CHUNK;
        if (mach_vm_page_range_query(mach_task_self(), (mach_vm_address_t)ADDR(0x80000000u) + off, n * ps, (mach_vm_address_t)d, &n) != KERN_SUCCESS || !n) break;
        for (mach_vm_size_t i = 0; i < n; i++) if (d[i] & VM_PAGE_QUERY_PAGE_REUSABLE) reusable += ps; else if (d[i] & (VM_PAGE_QUERY_PAGE_PRESENT | VM_PAGE_QUERY_PAGE_PAGED_OUT)) used += ps; else none += ps;
        off += n * ps;
    }
    char s[1500]; int at = 0; static const char *name[K_count] = { "d3d", "dev", "tex", "voltex", "vol", "cube", "surf", "vb", "ib", "vs", "ps", "sb", "query", "decl", "swap" };
    pthread_mutex_lock(&mx);
    for (int k = 0; k < K_count; k++) {
        uint64_t n = live[k].n[0] + live[k].n[1] + live[k].n[2] + live[k].n[3]; if (!n && !live[k].gone) continue;
        at += snprintf(s + at, sizeof s - at, "; %s %llu (+%llu -%llu)", name[k], n, live[k].made, live[k].gone);
        for (int p = 0; p < 4; p++) if (live[k].n[p]) at += snprintf(s + at, sizeof s - at, " %c %llu/%.1f MB", "DMSX"[p], live[k].n[p], live[k].bytes[p] / 1048576.0);
        live[k].made = live[k].gone = 0;
    }
    enum { NW = 4096 }; static struct { void **who; int kind; uint64_t n, bytes; } w[NW]; memset(w, 0, sizeof w);   // live buffers by the path that made them
    for (int b = 0; b < NB; b++) for (node_t *x = bucket[b]; x; x = x->next) {
        if (x->kind != K_vb && x->kind != K_ib && x->kind != K_tex) continue;
        uint64_t h = x->kind; for (int i = 0; i < 10; i++) h = (h ^ (uint64_t)x->who[i]) * 0x100000001B3ull;
        for (uint64_t j = h % NW; ; j = (j + 1) % NW) if (!w[j].who || (w[j].kind == x->kind && !memcmp(w[j].who, x->who, sizeof x->who))) { w[j].who = x->who; w[j].kind = x->kind; w[j].n++; w[j].bytes += x->bytes; break; }
    }
    pthread_mutex_unlock(&mx);
    for (int top = 0; top < 8; top++) {
        int best = -1; for (int j = 0; j < NW; j++) if (w[j].n && (best < 0 || w[j].n > w[best].n)) best = j;
        if (best < 0) break;
        char p[600]; int q = 0; Dl_info di;
        for (int i = 0; i < 10 && w[best].who[i]; i++) if (dladdr(w[best].who[i], &di) && di.dli_sname && !strncmp(di.dli_sname, "sub_", 4)) q += snprintf(p + q, sizeof p - q, " %s", di.dli_sname + 4);
        port_log("lock memory: %s %llu live, %.1f MB, made from%s", name[w[best].kind], w[best].n, w[best].bytes / 1048576.0, q ? p : " ?");
        w[best].n = 0;
    }
    uint32_t top; int regions; uint64_t low = game_holds(low_at, &top, &regions);
    port_log("lock memory at %.1f s, frame %u%s: %llu MB above 2 GB, %u MB below; above, pages %.0f MB in use, %.0f MB reusable, %.0f MB untouched; the game holds %llu MB below 2 GB in %d regions, up to %08X%s",
             port_seconds(), port_frames, grew ? " (grew)" : "", len >> 20, (0x7F000000u - (uint32_t)low_at) >> 20, used / 1048576.0, reusable / 1048576.0, none / 1048576.0, low >> 20, regions, top, s);
}

// ---- start: the memory behind Lock pointers. mtld3d asks for it in powers of two of 16 MB or more, aligned to their size, and
// never gives it back, though it reuses what it frees. It pads every buffer to whole 16 KB pages, so the thousands of small
// buffers of a shower or a wave of fires in a big city take over 600 MB at once (docs/playable-results.md). It comes first
// from 0x80000000 up to 0xFF000000, which nothing else in this process uses, then from 0x7F000000 down, the top of the game's
// own 2 GB, while LOW_KEEP of it stays free for the game. Without it, a create fails and the game stops with "Ran out of
// memory", or a Lock aborts the process inside mtld3d. LOCK_HIGH_MB=n takes only n MB above 2 GB, to test the rest.
enum { HIGH_END = 0xFF000000u, LOW_KEEP = 512u << 20 };
static void *reserve(void *u, size_t len, size_t align) {
    static uint64_t end; if (!end) { const char *e = getenv("LOCK_HIGH_MB"); end = e ? 0x80000000u + ((uint64_t)atoi(e) << 20) : HIGH_END; if (end > HIGH_END) end = HIGH_END; }
    uint64_t a = (lock_at + align - 1) & ~(uint64_t)(align - 1);
    if (a + len <= end && hle_vm_reserve((uint32_t)a, (uint32_t)len) == a) {
        lock_at = a + len; lock_grew = 1;
        if (port_trace("lockmem")) port_log("lock memory: %zu MB more at %.1f s, frame %u, %llu MB above 2 GB", len >> 20, port_seconds(), port_frames, (lock_at - 0x80000000u) >> 20);
        return (void *)ADDR((uint32_t)a);
    }
    uint32_t top; int regions; uint64_t held = game_holds((uint32_t)low_at, &top, &regions), b = (low_at - len) & ~(uint64_t)(align - 1);
    uint64_t free_after = b - ANY_LO > held ? b - ANY_LO - held : 0;                             // what the game could still reserve
    if (b >= top && free_after >= LOW_KEEP && hle_vm_reserve((uint32_t)b, (uint32_t)len) == b) {
        low_at = b; lock_grew = 1;
        port_log("lock memory: %zu MB more below 2 GB at %08llX, %.1f s, frame %u: %llu MB above, %llu MB below; the game holds %llu MB below 2 GB up to %08X, %llu MB left free to it",
                 len >> 20, b, port_seconds(), port_frames, (lock_at - 0x80000000u) >> 20, (0x7F000000u - low_at) >> 20, held >> 20, top, free_after >> 20);
        return (void *)ADDR((uint32_t)b);
    }
    port_log("no room for %zu MB of Lock memory: %llu MB above 2 GB, %llu MB below; the game holds %llu MB below 2 GB in %d regions up to %08X, %llu MB would be left to it",
             len >> 20, (lock_at - 0x80000000u) >> 20, (0x7F000000u - low_at) >> 20, held >> 20, regions, top, free_after >> 20);
    return NULL;
}
static void k_Direct3DCreate9(void) { void *d = Direct3DCreate9(A32(0)); port_log("Direct3DCreate9(%u) -> %s", A32(0), d ? "ok" : "failed"); RET(wrap(d, K_d3d), 1); }
static void k_zero1(void) { RET(0, 1); } static void k_zero2(void) { RET(0, 2); }
static void k_zero0(void) { RET(0, 0); }
void port_d3d_init(void) {
    static win32hle_shim t[] = { { "Direct3DCreate9", k_Direct3DCreate9 }, { "D3DPERF_BeginEvent", k_zero2 }, { "D3DPERF_EndEvent", k_zero0 }, { "D3DPERF_SetOptions", k_zero1 }, { "D3DPERF_GetStatus", k_zero0 }, { 0, 0 } };
    win32hle_register(t); counting = port_trace("d3dcount"), tracking = port_trace("d3dstate"); if (getenv("D3DSTATE_DIFF")) diff_phase = 0; int32_t r = mtld3d_set_lock_memory_source(reserve, NULL); if (r) hle_fatal("mtld3d refused our Lock memory: %08X", r);
}
