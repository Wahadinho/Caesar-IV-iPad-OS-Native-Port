// 32-bit stand-ins for the msvcrt/kernel32 calls d3dx9_29's effect compiler makes.
// Text and float formatting go to the Python host through int 0x80.
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16;
#define X __declspec(dllexport)
#define STD __stdcall
int _fltused = 1;
static u32 hyper(u32 id, void *args) { u32 r; __asm__ volatile("int $0x80" : "=a"(r) : "a"(id), "b"(args) : "memory", "ecx", "edx"); return r; }
#define H(id, first) hyper(id, (void *)&first)
// ---- heap: size-class free lists over a bump region the host maps at 0x20000000
static u8 *brk_ = (u8 *)0x20000000; static void *freel[32];
static int cls(u32 n) { int c = 4; while ((1u << c) < n) c++; return c; }
void *memset(void *d, int c, u32 n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, u32 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
X void *x_malloc(u32 n) { int c = cls(n + 8); u32 *p = freel[c]; if (p) freel[c] = *(void **)(p + 2); else { p = (u32 *)brk_; brk_ += 1u << c; } p[0] = c; p[1] = n; return p + 2; }
X void x_free(void *v) { if (!v) return; u32 *p = (u32 *)v - 2; *(void **)v = freel[p[0]]; freel[p[0]] = p; }
X void *x_calloc(u32 a, u32 b) { return memset(x_malloc(a * b), 0, a * b); }
X void *x_realloc(void *v, u32 n) { if (!v) return x_malloc(n); u32 o = ((u32 *)v)[-1]; void *p = x_malloc(n); memcpy(p, v, o < n ? o : n); x_free(v); return p; }
X void *x_memmove(void *d, const void *s, u32 n) { u8 *p = d; const u8 *q = s; if (p < q) while (n--) *p++ = *q++; else while (n--) p[n] = q[n]; return d; }
X void x_initterm(void (**a)(void), void (**b)(void)) { for (; a < b; a++) if (*a) (*a)(); }
X void x_qsort(u8 *b, u32 n, u32 w, int (*f)(const void *, const void *)) { for (u32 i = 1; i < n; i++) for (u32 j = i; j && f(b + (j - 1) * w, b + j * w) > 0; j--) for (u32 k = 0; k < w; k++) { u8 t = b[(j - 1) * w + k]; b[(j - 1) * w + k] = b[j * w + k]; b[j * w + k] = t; } }
// ---- ctype / string
#define UP(c) ((c) >= 'A' && (c) <= 'Z')
#define LO(c) ((c) >= 'a' && (c) <= 'z')
#define DG(c) ((c) >= '0' && (c) <= '9')
X int x_isxdigit(int c) { return DG(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
X int x_isalnum(int c) { return UP(c) || LO(c) || DG(c); }
X int x_isalpha(int c) { return UP(c) || LO(c); }
X int x_isdigit(int c) { return DG(c); }
X int x_isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
X int x_iswpunct(int c) { return c > 32 && c < 127 && !x_isalnum(c); }
X int x_toupper(int c) { return LO(c) ? c - 32 : c; }
X int x_tolower(int c) { return UP(c) ? c + 32 : c; }
X char *x_strchr(char *s, int c) { for (;; s++) { if (*s == (char)c) return s; if (!*s) return 0; } }
X int x_stricmp(const char *a, const char *b) { for (;; a++, b++) { int d = x_tolower((u8)*a) - x_tolower((u8)*b); if (d || !*a) return d; } }
X u32 x_wcslen(const u16 *s) { u32 n = 0; while (s[n]) n++; return n; }
X u32 x_strlen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
X char *x_strdup(const char *s) { u32 n = x_strlen(s) + 1; return memcpy(x_malloc(n), s, n); }
X u32 x_wcstombs(char *d, const u16 *s, u32 n) { u32 i = 0; for (; i < n; i++) { if (d) d[i] = (char)s[i]; if (!s[i]) return i; } return i; }
X int x_atoi(const char *s) { while (x_isspace(*s)) s++; int g = 1; if (*s == '-') g = -1, s++; else if (*s == '+') s++; int v = 0; while (DG(*s)) v = v * 10 + *s++ - '0'; return g * v; }
X char *x_ultoa(u32 v, char *d, int r) { char t[34]; int n = 0, i = 0; do { int k = v % r; t[n++] = k < 10 ? '0' + k : 'a' + k - 10; v /= r; } while (v); while (n) d[i++] = t[--n]; d[i] = 0; return d; }
static u32 seed = 1; X void x_srand(u32 s) { seed = s; } X int x_rand(void) { seed = seed * 214013 + 2531011; return (seed >> 16) & 0x7fff; }
// ---- host-formatted
X int x_vsnprintf(char *d, u32 n, const char *f, void *ap) { return H(1, d); }
X int x_sscanf(const char *s, const char *f, ...) { return H(2, s); }
X double x_atof(const char *s) { double r; void *a[2] = { (void *)s, &r }; hyper(3, a); return r; }
static double fn2(u32 id, double x, double y) { double a[3] = { x, y, 0 }; hyper(id, a); return a[2]; }
X double x_floor(double x) { return fn2(10, x, 0); }
X double x_ceil(double x) { return fn2(11, x, 0); }
X double x_ldexp(double x, int e) { return fn2(12, x, e); }
X double x_frexp(double x, int *e) { double y = fn2(13, x, 0); *e = (int)fn2(14, x, 0); return y; }
X double x_modf(double x, double *i) { *i = fn2(15, x, 0); return x - *i; }
X int x_isnan(double x) { return x != x; }
X int x_finite(double x) { return x - x == 0; }
X int x_fpclass(double x) { return x != x ? 2 : x - x != 0 ? (x < 0 ? 4 : 0x200) : x == 0 ? 0x40 : x < 0 ? 8 : 0x100; }
X u32 x_controlfp(u32 n, u32 m) { return 0x9001f; } X u32 x_clearfp(void) { return 0; }
// _CI*: arguments on the x87 stack
#define CI1(name, id) __attribute__((used)) static double __cdecl name##_c(double x) { return fn2(id, x, 0); } X __attribute__((naked)) void name(void) { __asm__("subl $8,%esp; fstpl (%esp); call _" #name "_c; addl $8,%esp; ret"); }
#define CI2(name, id) __attribute__((used)) static double __cdecl name##_c(double x, double y) { return fn2(id, x, y); } X __attribute__((naked)) void name(void) { __asm__("subl $16,%esp; fstpl 8(%esp); fstpl (%esp); call _" #name "_c; addl $16,%esp; ret"); }
CI1(x_CIcosh, 20) CI1(x_CIexp, 21) CI1(x_CIsinh, 22) CI1(x_CItanh, 23) CI1(x_CIasin, 24) CI1(x_CIacos, 25) CI1(x_CIsqrt, 26) CI2(x_CIpow, 27) CI2(x_CIfmod, 28)
// ---- setjmp / longjmp (VC layout: ebp ebx edi esi esp eip)
X __attribute__((naked)) int x_setjmp3(void) { __asm__("movl 4(%esp),%edx; movl %ebp,(%edx); movl %ebx,4(%edx); movl %edi,8(%edx); movl %esi,12(%edx); movl %esp,16(%edx); movl (%esp),%eax; movl %eax,20(%edx); xorl %eax,%eax; ret"); }
X __attribute__((naked)) void x_longjmp(void) { __asm__("movl 4(%esp),%edx; movl 8(%esp),%eax; testl %eax,%eax; jne 1f; incl %eax; 1: movl (%edx),%ebp; movl 4(%edx),%ebx; movl 8(%edx),%edi; movl 12(%edx),%esi; movl 16(%edx),%esp; movl 20(%edx),%ecx; movl %ecx,(%esp); ret"); }
// ---- kernel32
X u32 STD k_HeapAlloc(u32 h, u32 f, u32 n) { void *p = x_malloc(n); if (f & 8) memset(p, 0, n); return (u32)p; }
X u32 STD k_HeapFree(u32 h, u32 f, void *p) { x_free(p); return 1; }
X u32 STD k_GetProcessHeap(void) { return 0x1000; }
X void STD k_cs1(u32 p) {}
X int STD k_InterlockedIncrement(int *p) { return ++*p; } X int STD k_InterlockedDecrement(int *p) { return --*p; }
X int STD k_InterlockedExchange(int *p, int v) { int o = *p; *p = v; return o; }
X int STD k_InterlockedCompareExchange(int *p, int v, int c) { int o = *p; if (o == c) *p = v; return o; }
X u32 STD k_zero0(void) { return 0; } X u32 STD k_zero1(u32 a) { return 0; } X u32 STD k_zero2(u32 a, u32 b) { return 0; } X u32 STD k_zero3(u32 a, u32 b, u32 c) { return 0; } X u32 STD k_one1(u32 a) { return 1; }
X u32 STD k_GetTickCount(void) { return 1000; } X u32 STD k_GetACP(void) { return 1252; } X u32 STD k_tid(void) { return 4; }
X u32 STD k_QueryPerformanceCounter(u32 *p) { p[0] = 12345; p[1] = 0; return 1; } X void STD k_GetSystemTimeAsFileTime(u32 *p) { p[0] = 1; p[1] = 2; }
X u32 STD k_GetVersionExA(u32 *p) { p[1] = 5; p[2] = 1; p[3] = 2600; p[4] = 2; return 1; }
X void STD k_GetSystemInfo(u32 *p) { memset(p, 0, 36); p[1] = 4096; p[5] = 1; }
X u32 STD k_VirtualAlloc(u32 a, u32 n, u32 t, u32 p) { if (a) return a; brk_ = (u8 *)(((u32)brk_ + 0xffff) & ~0xffffu); u32 r = (u32)brk_; brk_ += n; return r; }
X u32 STD k_CompareStringA(u32 l, u32 f, const char *a, int na, const char *b, int nb) { if (na < 0) na = x_strlen(a); if (nb < 0) nb = x_strlen(b); for (int i = 0;; i++) { int ca = i < na ? (u8)a[i] : 0, cb = i < nb ? (u8)b[i] : 0; if (f & 1) ca = x_tolower(ca), cb = x_tolower(cb); if (ca != cb) return ca < cb ? 1 : 3; if (i >= na && i >= nb) return 2; } }
X int STD k_lstrcmpiA(const char *a, const char *b) { return x_stricmp(a, b); }
X int STD k_MultiByteToWideChar(u32 cp, u32 f, const char *s, int n, u16 *d, int m) { if (n < 0) n = x_strlen(s) + 1; if (m) for (int i = 0; i < n && i < m; i++) d[i] = (u8)s[i]; return n; }
X int STD k_WideCharToMultiByte(u32 cp, u32 f, const u16 *s, int n, char *d, int m, u32 a, u32 b) { if (n < 0) n = x_wcslen(s) + 1; if (m) for (int i = 0; i < n && i < m; i++) d[i] = (char)s[i]; return n; }
X void unhandled(void) { hyper(99, 0); }
X char *x_setlocale(int c, const char *l) { static char n[2] = "C"; return n; }
