// HEAPCHECK=1: finds memory the game (or a shim of ours) uses after freeing it, or frees twice. Freed blocks are filled with DD and kept out of use
// for a while; who freed them is remembered, and printed on a double free, on a write into a freed block, and when a crash has one in a register.
#include "port.h"
#include <execinfo.h>
#include <pthread.h>
#define KEPT 32768u                              // blocks kept, and at most this many bytes of them
#define KEPT_BYTES (192u << 20)
#define FREED 0x44454552u
typedef struct { uint32_t va, size, tid; int depth; void *frame[14]; } freed_t;
static freed_t ring[KEPT]; static uint32_t head, tail, bytes; static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
void port_heap_really_free(void *u);             // guest_mem.c's own hle_heap_free (port/patch_runtime.py)
int port_heapcheck(void) { static int on = -1; if (on < 0) on = getenv("HEAPCHECK") && atoi(getenv("HEAPCHECK")); return on; }
static void show(const char *what, const freed_t *f) {
    fprintf(stderr, "[heap] %s %08X, %u bytes, freed by thread %X:\n", what, f->va, f->size, f->tid); char **s = backtrace_symbols(f->frame, f->depth);
    for (int i = 2; i < f->depth; i++) { char *p = strstr(s[i], "0x"); p = p ? strchr(p, ' ') : s[i]; fprintf(stderr, "    %s\n", p ? p : s[i]); } free(s);
}
void port_heap_who_freed(uint32_t va) {          // for the crash handler; takes no lock
    if (va < 0x10000000) return; for (uint32_t i = tail; i != head; i++) { freed_t *f = &ring[i % KEPT]; if (va >= f->va - 16 && va < f->va + f->size) { show("points into", f); return; } }
}
void port_heap_freed(void *u) {
    uint32_t *h = (uint32_t *)u - 4, va = hle_va(u); extern void port_backtrace(void);
    pthread_mutex_lock(&mx);
    if (h[1] == FREED) { fprintf(stderr, "[heap] freed twice; now by thread %X:\n", hle_thread_id()); port_backtrace(); port_heap_who_freed(va); pthread_mutex_unlock(&mx); return; }
    if (!hle_heap_ok(u) || h[0] > 1u << 20) { pthread_mutex_unlock(&mx); port_heap_really_free(u); return; }
    while (head - tail >= KEPT || bytes > KEPT_BYTES) {
        freed_t *o = &ring[tail++ % KEPT]; uint8_t *p = hle_ptr(o->va); bytes -= o->size;
        for (uint32_t i = 0; i < o->size; i++) if (p[i] != 0xDD) { fprintf(stderr, "[heap] written at +%u (%02X %02X %02X %02X) after the free: ", i, p[i], p[i + 1], p[i + 2], p[i + 3]); show("block", o); break; }
        ((uint32_t *)p)[-3] = 0x48454150u; port_heap_really_free(p);
    }
    freed_t *f = &ring[head % KEPT]; f->va = va; f->size = h[0]; f->tid = hle_thread_id(); f->depth = backtrace(f->frame, 14); bytes += h[0];
    memset(u, 0xDD, h[0]); h[1] = FREED; head++; pthread_mutex_unlock(&mx);
}
