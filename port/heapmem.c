// TRACE=heapmem: what the game's heap below 2 GB holds, by the path that asked for each block. It registers its own heap and
// virtual memory imports ahead of kernel32.c's and crt.c's (a constructor runs before main), and each calls the one it stands
// for. A live block keeps its path in the free fourth word of its header (guest_mem.c); every 60 s the log gets the live bytes
// by size class (guest_mem.c rounds each block up to a class and never gives a class's freed blocks to another, so what a class
// has carved is its peak), and the paths holding the most and growing the most since 150 s. A path is the nearest KEY
// translated functions on the host stack (the game allocates over half a million blocks a second in Roma et Nero at Fast,
// so the stack is walked by its frame pointers, not by backtrace). Off, nothing is registered.
// Not in the Makefile's list: build it in by naming it in OURS on the command line (docs/playable-results.md, "Lock memory in
// big cities").
#include "port.h"
#include <dlfcn.h>
#include <mach-o/getsect.h>
#include <pthread.h>
#include <unistd.h>

recomp_func_t recomp_lookup_import(uint32_t va);   // host_lite.c
uint32_t hle_resolve_nth(const char *name, int nth);
enum { HDR = 16, MAGIC = 0x48454150, LARGE = 0xFF, NCLASS = 64, KEY = 8, DEPTH = 14, NS = 1 << 18, NREG = 1024 };
enum { ALLOC, REALLOC, FREE, VALLOC, VFREE };
static const struct { const char *name; int kind, ptr, size; } W[] = {   // argument numbers: the old block, the new size
    { "HeapAlloc", ALLOC, -1, 2 }, { "HeapReAlloc", REALLOC, 2, 3 }, { "HeapFree", FREE, 2, -1 },
    { "LocalAlloc", ALLOC, -1, 1 }, { "LocalReAlloc", REALLOC, 0, 1 }, { "LocalFree", FREE, 0, -1 },
    { "GlobalAlloc", ALLOC, -1, 1 }, { "GlobalReAlloc", REALLOC, 0, 1 }, { "GlobalFree", FREE, 0, -1 },
    { "malloc", ALLOC, -1, 0 }, { "??2@YAPAXI@Z", ALLOC, -1, 0 }, { "calloc", ALLOC, -1, 0 }, { "realloc", REALLOC, 0, 1 },
    { "free", FREE, 0, -1 }, { "??3@YAXPAX@Z", FREE, 0, -1 }, { "VirtualAlloc", VALLOC, 0, 1 }, { "VirtualFree", VFREE, 0, 1 },
};
enum { NW = sizeof W / sizeof *W };
static uint32_t orig[NW];
typedef struct { void *pc[DEPTH]; uint64_t hash; int key; int64_t live, n, made, base, prev; } site_t;
static site_t *S; static int ns = 1;              // site 0: blocks the port's own code made, not through an import
static struct { int64_t live, peak, bytes; } cls[NCLASS + 1];
static struct { uint32_t base, size; int site; } reg[NREG]; static int64_t vbytes; static int nreg;
static int64_t calls_made, calls_gone; static double base_at;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static __thread int64_t tl_blocks, tl_bytes;     // made less freed on this thread, for what one search leaves behind
// TGoalPathToMapEdge's slot 16 (0x743D10, its table at 0xA68164): the route search a person leaving the city starts. In Roma
// et Nero at Fast its nodes are most of the growth; this counts, by what it returns, the blocks each call leaves behind
// (returning 2, about 33 of 48 bytes, most of them for good).
enum { EDGE_SLOT = 0xA681A4, EDGE_SEARCH = 0x743D10 };
static struct { int64_t calls, blocks, bytes; } edge[8];
static void edge_search(void) {
    int64_t b0 = tl_blocks, y0 = tl_bytes; recomp_lookup(EDGE_SEARCH)();
    int r = g_eax < 7 ? (int)g_eax : 7;
    pthread_mutex_lock(&mx); edge[r].calls++; edge[r].blocks += tl_blocks - b0; edge[r].bytes += tl_bytes - y0; pthread_mutex_unlock(&mx);
}

