// Boot the lifted game from its real entry point: CRT startup and every C++ global constructor, up to WinMain.
// Then run the exception tests inside the live process. Imports are served by name; anything unknown stops the run.
#include "guest.h"
#ifdef EHDIFF
static uint32_t ehF; static jmp_buf eh_out;
#endif
#include <time.h>
#include <signal.h>
int guest_map(const char *);
static const struct { uint32_t slot; const char *name; } IMP[] = {
#include "hooks.inc"
#include "imports.inc"
};
enum { NIMP = sizeof IMP / sizeof *IMP, IB = 0xF0000000 };
static int cur, calls[NIMP + 64], verbose; static uint32_t heap = 0x10000000, tls[64], ntls, lasterr, freel[32];
static int hooked, allocs, fail_mask, armed, raises; static jmp_buf out; static const char *gamedir = "original/game"; static FILE *files[64];
static uint32_t halloc(uint32_t n, int zero) { int c = 4; while ((1u << c) < n + 16) c++; uint32_t p = freel[c]; if (p) freel[c] = MEM32(p); else { p = heap + 16; heap += 1u << c; if (heap > 0x60000000) return 0; } MEM32(p - 8) = n; MEM32(p - 4) = c; if (zero) memset((void *)ADDR(p), 0, n); return p; }
static uint32_t gstr(const char *s) { uint32_t p = halloc(strlen(s) + 1, 0); strcpy((char *)ADDR(p), s); return p; }
static uint32_t wstr(const char *s) { int n = strlen(s); uint32_t p = halloc(2 * n + 4, 1); for (int i = 0; i <= n; i++) MEM16(p + 2 * i) = s[i]; return p; }
#define S(p) ((char *)ADDR(p))
#define IS(x) !strcmp(n, x)
#define R(k, v) { uint32_t _v = (v); RETSTD(k, _v); return; }
static void im(void) {
    int k = cur; const char *n = strchr(IMP[k].name, '!') + 1; calls[k]++;
    if (verbose) printf("  [%s] from sub_%08X\n", IMP[k].name, g_cur_func);
    if (IS("HeapAlloc")) { uint32_t f = ARG(1), z = ARG(2), p = 0; int bad = armed && (fail_mask >> allocs++ & 1); if (!bad) p = halloc(z, f & 8); if (armed) printf("    HeapAlloc(%u) -> %s\n", z, p ? "ok" : "FAILS"); if (!p) lasterr = 8; R(3, p) }
    if (IS("HeapFree")) { uint32_t p = ARG(2); if (p) { int c = MEM32(p - 4); MEM32(p) = freel[c]; freel[c] = p; } R(3, 1) }
    if (IS("HeapReAlloc")) { uint32_t o = ARG(2), z = ARG(3), p = halloc(z, ARG(1) & 8), s = MEM32(o - 8); memcpy(S(p), S(o), s < z ? s : z); R(4, p) }
    if (IS("HeapSize")) R(3, MEM32(ARG(2) - 8))
    if (IS("RaiseException")) { raises++; uint32_t c = ARG(0); if (c == 0xE06D7363u) native32_cxx_raise(ARG(2), ARG(3));
#ifdef EHDIFF
        if (ehF) longjmp(eh_out, 2);
#endif
        if (armed) longjmp(out, 2); printf("RaiseException %08X from sub_%08X: nothing caught it\n", c, g_cur_func); exit(5); }
    if (IS("GetProcessHeap") || IS("HeapCreate")) R(IS("HeapCreate") ? 3 : 0, 0x1000)
    if (IS("GetLastError")) R(0, lasterr) if (IS("SetLastError")) { lasterr = ARG(0); R(1, 0) }
    if (IS("TlsAlloc")) R(0, ++ntls) if (IS("TlsGetValue")) R(1, tls[ARG(0) & 63]) if (IS("TlsSetValue")) { tls[ARG(0) & 63] = ARG(1); R(2, 1) } if (IS("TlsFree")) R(1, 1)
    if (IS("GetVersionExA") || IS("GetVersionExW")) { uint32_t p = ARG(0); MEM32(p + 4) = 5; MEM32(p + 8) = 1; MEM32(p + 12) = 2600; MEM32(p + 16) = 2; R(1, 1) } if (IS("GetVersion")) R(0, 0x0A280105)
    if (IS("GetStartupInfoA") || IS("GetStartupInfoW")) { memset(S(ARG(0)), 0, 68); MEM32(ARG(0)) = 68; R(1, 0) }
    if (IS("GetModuleHandleA") || IS("GetModuleHandleW")) R(1, ARG(0) ? 0x77000000 : 0x400000)
    if (IS("LoadLibraryA") || IS("LoadLibraryW")) R(1, 0x77000000)
    if (IS("GetProcAddress")) { const char *w = ARG(1) >> 16 ? S(ARG(1)) : "#"; uint32_t r = 0; for (int i = 0; i < NIMP; i++) if (!strcmp(strchr(IMP[i].name, '!') + 1, w)) r = IB + 16 * i; if (verbose) printf("    GetProcAddress(%s) -> %X\n", w, r); R(2, r) }
    if (IS("InitializeCriticalSection") || IS("EnterCriticalSection") || IS("LeaveCriticalSection") || IS("DeleteCriticalSection")) R(1, 0)
    if (IS("InitializeCriticalSectionAndSpinCount")) R(2, 1) if (IS("TryEnterCriticalSection")) R(1, 1)
    if (IS("InterlockedIncrement")) R(1, ++MEM32(ARG(0))) if (IS("InterlockedDecrement")) R(1, --MEM32(ARG(0)))
    if (IS("InterlockedExchange")) { uint32_t o = MEM32(ARG(0)); MEM32(ARG(0)) = ARG(1); R(2, o) } if (IS("InterlockedExchangeAdd")) { uint32_t o = MEM32(ARG(0)); MEM32(ARG(0)) = o + ARG(1); R(2, o) }
    if (IS("InterlockedCompareExchange")) { uint32_t o = MEM32(ARG(0)); if (o == ARG(2)) MEM32(ARG(0)) = ARG(1); R(3, o) }
    if (IS("GetCurrentThreadId") || IS("GetCurrentProcessId")) R(0, 0x1234) if (IS("GetCurrentProcess") || IS("GetCurrentThread")) R(0, 0xFFFFFFFF)
    if (IS("GetTickCount") || IS("timeGetTime")) R(0, (uint32_t)(clock() / 1000)) if (IS("QueryPerformanceCounter")) { MEM32(ARG(0)) = (uint32_t)clock(); MEM32(ARG(0) + 4) = 0; R(1, 1) } if (IS("QueryPerformanceFrequency")) { MEM32(ARG(0)) = 1000000; MEM32(ARG(0) + 4) = 0; R(1, 1) }
    if (IS("GetSystemTimeAsFileTime")) { MEM32(ARG(0)) = 0x12345678; MEM32(ARG(0) + 4) = 0x01C70000; R(1, 0) }
    if (IS("GetStdHandle")) R(1, 0x100 + (ARG(0) & 15)) if (IS("GetFileType")) R(1, 2) if (IS("SetHandleCount")) R(1, ARG(0))
    if (IS("GetCommandLineA")) { static uint32_t c; if (!c) c = gstr("CaesarIV.exe"); R(0, c) } if (IS("GetCommandLineW")) { static uint32_t c; if (!c) c = wstr("CaesarIV.exe"); R(0, c) }
    if (IS("GetEnvironmentStringsW") || IS("GetEnvironmentStrings") || IS("GetEnvironmentStringsA")) { static uint32_t c; if (!c) c = halloc(16, 1); R(0, c) } if (IS("FreeEnvironmentStringsW") || IS("FreeEnvironmentStringsA")) R(1, 1)
    if (IS("GetModuleFileNameA")) { strcpy(S(ARG(1)), "C:\\CaesarIV\\CaesarIV.exe"); R(3, 24) } if (IS("GetModuleFileNameW")) { const char *s = "C:\\CaesarIV\\CaesarIV.exe"; for (int i = 0; i < 25; i++) MEM16(ARG(1) + 2 * i) = s[i]; R(3, 24) }
    if (IS("GetACP") || IS("GetOEMCP")) R(0, 1252) if (IS("IsValidCodePage")) R(1, 1) if (IS("GetCPInfo")) { uint32_t p = ARG(1); memset(S(p), 0, 20); MEM32(p) = 1; MEM8(p + 4) = '?'; R(2, 1) }
    if (IS("MultiByteToWideChar")) { uint32_t s = ARG(2), d = ARG(4), m = ARG(5); int z = ARG(3); if (z < 0) z = strlen(S(s)) + 1; if (m) for (int i = 0; i < z; i++) MEM16(d + 2 * i) = MEM8(s + i); R(6, z) }
    if (IS("WideCharToMultiByte")) { uint32_t s = ARG(2), d = ARG(4), m = ARG(5); int z = ARG(3); if (z < 0) { z = 0; while (MEM16(s + 2 * z++)); } if (m) for (int i = 0; i < z; i++) MEM8(d + i) = MEM16(s + 2 * i); R(8, z) }
    if (IS("GetStringTypeW") || IS("GetStringTypeExW")) { int o = IS("GetStringTypeExW"); uint32_t s = ARG(1 + o), d = ARG(3 + o); for (int i = 0; i < (int)ARG(2 + o); i++) { int c = MEM16(s + 2 * i); MEM16(d + 2 * i) = (c >= 'A' && c <= 'Z' ? 0x101 : c >= 'a' && c <= 'z' ? 0x102 : c >= '0' && c <= '9' ? 0x84 : c == ' ' ? 0x48 : c < 32 ? 0x20 : 0x10); } R(4 + o, 1) }
    if (IS("LCMapStringW") || IS("LCMapStringA")) { int w = IS("LCMapStringW") ? 2 : 1; uint32_t f = ARG(1), s = ARG(2), d = ARG(4), m = ARG(5); int z = ARG(3); if (m) for (int i = 0; i < z; i++) { int c = w == 2 ? MEM16(s + 2 * i) : MEM8(s + i); if (f & 0x100 && c >= 'A' && c <= 'Z') c += 32; if (f & 0x200 && c >= 'a' && c <= 'z') c -= 32; if (w == 2) MEM16(d + 2 * i) = c; else MEM8(d + i) = c; } R(6, z) }
    if (IS("SetUnhandledExceptionFilter")) R(1, 0) if (IS("IsProcessorFeaturePresent")) R(1, 1) if (IS("IsDebuggerPresent")) R(0, 0) if (IS("Sleep")) R(1, 0)
    if (IS("VirtualAlloc")) { uint32_t z = ARG(1), p = ARG(0); if (!p) { heap = (heap + 0xffff) & ~0xffffu; p = heap; heap += z; } R(4, p) } if (IS("VirtualFree")) R(3, 1)
    if (IS("GetSystemInfo")) { memset(S(ARG(0)), 0, 36); MEM32(ARG(0) + 4) = 4096; MEM32(ARG(0) + 20) = 1; R(1, 0) }
    if (IS("lstrlenA")) R(1, strlen(S(ARG(0)))) if (IS("CreateEventA") || IS("CreateEventW") || IS("CreateSemaphoreA")) R(4, 0x200) if (IS("CreateMutexA") || IS("CreateMutexW")) R(3, 0x204) if (IS("SetEvent") || IS("ResetEvent") || IS("CloseHandle") && ARG(0) < 0x300) R(1, 1)
    if (IS("RegisterWindowMessageA") || IS("RegisterWindowMessageW") || IS("RegisterClipboardFormatA") || IS("RegisterClipboardFormatW")) { static uint32_t m = 0xC000; R(1, m++) }
    if (IS("GetSystemMetrics")) R(1, 0) if (IS("GetLocalTime") || IS("GetSystemTime")) { memset(S(ARG(0)), 0, 16); MEM16(ARG(0)) = 2006; MEM16(ARG(0) + 2) = 12; MEM16(ARG(0) + 6) = 7; R(1, 0) }
    /* BSTR: length-prefixed wide strings; the prefix is at p - 4, so they live 16 bytes into a block */
    if (IS("SysAllocString") || IS("#2")) { uint32_t a = ARG(0), z = 0; if (!a) R(1, 0) while (MEM16(a + 2 * z)) z++; uint32_t p = halloc(2 * z + 24, 1) + 16; MEM32(p - 4) = 2 * z; memcpy(S(p), S(a), 2 * z); R(1, p) }
    if (IS("SysAllocStringLen") || IS("#4")) { uint32_t a = ARG(0), z = ARG(1), p = halloc(2 * z + 24, 1) + 16; MEM32(p - 4) = 2 * z; if (a) memcpy(S(p), S(a), 2 * z); R(2, p) }
    if (IS("SysAllocStringByteLen") || IS("#150")) { uint32_t a = ARG(0), z = ARG(1), p = halloc(z + 24, 1) + 16; MEM32(p - 4) = z; if (a) memcpy(S(p), S(a), z); R(2, p) }
    if (IS("SysFreeString") || IS("#6")) R(1, 0) if (IS("SysStringLen") || IS("#7")) R(1, ARG(0) ? MEM32(ARG(0) - 4) / 2 : 0) if (IS("SysStringByteLen") || IS("#149")) R(1, ARG(0) ? MEM32(ARG(0) - 4) : 0)
    if (IS("VariantInit") || IS("#8")) { memset(S(ARG(0)), 0, 16); R(1, 0) } if (IS("VariantClear") || IS("#9")) { memset(S(ARG(0)), 0, 16); R(1, 0) }
    if (IS("lstrlenW")) { uint32_t z = 0; while (MEM16(ARG(0) + 2 * z)) z++; R(1, z) }
    if (IS("CreateFileW") || IS("CreateFileA")) {   /* read-only, from the staged game folder */
        char path[1024]; int z = 0; uint32_t a = ARG(0); if (IS("CreateFileW")) { while ((path[z] = MEM16(a + 2 * z))) z++; } else strcpy(path, S(a));
        char host[1400]; snprintf(host, sizeof host, "%s/%s", gamedir, path); for (char *q = host; *q; q++) if (*q == '\\') *q = '/';
        int w = ARG(1) & 0x50000000; FILE *f = w ? 0 : fopen(host, "rb"); int h = 0; if (f) for (h = 1; h < 64 && files[h]; h++); if (f) files[h] = f;
        printf("  open \"%s\"%s\n", path, f ? "" : w ? " for writing: refused" : ": not found"); lasterr = 2; R(7, f ? 0x300 + h : 0xFFFFFFFF) }
    { uint32_t h = ARG(0); FILE *f = h >= 0x300 && h < 0x340 ? files[h - 0x300] : 0;
      if (f && IS("ReadFile")) { uint32_t got = fread(S(ARG(1)), 1, ARG(2), f), o = ARG(3); if (o) MEM32(o) = got; R(5, 1) }
      if (f && IS("SetFilePointer")) { fseek(f, (int)ARG(1), ARG(3)); R(4, ftell(f)) }
      if (f && IS("GetFileSize")) { long at = ftell(f); fseek(f, 0, 2); long z = ftell(f); fseek(f, at, 0); if (ARG(1)) MEM32(ARG(1)) = 0; R(2, z) }
      if (f && IS("GetFileTime")) { for (int i = 1; i < 4; i++) if (ARG(i)) MEM32(ARG(i)) = 0x10000000, MEM32(ARG(i) + 4) = 0x01D1B000; R(4, 1) }
      if (f && IS("GetFileInformationByHandle")) { uint32_t p = ARG(1); memset(S(p), 0, 52); long at = ftell(f); fseek(f, 0, 2); MEM32(p + 36) = ftell(f); fseek(f, at, 0); R(2, 1) }
      if (f && IS("CloseHandle")) { fclose(f); files[h - 0x300] = 0; R(1, 1) } }
    if (IS("GetFileAttributesA") || IS("GetFileAttributesW") || IS("GetFileAttributesExW")) { lasterr = 2; R(IS("GetFileAttributesExW") ? 3 : 1, 0xFFFFFFFF) }
    if (IS("FileTimeToLocalFileTime")) { MEM32(ARG(1)) = MEM32(ARG(0)); MEM32(ARG(1) + 4) = MEM32(ARG(0) + 4); R(2, 1) }
    if (IS("FileTimeToSystemTime")) { uint32_t p = ARG(1); memset(S(p), 0, 16); MEM16(p) = 2016; MEM16(p + 2) = 5; MEM16(p + 6) = 19; R(2, 1) }
    if (IS("DisableThreadLibraryCalls")) R(1, 1)
    printf("STOP: import %s not served yet (from sub_%08X; args %X %X %X)\n", IMP[k].name, g_cur_func, ARG(0), ARG(1), ARG(2)); exit(4);
}
#ifdef EHDIFF
recomp_func_t recomp_lookup(uint32_t va);
#include "ehdiff.c"
#endif
recomp_func_t recomp_lookup(uint32_t va) {
#ifdef EHDIFF
    if (ehF && va != 0x6ACC7F) return eh_lookup(va);
#endif
    uint32_t lo = 0, hi = recomp_dispatch_count; while (lo < hi) { uint32_t m = (lo + hi) / 2; if (recomp_dispatch_table[m].address == va) return recomp_dispatch_table[m].func; if (recomp_dispatch_table[m].address < va) lo = m + 1; else hi = m; } return 0; }
