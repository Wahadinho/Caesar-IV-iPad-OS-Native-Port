// Translated code on all cores (docs/plan-a-skeletons-on-all-cores.md, step 2). port_parallel(n, job, ctx) runs job(ctx, i) for
// every i below n, on GCD's threads and on this one, and returns when all are done. Inside a job, port_worker_call runs translated
// code with this thread's own registers (the THREADS=1 build keeps them per thread), on a guest stack and thread block borrowed
// for the batch, without the machine lock: the thread that called port_parallel holds the lock and takes part. Jobs must touch
// only their own data, and may reach only the Windows functions that are safe on any thread (port_worker_import); any other stops
// the game with its name. In today's build, and with WORKERS=1, every job runs here, one after another, through hle_call_guest.
// WORKERS=<n> caps how many threads take part (otherwise: the performance cores, 4 in Low Power Mode or when the Mac runs hot).
// WORKERS=test compares translated maths from d3dx9_29 run in parallel with the same run one call at a time, then quits;
// WORKERS=guard has a job call Sleep the way translated code calls imports, which must stop the game.
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/sysctl.h>
#include <time.h>
#include "port.h"
int port_worker_cap(void);                     // main.m: threads to use now (Low Power Mode, heat)

__thread int port_worker;                      // this thread runs a job: imports are checked, and it never hands the machine over
static __thread int t_slot;                     // the slot this thread's batch borrowed (0 outside a batch, and in today's build)
int port_worker_slot(void) { return t_slot; }

// Windows functions a job may call: their shims keep no state, or take their own lock (the guest heap)
static const char *const ANY_THREAD[] = { "HeapAlloc", "HeapFree", "HeapReAlloc", "HeapSize", "GetProcessHeap", "GetLastError", "SetLastError",
    "QueryPerformanceCounter", "QueryPerformanceFrequency", "GetTickCount", "InterlockedIncrement", "InterlockedDecrement",
    "InterlockedExchange", "InterlockedCompareExchange", "InterlockedExchangeAdd", NULL };
void port_worker_import(const char *name) {
    for (int i = 0; ANY_THREAD[i]; i++) if (!strcmp(name, ANY_THREAD[i])) return;
    hle_fatal("a job on another core called %s, which is only safe on the game's own threads (port/workers.c)", name);
}

#ifdef RECOMP_THREADS
// What a batch borrows: a guest stack and a thread block (fs:), one set per thread that can take part at once
enum { SLOTS = 32, STACK = 1u << 20 };
static struct { uint32_t top, tib; atomic_int busy; } slot[SLOTS];
static int slots;
static void make_slots(int n) {                // on the thread that holds the machine: guest memory is handed out there
    for (; slots < n && slots < SLOTS; slots++) {
        uint32_t lo = hle_vm_reserve(0, STACK); uint32_t *t = hle_alloc(0x1000);
        if (!lo || !t) hle_fatal("no guest memory for a worker's stack");
        t[0] = 0xFFFFFFFFu, t[1] = lo + STACK, t[2] = lo, t[0x18 / 4] = hle_va(t);     // no exception frames, stack base and limit, self
        extern void port_thread_tib(uint32_t tib); port_thread_tib(hle_va(t));         // the game's thread-local variables
        slot[slots].top = lo + STACK - 64, slot[slots].tib = hle_va(t);
    }
}
#endif

typedef struct { void (*job)(void *, size_t); void *ctx; size_t n, piece; atomic_size_t next; atomic_int took; uint16_t fpu_cw; uint32_t mxcsr; } work_t;
static _Atomic size_t least_stack = SIZE_MAX;            // the smallest host stack a batch ran on
static void batch(void *w_, size_t b) {
    work_t *w = w_; (void)b;
#ifdef RECOMP_THREADS
    int s = 0;
    for (;; s = (s + 1) % slots) { int free_ = 0; if (atomic_compare_exchange_weak(&slot[s].busy, &free_, 1)) break; }
    // this thread may be in the middle of translated code (the caller of port_parallel is): keep its machine as it was
    char keep[offsetof(struct recomp_machine, r_stbuf)]; double st[8]; int64_t sti[8];
    if (!g_stp) g_stp = g_stbuf + X87_RING / 2, g_sti64p = g_sti64buf + X87_RING / 2;       // a thread new to translated code
    memcpy(keep, &g_machine, sizeof keep), memcpy(st, g_stp, sizeof st), memcpy(sti, g_sti64p, sizeof sti);
    g_esp = slot[s].top, g_fs_base = slot[s].tib, g_fpu_cw = w->fpu_cw, g_mxcsr = w->mxcsr;     // rounding as on the thread that asked
    int was_slot = t_slot; t_slot = s;
#endif
    int was = port_worker; port_worker = 1;
    size_t z = pthread_get_stacksize_np(pthread_self()), l = atomic_load(&least_stack);
    while (z < l && !atomic_compare_exchange_weak(&least_stack, &l, z)) {}
    for (size_t i, first = 1; (i = atomic_fetch_add(&w->next, w->piece)) < w->n; first = 0) {
        if (first) atomic_fetch_add(&w->took, 1);
        for (size_t k = i, e = i + w->piece < w->n ? i + w->piece : w->n; k < e; k++) w->job(w->ctx, k);
    }
    port_worker = was;
#ifdef RECOMP_THREADS
    double *stp = ((struct recomp_machine *)keep)->r_stp; int64_t *sti64p = ((struct recomp_machine *)keep)->r_sti64p;
    memcpy(&g_machine, keep, sizeof keep), memcpy(stp, st, sizeof st), memcpy(sti64p, sti, sizeof sti);
    t_slot = was_slot; atomic_store(&slot[s].busy, 0);
#endif
}