static uint32_t class_size(int c) { if (c < 7) return 32u + 16u * (uint32_t)c; int k = c - 7; uint32_t p = 128u << (k / 4); return p + p / 4u * (uint32_t)(k % 4 + 1); }
static uint64_t footprint(const uint32_t *h) { return h[2] < NCLASS ? class_size((int)h[2]) : ((uint64_t)h[0] + HDR + 0xFFFF) & ~0xFFFFull; }
static uintptr_t code_lo, code_hi;                 // translated code is linked after ours: sub_00401000 up to the end of the program
static __thread uintptr_t stack_lo, stack_hi;
__attribute__((always_inline)) static inline int walk(void **f) {   // the translated functions on this thread's stack, nearest first
    if (!stack_hi) { pthread_t t = pthread_self(); stack_hi = (uintptr_t)pthread_get_stackaddr_np(t); stack_lo = stack_hi - pthread_get_stacksize_np(t); }
    int m = 0; uintptr_t *fp = __builtin_frame_address(0);
    for (int i = 0; i < 64 && m < DEPTH; i++) {
        if ((uintptr_t)fp < stack_lo || (uintptr_t)fp + 16 > stack_hi || ((uintptr_t)fp & 15)) break;
        uintptr_t pc = fp[1], *up = (uintptr_t *)fp[0]; if (pc >= code_lo && pc < code_hi) f[m++] = (void *)pc;
        if (up <= fp) break; fp = up;
    }
    return m;
}
static int site_of(void **f, int m) {                // f: m frames, the first KEY of them name the path
    int k = m < KEY ? m : KEY; uint64_t h = 1469598103934665603ull ^ (uint64_t)k; for (int i = 0; i < k; i++) h = (h ^ (uint64_t)f[i]) * 1099511628211ull;
    if (!h) h = 1;
    for (uint64_t j = h % NS; ; j = (j + 1) % NS) {
        site_t *s = &S[j]; if (!j) continue;
        if (s->hash == h && s->key == k && !memcmp(s->pc, f, k * sizeof *f)) return (int)j;
        if (!s->hash) { if (ns > NS * 3 / 4) return 0; s->hash = h; s->key = k; memcpy(s->pc, f, m * sizeof *f); ns++; return (int)j; }
    }
}
__attribute__((noinline)) static void made(uint32_t u) {
    if (u < 0x10000) return; uint32_t *h = (uint32_t *)hle_ptr(u - HDR); if (h[1] != MAGIC) return;
    void *f[DEPTH]; int m = walk(f);
    uint64_t b = footprint(h); int c = h[2] < NCLASS ? (int)h[2] : NCLASS;
    pthread_mutex_lock(&mx);
    int s = site_of(f, m); h[3] = (uint32_t)s; S[s].live += b; S[s].n++; S[s].made++; calls_made++; tl_blocks++; tl_bytes += b;
    cls[c].live++; cls[c].bytes += b; if (cls[c].live > cls[c].peak) cls[c].peak = cls[c].live;
    pthread_mutex_unlock(&mx);
}
__attribute__((noinline)) static void gone(uint32_t u) {
    if (u < 0x10000) return; uint32_t *h = (uint32_t *)hle_ptr(u - HDR); if (h[1] != MAGIC) return;
    uint64_t b = footprint(h); int c = h[2] < NCLASS ? (int)h[2] : NCLASS;
    pthread_mutex_lock(&mx);
    int s = h[3] < NS && (h[3] == 0 || S[h[3]].hash) ? (int)h[3] : 0; h[3] = 0; S[s].live -= b; S[s].n--; calls_gone++; tl_blocks--; tl_bytes -= b;
    cls[c].live--; cls[c].bytes -= b;
    pthread_mutex_unlock(&mx);
}
static void names(const site_t *s, char *p, size_t n) {
    int q = 0; Dl_info d; p[0] = 0;
    for (int i = 0; i < DEPTH && s->pc[i] && q < (int)n - 40; i++)
        if (dladdr(s->pc[i], &d) && d.dli_sname) { const char *t = strstr(d.dli_sname, "sub_"); if (t) q += snprintf(p + q, n - q, " %s", t + 4); }
    if (!q) snprintf(p, n, " (none translated)");
}
static void dump(void) {
    static int64_t *live; if (!live) live = calloc(NS, sizeof *live);
    double now = port_seconds(); int take_base = !base_at && now >= 150;
    pthread_mutex_lock(&mx);
    int64_t small = 0, carved = 0, blocks = 0;
    for (int c = 0; c < NCLASS; c++) { small += cls[c].bytes; carved += cls[c].peak * (int64_t)class_size(c); blocks += cls[c].live; }
    blocks += cls[NCLASS].live;
    port_log("heap at %.0f s: %lld blocks live through imports, %.1f MB in their classes (small %.1f MB, whose classes have carved %.1f MB at least; large %.1f MB in %lld), VirtualAlloc %.1f MB in %d; the port's own net %+.1f MB; %d paths; %lld made, %lld freed since the last line",
             now, blocks, (small + cls[NCLASS].bytes) / 1048576.0, small / 1048576.0, carved / 1048576.0, cls[NCLASS].bytes / 1048576.0, cls[NCLASS].live, vbytes / 1048576.0, nreg, S[0].live / 1048576.0, ns, calls_made, calls_gone);
    calls_made = calls_gone = 0;
    for (int r = 0; r < 8; r++) if (edge[r].calls) port_log("heap map-edge searches returning %d: %lld, leaving %+lld blocks, %+.1f MB", r, edge[r].calls, edge[r].blocks, edge[r].bytes / 1048576.0);
    int used[NCLASS] = { 0 };
    for (int top = 0; top < 8; top++) {
        int best = -1; for (int c = 0; c < NCLASS; c++) if (!used[c] && cls[c].peak && (best < 0 || cls[c].peak * (int64_t)class_size(c) > cls[best].peak * (int64_t)class_size(best))) best = c;
        if (best < 0) break; used[best] = 1;
        port_log("heap class %u B: %lld live of %lld at the peak, %.1f MB live, %.1f MB carved", class_size(best), cls[best].live, cls[best].peak, cls[best].bytes / 1048576.0, cls[best].peak * (double)class_size(best) / 1048576.0);
    }
    for (int i = 0; i < NREG; i++) if (reg[i].size >= (4u << 20)) { char p[400]; names(&S[reg[i].site], p, sizeof p); port_log("heap VirtualAlloc %08X, %.1f MB, from%s", reg[i].base, reg[i].size / 1048576.0, p); }
    for (int j = 0; j < NS; j++) live[j] = S[j].hash || !j ? S[j].live : 0;
    for (int pass = 0; pass < 2; pass++) {            // the most live, then the most grown since the base, if there is one
        if (pass && !base_at) break;
        static char shown[NS]; if (!pass) memset(shown, 0, sizeof shown);
        for (int top = 0; top < 15; top++) {
            int best = -1; int64_t bv = 0;
            for (int j = 0; j < NS; j++) { if (shown[j] || (!S[j].hash && j)) continue; int64_t v = pass ? live[j] - S[j].base : live[j]; if (v > bv) bv = v, best = j; }
            if (best < 0 || (pass && bv < (1 << 20))) break; shown[best] = 1;
            char p[600]; names(&S[best], p, sizeof p);
            port_log("heap %s %.1f MB live (%+.1f MB since %.0f s, %+.1f since the last line), %lld blocks, %lld made, from%s", pass ? "grew:" : "path:", live[best] / 1048576.0,
                     (live[best] - S[best].base) / 1048576.0, base_at, (live[best] - S[best].prev) / 1048576.0, S[best].n, S[best].made, p);
        }
    }
    for (int j = 0; j < NS; j++) { S[j].prev = live[j]; if (take_base) S[j].base = live[j]; }
    if (take_base) base_at = now;
    pthread_mutex_unlock(&mx);
}
static void *dumper(void *x) {
    (void)x;
    for (;;) {
        sleep(60);
        static int hooked; if (!hooked && MEM32(EDGE_SLOT) == EDGE_SEARCH) MEM32(EDGE_SLOT) = hle_resolve("heapmem::edge"), hooked = 1;   // the game is loaded by now
        dump();
    }
    return NULL;
}
static void start(void) { pthread_t t; pthread_create(&t, NULL, dumper, NULL); pthread_detach(t); }

