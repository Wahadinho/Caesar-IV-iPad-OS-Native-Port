// The game's own std::string growth (0x401CE0) with a heap that fails on demand:
// guest operator new -> guest bad_alloc throw -> guest catch(...) -> resume, all lifted code.
#include "guest.h"
int guest_map(const char *);
enum { HEAPALLOC = 0xF0000010, HEAPFREE = 0xF0000020, RAISE = 0xF0000030, OTHER = 0xF0000040 };
static int allocs, fail_mask, frees, raises; static uint32_t brk_ = 0x10000000; static jmp_buf uncaught;
static void im_alloc(void) { uint32_t n = ARG(2); int k = allocs++; uint32_t p = 0; if (!(fail_mask >> k & 1)) { p = brk_; brk_ += (n + 15) & ~15u; } printf("    HeapAlloc(%u) -> %s\n", n, p ? "ok" : "FAILS"); RETSTD(3, p); }
static void im_free(void) { frees++; RETSTD(3, 1); }
static void im_raise(void) {
    raises++; printf("    RaiseException(%08X) from lifted throw\n", ARG(0));
    if (ARG(0) == 0xE06D7363u) native32_cxx_raise(ARG(2), ARG(3));
    longjmp(uncaught, 1);
}
static void im_other(void) { fprintf(stderr, "unexpected import called from sub_%08X\n", g_cur_func); exit(4); }
recomp_func_t recomp_lookup(uint32_t va) { uint32_t lo = 0, hi = recomp_dispatch_count; while (lo < hi) { uint32_t m = (lo + hi) / 2; if (recomp_dispatch_table[m].address == va) return recomp_dispatch_table[m].func; if (recomp_dispatch_table[m].address < va) lo = m + 1; else hi = m; } return 0; }
recomp_func_t recomp_lookup_manual(uint32_t va) { return 0; }
recomp_func_t recomp_lookup_import(uint32_t va) { return va == HEAPALLOC ? im_alloc : va == HEAPFREE ? im_free : va == RAISE ? im_raise : im_other; }
static int failed;
static void check(const char *what, int ok) { printf("    %s %s\n", ok ? "pass" : "FAIL", what); failed += !ok; }
static void run(const char *name, int mask, uint32_t want_res, int want_throws, int want_uncaught) {
    printf("%s\n", name); allocs = frees = raises = 0; fail_mask = mask;
    uint32_t s = 0x0f000000, esp = g_esp; memset((void *)ADDR(s), 0, 64); strcpy((char *)ADDR(s + 4), "HELLO"); MEM32(s + 0x14) = 5; MEM32(s + 0x18) = 15;
    g_ebx = 0x11111111; g_esi = 0x22222222; g_edi = 0x33333333; g_ebp = 0x44444444; MEM32(g_fs_base) = 0xffffffff;
    int thrown = setjmp(uncaught);
    if (!thrown) { g_ecx = s; PUSH32(g_esp, 5); PUSH32(g_esp, 100); PUSH32(g_esp, 0xDEAD0000); recomp_lookup(0x401CE0)(); }
    check(want_uncaught ? "exception leaves the function" : "function returns", thrown == want_uncaught);
    check("number of throws", raises == want_throws);
    uint32_t res = MEM32(s + 0x18); const char *t = (const char *)ADDR(res < 16 ? s + 4 : MEM32(s + 4));
    printf("    string: \"%s\" size %u capacity %u\n", t, MEM32(s + 0x14), res);
    check("capacity", res == want_res); check("text", !strcmp(t, want_uncaught ? "" : "HELLO"));
    if (!thrown) { check("stack balanced", g_esp == esp); check("saved registers restored", g_ebx == 0x11111111 && g_esi == 0x22222222 && g_edi == 0x33333333 && g_ebp == 0x44444444); check("handler chain restored", MEM32(g_fs_base) == 0xffffffff); }
    g_esp = esp;
}
int main(int c, char **v) {
    if (!guest_map(v[1])) return 2;
    for (uint32_t a = 0xf3c000; a < 0xf3d000; a += 4) MEM32(a) = OTHER;
    MEM32(0xf3c4e8) = HEAPALLOC; MEM32(0xf3c580) = RAISE; MEM32(0xd1ab10) = 0x1000; MEM32(0xd29770) = 1;
    run("1. memory available", 0, 111, 0, 0);
    run("2. first allocation fails: throw, catch, retry smaller", 1, 100, 1, 0);
    run("3. both fail: throw, catch, throw again, clean up, rethrow to caller", 3, 15, 3, 1);
    printf("%d checks failed\n", failed); return failed != 0;
}