static int cap(void) {
    static int env = -1; if (env < 0) { const char *e = getenv("WORKERS"); env = e && *e >= '0' && *e <= '9' ? atoi(e) : 0; }
#ifdef RECOMP_THREADS
    return env ? env : port_worker_cap();
#else
    return 1;
#endif
}

// How many threads a batch of n jobs may use now (WORKERS, Low Power Mode, heat), with a slot made for each. A caller that gives
// each slot something of its own (a scratch pose) makes it for port_worker_slot_count() slots, then passes this number to
// port_parallel_on: the cap may rise in between, and a slot made after would have nothing
int port_worker_threads(size_t n) {
    int k = cap(); if ((size_t)k > n) k = (int)n;
    if (k > 32) k = 32;
    if (k < 1) k = 1;
#ifdef RECOMP_THREADS
    make_slots(k);
#endif
    return k;
}
int port_worker_slot_count(void) {             // the slots a batch may borrow
#ifdef RECOMP_THREADS
    return slots;
#else
    return 1;
#endif
}
void port_worker_slot_info(int s, uint32_t *stack_lo, uint32_t *stack_hi, uint32_t *tib) {     // its guest stack and thread block
#ifdef RECOMP_THREADS
    *stack_lo = slot[s].top + 64 - STACK, *stack_hi = slot[s].top + 64, *tib = slot[s].tib;
#else
    (void)s; *stack_lo = *stack_hi = *tib = 0;
#endif
}

static int last_took;                          // how many threads the last port_parallel used
void port_parallel(size_t n, void (*job)(void *ctx, size_t i), void *ctx) { port_parallel_on(n, port_worker_threads(n), job, ctx); }
void port_parallel_on(size_t n, int k, void (*job)(void *ctx, size_t i), void *ctx) {        // on at most k threads
    if (!n) return;
    if ((size_t)k > n) k = (int)n;
    if (k < 1) k = 1;
#ifdef RECOMP_THREADS
    if (k > slots) k = slots ? slots : 1;      // only slots made already (port_worker_threads)
#endif
    work_t w = { job, ctx, n, n / ((size_t)k * 8) ? n / ((size_t)k * 8) : 1, 0, 0, 0x027F, 0x1F80 };    // eight pieces a thread: a slow core takes fewer
#ifdef RECOMP_THREADS
    w.fpu_cw = g_fpu_cw, w.mxcsr = g_mxcsr;
    make_slots(k);
    if (k > 1) dispatch_apply_f((size_t)k, DISPATCH_APPLY_AUTO, &w, batch); else
#endif
    batch(&w, 0);
    last_took = atomic_load(&w.took);
}

// How much host stack job(ctx, i) needs: run it on a thread of our own with a painted stack, and see how far the paint is gone
typedef struct { void (*job)(void *, size_t); void *ctx; size_t i, used; } probe_t;
static void *probe(void *u) {
    probe_t *p = u; char *sp = __builtin_frame_address(0); const size_t span = 4u << 20;
    memset(sp - span, 0xA5, span - 4096);
    work_t w = { p->job, p->ctx, p->i + 1, 1, p->i, 0, 0x027F, 0x1F80 }; batch(&w, 0);
    char *q = sp - span; while (q < sp && *q == (char)0xA5) q++;
    p->used = (size_t)(sp - q); return NULL;
}
size_t port_stack_used(void (*job)(void *ctx, size_t i), void *ctx, size_t i) {      // 0 in today's build: there the thread would wait for the machine
#ifdef RECOMP_THREADS
    make_slots(1);
    probe_t p = { job, ctx, i, 0 }; pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20);
    if (pthread_create(&t, &a, probe, &p)) return 0;
    pthread_join(t, NULL); return p.used;
#else
    (void)job, (void)ctx, (void)i, (void)probe; return 0;
#endif
}

