// msvcrt.dll as d3dx9_29.dll uses it. All cdecl: the caller pops the arguments. Floating results go on the x87 stack.
#include "port.h"
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <time.h>
#define C(v) do { g_eax = (uint32_t)(v); g_esp += 4; return; } while (0)
static double D(int i) { double d; memcpy(&d, hle_ptr(g_esp + 4 + 4 * i), 8); return d; }
static void fret(double d) { fp_push_impl(g_st, &g_fp_top, d); g_esp += 4; }
static double fpop1(void) { return fp_pop_impl(g_st, &g_fp_top); }
static void c_malloc(void) { C(hle_va(hle_heap_alloc(A32(0) ? A32(0) : 1, 0))); }
static void c_calloc(void) { C(hle_va(hle_heap_alloc(A32(0) * A32(1) ? A32(0) * A32(1) : 1, 1))); }
static void c_realloc(void) { if (!A32(0)) C(hle_va(hle_heap_alloc(A32(1), 0))); if (!A32(1)) { hle_heap_free(APTR(0)); C(0); } C(hle_va(hle_heap_realloc(APTR(0), A32(1), 0))); }
static void c_free(void) { if (A32(0)) hle_heap_free(APTR(0)); C(0); }
static void c_initterm(void) { uint32_t a = A32(0), b = A32(1); for (; a < b; a += 4) if (MEM32(a)) hle_call_guest(MEM32(a), 0, NULL); C(0); }
static void c_adjust(void) { C(0); }
static uint32_t seed = 1; static void c_srand(void) { seed = A32(0); C(0); } static void c_rand(void) { seed = seed * 214013 + 2531011; C(seed >> 16 & 0x7fff); }
static void c_atol(void) { C(strtol(ASTR(0), 0, 10)); }
static void c_atof(void) { fret(strtod(ASTR(0), 0)); }
static void c_ultoa(void) { uint32_t v = A32(0), r = A32(2), d = A32(1); char t[40]; int n = 0; do { uint32_t k = v % r; t[n++] = (char)(k < 10 ? '0' + k : 'a' + k - 10); v /= r; } while (v); char *o = hle_ptr(d); while (n) *o++ = t[--n]; *o = 0; C(d); }
static void c_wcstombs(void) { uint32_t d = A32(0), s = A32(1), n = A32(2), i = 0; for (; !d || i < n; i++) { uint32_t c = MEM16(s + 2 * i); if (d) MEM8(d + i) = (uint8_t)c; if (!c) break; } C(i); }
static void c_wcslen(void) { C(port_wcslen(A32(0))); }
#define IS(n) static void c_##n(void) { uint32_t c = A32(0); C(c < 128 ? n((int)c) != 0 : 0); } static void c_w##n(void) { uint32_t c = A32(0) & 0xFFFF; C(c < 128 ? n((int)c) != 0 : 0); }
IS(isxdigit) IS(isalnum) IS(isalpha) IS(isspace) IS(isdigit) IS(ispunct)
static void c_toupper(void) { C(A32(0) < 128 ? toupper((int)A32(0)) : A32(0)); } static void c_tolower(void) { C(A32(0) < 128 ? tolower((int)A32(0)) : A32(0)); }
static void c_strchr(void) { C(hle_va(strchr(ASTR(0), (int)(A32(1) & 255)))); }
static void c_stricmp(void) { C(strcasecmp(ASTR(0), ASTR(1))); }
static void c_strdup(void) { C(hle_guest_strdup(ASTR(0))); }
static void c_memmove(void) { uint32_t d = A32(0); memmove(hle_ptr(d), APTR(1), A32(2)); C(d); }
static void c_floor(void) { fret(floor(D(0))); } static void c_ceil(void) { fret(ceil(D(0))); } static void c_ldexp(void) { fret(ldexp(D(0), (int)A32(2))); }
static void c_frexp(void) { int e; double r = frexp(D(0), &e); MEM32(A32(2)) = (uint32_t)e; fret(r); }
static void c_modf(void) { double i, r = modf(D(0), &i); memcpy(APTR(2), &i, 8); fret(r); }
static void c_isnan(void) { C(isnan(D(0)) != 0); } static void c_finite(void) { C(isfinite(D(0)) != 0); }
static void c_fpclass(void) { double x = D(0); int n = signbit(x) != 0; C(isnan(x) ? 2 : isinf(x) ? (n ? 4 : 0x200) : x == 0 ? (n ? 0x20 : 0x40) : !isnormal(x) ? (n ? 0x10 : 0x80) : n ? 8 : 0x100); }
#define CI(n, f) static void c_CI##n(void) { double x = fpop1(); fret(f(x)); }
CI(cosh, cosh) CI(sinh, sinh) CI(tanh, tanh) CI(exp, exp) CI(asin, asin) CI(acos, acos) CI(sqrt, sqrt)
static void c_CIfmod(void) { double y = fpop1(), x = fpop1(); fret(fmod(x, y)); } static void c_CIpow(void) { double y = fpop1(), x = fpop1(); fret(pow(x, y)); }
static void c_controlfp(void) { C(0x9001F); } static void c_clearfp(void) { C(0); } static void c_setlocale(void) { static uint32_t c; if (!c) c = hle_guest_strdup("C"); C(c); }
static void c_strtime(void) { strcpy(ASTR(0), "12:00:00"); C(A32(0)); } static void c_strdate(void) { strcpy(ASTR(0), "01/01/06"); C(A32(0)); }
static void c_tempnam(void) { C(0); }
static void c_exit(void) { hle_exit((int)A32(0)); }
static void c_fatal(void) { hle_fatal("msvcrt %s called from sub_%08X", g_cur_import, g_cur_func); }
static void c_vsnprintf(void) { uint32_t n = A32(1); char *t = malloc(65536); int r = hle_guest_format(t, 65536, ASTR(2), A32(3)); if (n) { uint32_t k = (uint32_t)r < n ? (uint32_t)r + 1 : n; memcpy(APTR(0), t, k); } free(t); C((uint32_t)r < n || (uint32_t)r == n ? r : -1); }
static void c_sscanf(void) {                  // the few conversions d3dx's assembler uses: %d %u %x %f %s %c with widths
    const char *s = ASTR(0), *f = ASTR(1); uint32_t a = g_esp + 12; int got = 0; const char *s0 = s;
    while (*f) {
        if (isspace((uint8_t)*f)) { while (isspace((uint8_t)*s)) s++; f++; continue; }
        if (*f != '%') { if (*s != *f) break; s++, f++; continue; }
        f++; int skip = *f == '*' ? f++, 1 : 0, w = 0, l = 0; while (isdigit((uint8_t)*f)) w = w * 10 + *f++ - '0'; while (*f == 'l' || *f == 'h') l = *f++;
        char c = *f++, b[256]; if (c == 'n') { MEM32(MEM32(a)) = (uint32_t)(s - s0); a += 4; continue; }
        if (c != 'c') while (isspace((uint8_t)*s)) s++; if (!*s) { if (!got) got = -1; break; }
        uint32_t p = skip ? 0 : MEM32(a); if (!skip) a += 4; char *e; snprintf(b, w && w < 255 ? (size_t)w + 1 : sizeof b, "%s", s);
        if (c == 'c') { for (int i = 0; i < (w ? w : 1); i++) if (p) MEM8(p + i) = (uint8_t)s[i]; s += w ? w : 1; }
        else if (c == 's') { int i = 0; while (b[i] && !isspace((uint8_t)b[i])) { if (p) MEM8(p + i) = (uint8_t)b[i]; i++; } if (p) MEM8(p + i) = 0; s += i; }
        else if (strchr("fgeE", c)) { double v = strtod(b, &e); if (e == b) break; if (p) { if (l == 'l') memcpy(hle_ptr(p), &v, 8); else { float q = (float)v; memcpy(hle_ptr(p), &q, 4); } } s += e - b; }
        else { long long v = strtoll(b, &e, c == 'x' || c == 'X' ? 16 : c == 'i' ? 0 : c == 'o' ? 8 : 10); if (e == b) break; if (p) { if (l == 'h') MEM16(p) = (uint16_t)v; else MEM32(p) = (uint32_t)v; } s += e - b; }
        if (!skip) got++;
    }
    C(got);
}
static void c_qsort(void) {                   // (base, n, width, compare) with a guest comparison
    uint32_t b = A32(0), n = A32(1), w = A32(2), f = A32(3), m = hle_scratch_mark(), t = hle_scratch(w);
    for (uint32_t gap = n / 2; gap; gap /= 2) for (uint32_t i = gap; i < n; i++) {
        memcpy(hle_ptr(t), hle_ptr(b + i * w), w); uint32_t j = i;
        for (; j >= gap; j -= gap) { uint32_t x[2] = { b + (j - gap) * w, t }; if ((int32_t)hle_call_guest(f, 2, x) <= 0) break; memcpy(hle_ptr(b + j * w), hle_ptr(b + (j - gap) * w), w); }
        memcpy(hle_ptr(b + j * w), hle_ptr(t), w);
    }
    hle_scratch_release(m); C(0);
}
// setjmp/longjmp: translated calls push no real return address, so longjmp finds the body that owns the saved esp and
// resumes it after its call to setjmp, which the translator lists as a landing pad (as native32/eh32.c does)
static void c_setjmp3(void) { uint32_t b = A32(0); MEM32(b) = g_ebp, MEM32(b + 4) = g_ebx, MEM32(b + 8) = g_edi, MEM32(b + 12) = g_esi, MEM32(b + 16) = g_esp + 4, MEM32(b + 20) = g_cur_func, MEM32(b + 24) = MEM32(g_fs_base); C(0); }
static int after_setjmp(uint32_t va) {
    static uint32_t sj; if (!sj) sj = hle_resolve("_setjmp3"); uint32_t slot = 0;
    if (MEM8(va - 6) == 0xFF && MEM8(va - 5) == 0x15) slot = MEM32(va - 4); else if (MEM8(va - 5) == 0xE8) { uint32_t t = va + MEM32(va - 4); if (MEM8(t) == 0xFF && MEM8(t + 1) == 0x25) slot = MEM32(t + 2); }
    return slot && MEM32(slot) == sj;
}
static void c_longjmp(void) {
    uint32_t b = A32(0), v = A32(1), esp = MEM32(b + 16), to = 0; recomp_ehframe_t *f = recomp_eh_owner(esp);
    for (const uint32_t *r = f ? f->resume_at : NULL; r && *r && !to; r++) if (after_setjmp(*r)) to = *r;
    if (port_trace("crt")) port_log("longjmp(%u) to %08X", v, to);
    if (!to) hle_fatal("longjmp: no setjmp to return to (esp %08X)", esp);
    g_ebp = MEM32(b), g_ebx = MEM32(b + 4), g_edi = MEM32(b + 8), g_esi = MEM32(b + 12), g_esp = esp, g_eax = v ? v : 1; MEM32(g_fs_base) = MEM32(b + 24); recomp_eh_resume(f, to);
}
#define E(n, f) { n, f }
const win32hle_shim port_crt[] = {
    E("malloc", c_malloc), E("??2@YAPAXI@Z", c_malloc), E("calloc", c_calloc), E("realloc", c_realloc), E("free", c_free), E("??3@YAXPAX@Z", c_free), E("_initterm", c_initterm), E("_adjust_fdiv", c_adjust),
    E("srand", c_srand), E("rand", c_rand), E("atol", c_atol), E("atoi", c_atol), E("atof", c_atof), E("_ultoa", c_ultoa), E("wcstombs", c_wcstombs), E("wcslen", c_wcslen),
    E("isxdigit", c_isxdigit), E("isalnum", c_isalnum), E("isalpha", c_isalpha), E("isspace", c_isspace), E("isdigit", c_isdigit), E("iswspace", c_wisspace), E("iswalpha", c_wisalpha), E("iswdigit", c_wisdigit), E("iswpunct", c_wispunct),
    E("toupper", c_toupper), E("tolower", c_tolower), E("strchr", c_strchr), E("_stricmp", c_stricmp), E("_strdup", c_strdup), E("memmove", c_memmove), E("floor", c_floor), E("ceil", c_ceil), E("ldexp", c_ldexp), E("frexp", c_frexp), E("modf", c_modf),
    E("_isnan", c_isnan), E("_finite", c_finite), E("_fpclass", c_fpclass), E("_CIcosh", c_CIcosh), E("_CIsinh", c_CIsinh), E("_CItanh", c_CItanh), E("_CIexp", c_CIexp), E("_CIasin", c_CIasin), E("_CIacos", c_CIacos), E("_CIsqrt", c_CIsqrt), E("_CIfmod", c_CIfmod), E("_CIpow", c_CIpow),
    E("_controlfp", c_controlfp), E("_clearfp", c_clearfp), E("setlocale", c_setlocale), E("_strtime", c_strtime), E("_strdate", c_strdate), E("_tempnam", c_tempnam), E("exit", c_exit), E("_purecall", c_fatal), E("?terminate@@YAXXZ", c_fatal),
    E("_vsnprintf", c_vsnprintf), E("sscanf", c_sscanf), E("qsort", c_qsort), E("_setjmp3", c_setjmp3), E("longjmp", c_longjmp),
    { 0, 0 } };