#ifdef EHDIFF
recomp_func_t recomp_lookup_manual(uint32_t va) { return eh_manual(va); }
#else
recomp_func_t recomp_lookup_manual(uint32_t va) { return 0; }
#endif
static int all_imports(uint32_t va) { (void)va; return 1; }      /* keeps every target out of the fast build's caches: the tests swap functions */
recomp_func_t recomp_lookup_import(uint32_t va) { recomp_func_t f; if (recomp_is_import && ((f = recomp_lookup_manual(va)) || (f = recomp_lookup(va)))) return f; if (va >= IB && va < IB + 16 * NIMP) { cur = (va - IB) / 16; return im; }
    for (int i = 0; i < 16; i++) if (IMP[i].slot == va) { cur = i; hooked++; return im; }
    if (recomp_eh_jump_hook) recomp_eh_jump_hook(va);   /* a guest handler continuing inside a live body */
    printf("STOP: call to unknown address %08X from sub_%08X\n", va, g_cur_func); exit(4); }
static int failed;
static void check(const char *what, int ok) { printf("    %s %s\n", ok ? "pass" : "FAIL", what); failed += !ok; }
static void run(const char *name, int mask, uint32_t want_res, int want_throws, int want_uncaught) {
    printf("%s\n", name); allocs = raises = 0; fail_mask = mask; armed = 1;
    uint32_t s = halloc(64, 1), esp = g_esp, chain = MEM32(g_fs_base); strcpy(S(s + 4), "HELLO"); MEM32(s + 0x14) = 5; MEM32(s + 0x18) = 15;
    g_ebx = 0x11111111; g_esi = 0x22222222; g_edi = 0x33333333; g_ebp = 0x44444444;
    int t = setjmp(out);
    if (!t) { g_ecx = s; PUSH32(g_esp, 5); PUSH32(g_esp, 100); PUSH32(g_esp, 0xDEAD0000); recomp_lookup(0x401CE0)(); }
    armed = 0; check(want_uncaught ? "exception leaves the function" : "function returns", !!t == want_uncaught); check("number of throws", raises == want_throws);
    uint32_t res = MEM32(s + 0x18); const char *x = S(res < 16 ? s + 4 : MEM32(s + 4)); printf("    string: \"%s\" size %u capacity %u\n", x, MEM32(s + 0x14), res);
    check("capacity", res == want_res); check("text", !strcmp(x, want_uncaught ? "" : "HELLO"));
    if (!t) { check("stack balanced", g_esp == esp); check("saved registers restored", g_ebx == 0x11111111 && g_esi == 0x22222222 && g_edi == 0x33333333 && g_ebp == 0x44444444); check("handler chain restored", MEM32(g_fs_base) == chain); }
    g_esp = esp; MEM32(g_fs_base) = chain;
}
void sub_008233E0(void) {   /* WinMain: stands in for the game's, which comes next in the port */
#ifdef EHDIFF
    exit(ehdiff());
#endif
    int used = 0, total = 0; for (int i = 0; i < NIMP; i++) used += calls[i] > 0, total += calls[i];
    printf("REACHED WinMain(instance %08X, cmdline \"%s\", show %u)\n", ARG(0), S(ARG(2)), ARG(3));
    printf("  %.1f ms, %d Windows calls to %d functions (%d through wrapper hooks), %.1f MB of guest heap, %u throws\n", clock() / 1000.0, total, used, hooked, (heap - 0x10000000) / 1048576.0, raises);
    run("1. memory available", 0, 111, 0, 0);
    run("2. first allocation fails: throw, catch, retry smaller", 1, 100, 1, 0);
    run("3. both fail: throw, catch, throw again, clean up, rethrow to caller", 3, 15, 3, 1);
    printf("%d checks failed\n", failed); exit(failed != 0);
}
int main(int c, char **v) {
    setvbuf(stdout, 0, _IONBF, 0); recomp_is_import = all_imports; verbose = getenv("V") != 0;
    if (!guest_map(v[1])) return 2;
    for (int i = 0; i < NIMP; i++) if (IMP[i].name[0] != 'h' || IMP[i].name[4] != '!') MEM32(IMP[i].slot) = IB + 16 * i;
    PUSH32(g_esp, 0xDEAD0000); recomp_lookup(0x6AC89F)(); printf("entry point returned\n"); return 6;
}