uint32_t port_worker_call(uint32_t va, int n, const uint32_t *args) {
#ifdef RECOMP_THREADS
    recomp_func_t f = recomp_lookup(va);
    if (!f) hle_fatal("a job called %08X, which is no translated function", va);
    uint32_t esp = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, RECOMP_RETADDR);
    f();
    g_esp = esp;                               // stdcall or cdecl alike
    return g_eax;
#else
    return hle_call_guest(va, n, args);
#endif
}

// ---- WORKERS=test: translated maths from d3dx9_29, in parallel against one call at a time, bit for bit
enum { CASES = 20000, ROUNDS = 20, IN = 128, OUT = 288 };     // per case: two matrices in; four matrices, a determinant, a quaternion, a vector out
static const char *const MATHS[] = { "D3DXMatrixMultiply", "D3DXMatrixInverse", "D3DXQuaternionSlerp", "D3DXMatrixRotationYawPitchRoll",
    "D3DXVec3Normalize", "D3DXMatrixAffineTransformation" };
enum { NMATHS = sizeof MATHS / sizeof *MATHS };
typedef struct { uint32_t va[NMATHS], in, out; } test_t;
static uint32_t f32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static void one(test_t *t, size_t c, uint32_t out) {
    uint32_t in = t->in + (uint32_t)c * IN, o = out + (uint32_t)c * OUT, a = in, b = in + 64;
    port_worker_call(t->va[0], 3, (uint32_t[]){ o, a, b });
    port_worker_call(t->va[1], 3, (uint32_t[]){ o + 64, o + 256, a });                           // and the determinant
    port_worker_call(t->va[2], 4, (uint32_t[]){ o + 260, a, b, MEM32(b + 60) });
    port_worker_call(t->va[3], 4, (uint32_t[]){ o + 128, MEM32(a), MEM32(a + 4), MEM32(b) });
    port_worker_call(t->va[4], 2, (uint32_t[]){ o + 276, a + 16 });
    port_worker_call(t->va[5], 5, (uint32_t[]){ o + 192, MEM32(a + 8), a + 16, a + 32, b + 16 });
}
static void test_job(void *t, size_t c) { one(t, c, ((test_t *)t)->out); }
static void nothing(void *u, size_t i) { (void)u, (void)i; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void guard_job(void *u, size_t i) {
    (void)u; if (i) return;
    PUSH32(g_esp, 1); PUSH32(g_esp, RECOMP_RETADDR); recomp_lookup_import(hle_resolve("Sleep"))();     // as RECOMP_ICALL does
}
void port_workers_test(void) {
    if (!strcmp(getenv("WORKERS"), "guard")) { port_parallel(64, guard_job, NULL); fprintf(stderr, "[port] workers guard: Sleep was let through\n"); exit(1); }
    test_t t; uint32_t ref = hle_va(hle_alloc(CASES * OUT));
    for (int m = 0; m < NMATHS; m++) if (!(t.va[m] = port_export(MATHS[m]))) hle_fatal("no %s", MATHS[m]);
    t.in = hle_va(hle_alloc(CASES * IN)), t.out = hle_va(hle_alloc(CASES * OUT));
    srand(4); for (uint32_t i = 0; i < CASES * IN / 4; i++) MEM32(t.in + 4 * i) = f32((float)(rand() % 20001 - 10000) / 997.0f);
    memset(hle_ptr(ref), 0xCD, CASES * OUT);              // what a function leaves alone (a matrix with no inverse) stays the same in both
    double t0 = now(); for (size_t c = 0; c < CASES; c++) one(&t, c, ref);                 // one at a time, on this thread
    double serial = now() - t0, best = 1e9; int bad = 0;
    for (int r = 0; r < ROUNDS; r++) {
        memset(hle_ptr(t.out), 0xCD, CASES * OUT);
        double t1 = now(); port_parallel(CASES, test_job, &t); double d = now() - t1; if (d < best) best = d;
        for (size_t c = 0; c < CASES; c++) bad += memcmp(hle_ptr(ref + c * OUT), hle_ptr(t.out + c * OUT), OUT) != 0;
    }
    int took = last_took; size_t stack = port_stack_used(test_job, &t, 7);
    double t2 = now(); for (int r = 0; r < 1000; r++) port_parallel(1750, nothing, NULL); double empty = (now() - t2) / 1000;
    fprintf(stderr, "[port] workers test: %d cases x %d functions, %d rounds on %d threads (%d took part): %d differ | one at a time %.1f ms, in parallel %.1f ms\n"
        "[port] workers test: a case needs %zu KB of host stack, the smallest a batch ran on is %zu KB; 1750 empty jobs take %.1f us\n",
        CASES, NMATHS, ROUNDS, cap(), took, bad, serial * 1e3, best * 1e3, stack >> 10, (size_t)atomic_load(&least_stack) >> 10, empty * 1e6);
    exit(bad ? 1 : 0);
}