__attribute__((noinline)) static void wrapped(int i) {
    static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, start);
    if (!orig[i] && !(orig[i] = hle_resolve_nth(W[i].name, 1))) hle_fatal("heapmem: no %s to stand for", W[i].name);
    uint32_t p = W[i].ptr >= 0 ? A32(W[i].ptr) : 0, n = W[i].size >= 0 ? A32(W[i].size) : 0, a2 = A32(2);
    if (W[i].kind == FREE || W[i].kind == REALLOC) gone(p);
    recomp_lookup_import(orig[i])();
    uint32_t r = g_eax;
    if (W[i].kind == ALLOC) made(r);
    else if (W[i].kind == REALLOC) { if (r) made(r); else if (p && (n || strcmp(W[i].name, "realloc"))) made(p); }   // failed: the old block lives on; crt's realloc(p, 0) frees
    else if (W[i].kind == VALLOC && r) {
        pthread_mutex_lock(&mx); int in = 0; for (int k = 0; k < NREG; k++) if (reg[k].size && r >= reg[k].base && r - reg[k].base < reg[k].size) in = 1;
        pthread_mutex_unlock(&mx);
        if (!in) {
            void *f[DEPTH]; int m = walk(f);
            pthread_mutex_lock(&mx); int s = site_of(f, m); uint32_t sz = (n + 0xFFFFu) & ~0xFFFFu;
            for (int k = 0; k < NREG; k++) if (!reg[k].size) { reg[k].base = r; reg[k].size = sz; reg[k].site = s; vbytes += sz; nreg++; S[s].live += sz; S[s].n++; S[s].made++; break; }
            pthread_mutex_unlock(&mx);
        }
    } else if (W[i].kind == VFREE && r && (a2 & 0x8000u)) {
        pthread_mutex_lock(&mx);
        for (int k = 0; k < NREG; k++) if (reg[k].size && reg[k].base == p) { vbytes -= reg[k].size; nreg--; S[reg[k].site].live -= reg[k].size; S[reg[k].site].n--; reg[k].size = 0; break; }
        pthread_mutex_unlock(&mx);
    }
}
#define WR(i) static void w##i(void) { wrapped(i); }
WR(0) WR(1) WR(2) WR(3) WR(4) WR(5) WR(6) WR(7) WR(8) WR(9) WR(10) WR(11) WR(12) WR(13) WR(14) WR(15) WR(16)
static const recomp_func_t F[] = { w0, w1, w2, w3, w4, w5, w6, w7, w8, w9, w10, w11, w12, w13, w14, w15, w16 };
_Static_assert(sizeof F / sizeof *F == NW, "one wrapper per import");
__attribute__((constructor)) static void heapmem_init(void) {
    if (!port_trace("heapmem")) return;
    static win32hle_shim t[NW + 2]; for (int i = 0; i < NW; i++) t[i].name = W[i].name, t[i].fn = F[i];
    t[NW].name = "heapmem::edge", t[NW].fn = edge_search;
    void *lo = dlsym(RTLD_DEFAULT, "sub_00401000"); Dl_info d; unsigned long n = 0;
    if (lo && dladdr(lo, &d)) { uint8_t *text = getsegmentdata((const struct mach_header_64 *)d.dli_fbase, "__TEXT", &n); code_lo = (uintptr_t)lo; code_hi = (uintptr_t)text + n; }
    if (!code_hi) hle_fatal("heapmem: no translated code to walk");
    S = calloc(NS, sizeof *S); win32hle_register(t);
}
