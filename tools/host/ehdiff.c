// Native half of the exception differential test. Each case runs in a fork of the booted game, so all start equal.
#include <sys/wait.h>
#include <unistd.h>
extern const struct { uint32_t f, va; recomp_func_t fn; } ehdiff_table[]; extern const uint32_t ehdiff_sites[][2];
static const struct { uint32_t f; int lo, hi; uint32_t ty; int resumes; } CASES[] = {
#include "ehdiff_cases.inc"
};
enum { SEEDS = 48, SCR = 0x0e000000, AUX = 0x0e020000, MAXSTUB = 1500 };
uint32_t g_site; static uint32_t eh_base, eh_seed, icall_va; static int eh_objs, eh_c, eh_k, eh_injected; static uint64_t eh_hash;
typedef struct { uint32_t c, seed, event, injected, calls, eax, ebx, esi, edi, ebp, esp, fs0; uint64_t hash; uint8_t mem[0x10000]; uint8_t stk[64]; } res_t;
static uint32_t mix(uint32_t a, uint32_t b) { uint64_t x = ((uint64_t)a << 32 | b) + 0x9E3779B97F4A7C15ull; x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull; x = (x ^ x >> 27) * 0x94D049BB133111EBull; return (uint32_t)(x ^ x >> 31); }
/* Aligned, so no access straddles the top of the window. The seed picks the mix: half, most or few pointers. */
static int eh_odd;   /* EHODD=1: small numbers of any value, 1 to 3 included, so flag tests on low bits go both ways */
static uint32_t val(uint32_t a, uint32_t b) { uint32_t x = mix(a, b), m = x % 20, y = x / 20, P[3] = { 10, 18, 5 }; return m < P[a % 3] ? SCR + 64 + 16 * (y % 2048) : eh_odd ? y % 8 : y % 3 == 0 ? 4 : y % 3 == 1 ? 0 : y / 3 % 64 * 4; }
void stub(uint32_t va, uint32_t pops) {
    uint32_t rec = MEM32(g_fs_base); int st = (int)MEM32(rec + 8);
    if (++eh_k > MAXSTUB) longjmp(eh_out, 3);
    if (getenv("EHCALLS")) fprintf(stderr, "N %d %X site %X a %X c %X d %X b %X s %X di %X sp %X\n", eh_k, va, g_cur_func, g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp);
    if (getenv("EHCALLS")) { fprintf(stderr, "F"); for (uint32_t q = g_esp; q < 0x7EFFFF40u && q >= 0x7EFF0000u; q += 4) fprintf(stderr, " %X", MEM32(q)); fprintf(stderr, "\n"); }
    eh_hash = (eh_hash ^ va ^ (uint64_t)g_ebp << 32) * 0x100000001B3ull;
    if (pops == 0x10000 || (!eh_injected && rec != eh_base && st >= CASES[eh_c].lo && st <= CASES[eh_c].hi)) {
        eh_injected = 1; uint32_t td = CASES[eh_c].ty ? CASES[eh_c].ty : AUX + 0x200;
        MEM32(AUX + 12) = AUX + 0x40; MEM32(AUX + 0x40) = 1; MEM32(AUX + 0x44) = AUX + 0x60; MEM32(AUX + 0x60) = 1; MEM32(AUX + 0x64) = td; MEM32(AUX + 0x6c) = 0xffffffff; MEM32(AUX + 0x74) = 4;
        MEM32(AUX + 0x100) = 0xABCD1234; strcpy((char *)ADDR(AUX + 0x208), ".H");
        PUSH32(g_esp, AUX); PUSH32(g_esp, AUX + 0x100); PUSH32(g_esp, 0xDEAD0000); recomp_lookup(0x6ACC7F)();
    }
    g_esp += 4 + pops; g_eax = val(eh_seed, eh_k); g_ecx = 0xC1C1C1C1; g_edx = 0xD2D2D2D2;
}
static const uint32_t OBJS[][2] = {
#include "ehdiff_objs.inc"
};
static void stub_object(void) { for (int i = 0; i < (int)(sizeof OBJS / 8); i++) if (OBJS[i][0] == icall_va) { eh_objs++; eh_hash = (eh_hash ^ icall_va ^ (uint64_t)g_ecx << 32) * 0x100000001B3ull; g_esp += 4 + OBJS[i][1]; g_eax = 0; g_ecx = 0xC1C1C1C1; g_edx = 0xD2D2D2D2; return; } }
static void stub_indirect(void) { for (int i = 0; ehdiff_sites[i][0]; i++) if (ehdiff_sites[i][0] == g_site) { stub(icall_va, ehdiff_sites[i][1]); return; } fprintf(stderr, "no site %X\n", g_site); _exit(9); }
static recomp_func_t eh_lookup(uint32_t va) { for (int i = 0; ehdiff_table[i].f; i++) if (ehdiff_table[i].f == ehF && ehdiff_table[i].va == va) return ehdiff_table[i].fn;
    for (int i = 0; i < (int)(sizeof OBJS / 8); i++) if (OBJS[i][0] == va) { icall_va = va; return stub_object; }
    return 0; }
static recomp_func_t eh_manual(uint32_t va) { if (!ehF || g_cur_func == 0x6ACC7F) return 0; for (int i = 0; ehdiff_table[i].f; i++) if (ehdiff_table[i].f == ehF && ehdiff_table[i].va == va) return ehdiff_table[i].fn; if (va == 0xDEAD0000) return 0; icall_va = va; return stub_indirect; }
static void snapshot(const char *path) {
    uint32_t R[][2] = { { 0x400000, 0xdcd000 - 0x400000 }, { 0xf3c000, 0x1000 }, { 0x10000000, (heap - 0x10000000 + 0xfff) & ~0xfffu }, { 0x7ef00000, 0x110000 }, { 0x7efdd000, 0x1000 } };
    FILE *f = fopen(path, "wb"); uint32_t h[4] = { g_esp, g_fs_base, MEM32(g_fs_base), heap }; fwrite(h, 4, 4, f); fwrite(tls, 4, 64, f);
    for (int i = 0; i < 5; i++) { fwrite(R[i], 4, 2, f); fwrite((void *)ADDR(R[i][0]), 1, R[i][1], f); } fclose(f);
}
#include <execinfo.h>
static void eh_crash(int sig, siginfo_t *si, void *uc) { void *b[16]; int n = backtrace(b, 16); fprintf(stderr, "signal %d at guest %llX eax %X ecx %X edx %X esi %X cur %X esp %X ebp %X calls %d\n", sig, (unsigned long long)si->si_addr - RECOMP_MEM_BASE, g_eax, g_ecx, g_edx, g_esi, g_cur_func, g_esp, g_ebp, eh_k); backtrace_symbols_fd(b, n, 2); _exit(7); }
/* Random pointers can sit at the very top of the 4 GB window, where x86 wraps round to address 0. Map one page at
 * both ends, fresh in every run, as the reference has it. The game itself never does this. */
static void wrap_page(void) {
    FILE *f = tmpfile(); ftruncate(fileno(f), 0x10000);
    for (uint64_t at = 0; at <= 1ull << 32; at += 1ull << 32) if (mmap((void *)(uintptr_t)(RECOMP_MEM_BASE + at), 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fileno(f), 0) == MAP_FAILED) _exit(8);
    fclose(f);
}
static int ehdiff(void) {
    eh_odd = getenv("EHODD") != 0;
    snapshot("work/host/snapshot.bin"); FILE *o = fopen("work/host/native.bin", "wb"); fflush(0); int n = 0, tally[8] = { 0 };
    int oc = getenv("EHONE") ? atoi(getenv("EHONE")) : -1, os = oc >= 0 ? atoi(strchr(getenv("EHONE"), ',') + 1) : 0;
    for (int c = 0; c < (int)(sizeof CASES / sizeof *CASES); c++) for (uint32_t s = 0; s < SEEDS; s++) {
        if (oc >= 0 && (c != oc || s != os)) continue;
        int p[2]; pipe(p);
        if (!fork()) {
            static res_t r; alarm(5); wrap_page(); close(p[0]); if (getenv("EHTRAP") && c == atoi(getenv("EHTRAP"))) { struct sigaction sa = { .sa_sigaction = eh_crash, .sa_flags = SA_SIGINFO }; int L[] = { SIGSEGV, SIGBUS, SIGILL, SIGTRAP }; for (int i = 0; i < 4; i++) sigaction(L[i], &sa, 0); } eh_c = c; eh_seed = s + 1000 * c + 1 + (getenv("EHSEED") ? atoi(getenv("EHSEED")) : 0); ehF = CASES[c].f; eh_base = MEM32(g_fs_base); uint32_t esp0 = g_esp;
            for (int i = 0; i < 0x4000; i++) MEM32(SCR + 4 * i) = val(eh_seed ^ 0x5a5a0000, i);
            for (int i = 0; i < 0x800; i++) MEM32(esp0 - 0x2000 + 4 * i) = val(eh_seed ^ 0x3c3c0000, i);
            for (int i = 0; i < 16; i++) PUSH32(g_esp, val(eh_seed ^ 0xa5a50000, i));
            uint32_t args = g_esp; PUSH32(g_esp, 0xDEAD0000); g_ecx = SCR + 0x100; g_edx = 0; g_eax = 0; g_ebx = 0x11111111; g_esi = 0x22222222; g_edi = 0x33333333; g_ebp = 0x44444444; g_fp_top = 0;
            int e = setjmp(eh_out); if (!e) { eh_lookup(ehF)(); e = 1; } else if (e == 2) g_eax = g_ebx = g_esi = g_edi = g_ebp = g_esp = 0;
            r = (res_t){ c, s, e, eh_injected, eh_k, g_eax, g_ebx, g_esi, g_edi, g_ebp, g_esp, e != 2 ? MEM32(g_fs_base) : 0, eh_hash };
            memcpy(r.mem, (void *)ADDR(SCR), sizeof r.mem); if (e == 1) memcpy(r.stk, (void *)ADDR(args), 64);
            for (size_t k = 0; k < sizeof r;) k += write(p[1], (char *)&r + k, sizeof r - k); _exit(0);
        }
        close(p[1]); static res_t r; memset(&r, 0, sizeof r); size_t k = 0; ssize_t g; while (k < sizeof r && (g = read(p[0], (char *)&r + k, sizeof r - k)) > 0) k += g; close(p[0]); int st; wait(&st);
        if (k < sizeof r) { memset(&r, 0, sizeof r); r.c = c; r.seed = s; if (getenv("EHV")) printf("case %d F %X seed %u: %s %d\n", c, CASES[c].f, s, WIFSIGNALED(st) ? "signal" : "exit", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st)); r.event = WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM ? 4 : 5; }
        fwrite(&r, sizeof r, 1, o); n++; tally[r.event]++;
    }
    fclose(o); printf("native: %d runs; returned %d, left uncaught %d, call limit %d, timeout %d, crashed %d\n", n, tally[1], tally[2], tally[3], tally[4], tally[5]); return 0;
}
