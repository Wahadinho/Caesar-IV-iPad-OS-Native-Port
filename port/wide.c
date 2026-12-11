// The wide-character half of kernel32 and user32: strings are converted and the narrow function does the work.
// Inside this host a narrow string is UTF-8, because the narrow file calls hand their bytes to macOS.
#include "port.h"
#include <stdarg.h>
#include <wchar.h>
#include <unistd.h>

uint32_t port_wcslen(uint32_t w) { uint32_t n = 0; while (w && MEM16(w + 2 * n)) n++; return n; }
static size_t utf8_of(uint32_t w, uint32_t count, char *o, size_t n) {
    size_t k = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t c = MEM16(w + 2 * i);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < count) c = 0x10000 + ((c - 0xD800) << 10) + (MEM16(w + 2 * ++i) - 0xDC00);
        char t[4]; int z = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (z == 1) t[0] = (char)c; else { for (int j = z - 1; j; j--) t[j] = (char)(0x80 | (c & 63)), c >>= 6; t[0] = (char)((z == 2 ? 0xC0 : z == 3 ? 0xE0 : 0xF0) | c); }
        if (k + (size_t)z >= n) break;
        memcpy(o + k, t, (size_t)z); k += (size_t)z;
    }
    if (n) o[k] = 0;
    return k;
}
char *port_utf8(uint32_t w, char *o, size_t n) { if (!w) { if (n) *o = 0; return NULL; } utf8_of(w, port_wcslen(w), o, n); return o; }
uint32_t port_narrow(uint32_t w) {
    if (w < 0x10000u) return w;
    uint32_t len = port_wcslen(w), p = hle_scratch(len * 3 + 1);
    utf8_of(w, len, hle_ptr(p), len * 3 + 1);
    return p;
}
static uint32_t next_utf16(const char **s, uint16_t o[2]) {   // characters produced: 0 at the end
    const uint8_t *p = (const uint8_t *)*s; uint32_t c = *p; int z = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (!c) return 0;
    if (c >= 0x80 && c < 0xC2) z = 1; else if (z > 1) { uint32_t v = c & (0xFF >> (z + 1)); int ok = 1; for (int j = 1; j < z; j++) { if ((p[j] & 0xC0) != 0x80) { ok = 0; break; } v = v << 6 | (p[j] & 63); } if (ok) c = v; else z = 1; }
    *s += z;
    if (c < 0x10000) { o[0] = (uint16_t)c; return 1; }
    c -= 0x10000; o[0] = (uint16_t)(0xD800 + (c >> 10)); o[1] = (uint16_t)(0xDC00 + (c & 0x3FF)); return 2;
}
uint32_t port_put_wide(uint32_t d, uint32_t cap, const char *s) {
    uint32_t n = 0; uint16_t o[2];
    if (!d || !cap) return 0;
    for (uint32_t k; (k = next_utf16(&s, o)) && n + k < cap; ) for (uint32_t i = 0; i < k; i++) MEM16(d + 2 * n++) = o[i];
    MEM16(d + 2 * n) = 0;
    return n;
}
static uint32_t wide_len(const char *s) { uint32_t n = 0, k; uint16_t o[2]; while ((k = next_utf16(&s, o))) n += k; return n; }

void port_call(const char *name) {
    uint32_t va = hle_resolve(name);
    recomp_func_t f = va ? recomp_lookup_import(va) : NULL;
    if (!f) hle_fatal("no %s to call", name);
    f();
}
// arguments named in `mask` are wide strings; the narrow call pops them all
static void narrowed(const char *name, unsigned mask) {
    uint32_t m = hle_scratch_mark();
    for (int i = 0; mask >> i; i++) if (mask >> i & 1) MEM32(g_esp + 4 + 4 * i) = port_narrow(A32(i));
    port_call(name);
    hle_scratch_release(m);
}
#define IN(w, a, mask) static void w(void) { narrowed(a, mask); }
IN(k_CreateFileW, "CreateFileA", 1) IN(k_GetFileAttributesW, "GetFileAttributesA", 1) IN(k_GetFileAttributesExW, "GetFileAttributesExA", 1)
IN(k_SetFileAttributesW, "SetFileAttributesA", 1) IN(k_LoadLibraryW, "LoadLibraryA", 1) IN(k_GetModuleHandleW, "GetModuleHandleA", 1)
IN(k_SetCurrentDirectoryW, "SetCurrentDirectoryA", 1) IN(k_CopyFileW, "CopyFileA", 3) IN(k_MoveFileW, "MoveFileA", 3) IN(k_CreateDirectoryW, "CreateDirectoryA", 1)
IN(k_DeleteFileW, "DeleteFileA", 1) IN(k_RemoveDirectoryW, "RemoveDirectoryA", 1) IN(k_CreateEventW, "CreateEventA", 8) IN(k_CreateMutexW, "CreateMutexA", 4)
IN(k_CreateFileMappingW, "CreateFileMappingA", 32) IN(k_FindResourceW, "FindResourceA", 6) IN(k_GetPrivateProfileIntW, "GetPrivateProfileIntA", 11)
IN(u_LoadIconW, "LoadIconA", 2) IN(u_LoadImageW, "LoadImageA", 2) IN(u_LoadCursorW, "LoadCursorA", 2) IN(u_UnregisterClassW, "UnregisterClassA", 1) IN(u_CreateWindowExW, "CreateWindowExA", 6)
IN(u_MessageBoxW, "MessageBoxA", 6)
static void k_OutputDebugStringW(void) { char b[2000]; if (port_trace("debug")) port_log("debug: %s", port_utf8(A32(0), b, sizeof b)); RET(0, 1); }

// paths out: run the narrow call into scratch, then widen. (handle or size first, as each one has it)
static uint32_t narrow_path(const char *name, int nargs, const uint32_t *args) {   // returns the narrow call's eax
    for (int i = nargs - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, RECOMP_RETADDR); port_call(name); return g_eax;
}
#define SCR(p, n) uint32_t mark_ = hle_scratch_mark(), p = hle_scratch(n)
#define DONE hle_scratch_release(mark_)
// Windows: returns the length if it fits, else the size needed including the NUL
static uint32_t path_result(uint32_t dst, uint32_t cap, const char *s) { uint32_t n = wide_len(s); if (!dst || n >= cap) return n + 1; port_put_wide(dst, cap, s); return n; }
static void k_GetModuleFileNameW(void) { SCR(b, 1024); uint32_t a[3] = { A32(0), b, 1024 }, d = A32(1), c = A32(2); uint32_t r = narrow_path("GetModuleFileNameA", 3, a), n = r && d ? port_put_wide(d, c, hle_ptr(b)) : 0; DONE; RET(n, 3); }
#define OUT2(w, a) static void w(void) { SCR(b, 1024); uint32_t x[2] = { 1024, b }, c = A32(0), d = A32(1); uint32_t r = narrow_path(a, 2, x); if (r) r = path_result(d, c, hle_ptr(b)); DONE; RET(r, 2); }
OUT2(k_GetCurrentDirectoryW, "GetCurrentDirectoryA") OUT2(k_GetTempPathW, "GetTempPathA")
static void k_GetSystemDirectoryW(void) { SCR(b, 1024); uint32_t x[2] = { b, 1024 }, d = A32(0), c = A32(1); uint32_t r = narrow_path("GetSystemDirectoryA", 2, x); if (r) r = path_result(d, c, hle_ptr(b)); DONE; RET(r, 2); }
static void k_GetTempFileNameW(void) { SCR(b, 1024); uint32_t x[4] = { port_narrow(A32(0)), port_narrow(A32(1)), A32(2), b }, d = A32(3); uint32_t r = narrow_path("GetTempFileNameA", 4, x); if (r) port_put_wide(d, 260, hle_ptr(b)); DONE; RET(r, 4); }
// Windows resolves a path against the current directory by its text alone
static void full_path(const char *in, char *o, size_t n) {
    char cwd[1024], h[1024], t[2100]; if (!getcwd(h, sizeof h)) *h = 0; hle_guest_path(h, cwd, sizeof cwd);
    if (in[0] && in[1] == ':') snprintf(t, sizeof t, "%s%s", in, in[2] ? "" : "\\"); else if (*in == '\\' || *in == '/') { if (in[1] == '\\' || in[1] == '/') { snprintf(o, n, "%s", in); return; } snprintf(t, sizeof t, "%.2s%s", cwd, in); } else snprintf(t, sizeof t, "%s\\%s", cwd, in);
    size_t k = 0; for (char *p = t; *p && k + 2 < n; ) {
        char *e = p; while (*e && *e != '\\' && *e != '/') e++; size_t z = (size_t)(e - p);
        if (z == 2 && p[0] == '.' && p[1] == '.') { if (k > 3) { k--; while (k > 3 && o[k - 1] != '\\') k--; } } else if (z && !(z == 1 && *p == '.') && k + z + 2 < n) { memcpy(o + k, p, z); k += z; if (*e) o[k++] = '\\'; }
        p = *e ? e + 1 : e;
    }
    o[k] = 0;
}
static void k_GetFullPathNameW(void) {                   // (path, size, out, &name part)
    char in[1024], f[2100]; uint32_t c = A32(1), d = A32(2), part = A32(3); port_utf8(A32(0), in, sizeof in); full_path(in, f, sizeof f);
    uint32_t r = path_result(d, c, f); if (part && d && r < c) { uint32_t k = r; while (k && MEM16(d + 2 * k - 2) != '\\') k--; MEM32(part) = k < r ? d + 2 * k : 0; }
    RET(r, 4);
}
static void k_GetFullPathNameA(void) {
    char f[2100]; uint32_t c = A32(1), d = A32(2), part = A32(3); full_path(ASTR(0), f, sizeof f); uint32_t n = (uint32_t)strlen(f); if (!d || n >= c) RET(n + 1, 4);
    strcpy(hle_ptr(d), f); if (part) { char *b = strrchr(f, '\\'); MEM32(part) = b && b[1] ? d + (uint32_t)(b + 1 - f) : 0; } RET(n, 4);
}
static void find_data(uint32_t a, uint32_t w) { memcpy(hle_ptr(w), hle_ptr(a), 44); port_put_wide(w + 44, 260, hle_ptr(a + 44)); port_put_wide(w + 564, 14, hle_ptr(a + 304)); }
static void k_FindFirstFileW(void) { SCR(b, 400); uint32_t x[2] = { port_narrow(A32(0)), b }, d = A32(1); uint32_t h = narrow_path("FindFirstFileA", 2, x); if (h != 0xFFFFFFFFu) find_data(b, d); DONE; RET(h, 2); }
static void k_FindNextFileW(void) { SCR(b, 400); uint32_t x[2] = { A32(0), b }, d = A32(1); uint32_t r = narrow_path("FindNextFileA", 2, x); if (r) find_data(b, d); DONE; RET(r, 2); }
static void k_GetVersionExW(void) { uint32_t v = A32(0); MEM32(v + 4) = 5, MEM32(v + 8) = 1, MEM32(v + 12) = 2600, MEM32(v + 16) = 2; port_put_wide(v + 20, 128, "Service Pack 3"); if (MEM32(v) >= 284) memset(hle_ptr(v + 276), 0, 8), MEM16(v + 276) = 3; RET(1, 1); }
static void k_GetStartupInfoW(void) { memset(APTR(0), 0, 68); MEM32(A32(0)) = 68; RET(0, 1); }
static void k_GetCommandLineW(void) { static uint32_t p; if (!p) { narrow_path("GetCommandLineA", 0, NULL); const char *s = hle_ptr(g_eax); uint32_t n = wide_len(s) + 1; p = hle_va(hle_alloc(2 * n)); port_put_wide(p, n, s); } RET(p, 0); }
static void k_lstrcpynW(void) { uint32_t d = A32(0), s = A32(1), n = A32(2), i = 0; for (; i + 1 < n && s && MEM16(s + 2 * i); i++) MEM16(d + 2 * i) = MEM16(s + 2 * i); if (n) MEM16(d + 2 * i) = 0; RET(d, 3); }
static void k_FormatMessageW(void) {       // (flags, source, id, lang, buf, size, args): system messages only
    char t[64]; snprintf(t, sizeof t, "Windows error %u", A32(2)); uint32_t n = wide_len(t), d = A32(4);
    if (A32(0) & 0x100) { uint32_t p = hle_va(hle_alloc(2 * n + 2)); MEM32(d) = p; port_put_wide(p, n + 1, t); } else n = port_put_wide(d, A32(5), t);
    RET(n, 7);
}
static void k_GetPrivateProfileStringW(void) {   // (section, key, default, out, size, file)
    uint32_t cap = A32(4), out = A32(3); SCR(b, cap + 16);
    uint32_t x[6] = { port_narrow(A32(0)), port_narrow(A32(1)), port_narrow(A32(2)), b, cap, port_narrow(A32(5)) };
    narrow_path("GetPrivateProfileStringA", 6, x); uint32_t n = port_put_wide(out, cap, hle_ptr(b)); DONE; RET(n, 6);
}
static void k_WriteConsoleW(void) { char b[4000]; uint32_t n = A32(2); utf8_of(A32(1), n, b, sizeof b); port_log("console: %s", b); if (A32(3)) MEM32(A32(3)) = n; RET(1, 5); }
static void k_GetVolumeInformationW(void) {  // (root, name, size, &serial, &maxlen, &flags, fs, size)
    port_put_wide(A32(1), A32(2), "Macintosh HD"); if (A32(3)) MEM32(A32(3)) = 0x43344d43; if (A32(4)) MEM32(A32(4)) = 255; if (A32(5)) MEM32(A32(5)) = 7; port_put_wide(A32(6), A32(7), "NTFS"); RET(1, 8);
}
static void k_GetDiskFreeSpaceW(void) { if (A32(1)) MEM32(A32(1)) = 8; if (A32(2)) MEM32(A32(2)) = 512; if (A32(3)) MEM32(A32(3)) = 4000000; if (A32(4)) MEM32(A32(4)) = 8000000; RET(1, 5); }

// ---- user32
static void u_RegisterClassExW(void) {       // WNDCLASSEXW is WNDCLASSEXA with wide menu (+36) and class (+40) names
    uint32_t m = hle_scratch_mark(), c = hle_scratch_copy(APTR(0), 48);
    MEM32(c + 36) = port_narrow(MEM32(c + 36)); MEM32(c + 40) = port_narrow(MEM32(c + 40));
    MEM32(g_esp + 4) = c; port_call("RegisterClassExA"); hle_scratch_release(m);
}
static void u_GetClassInfoExW(void) { uint32_t m = hle_scratch_mark(); MEM32(g_esp + 8) = port_narrow(A32(1)); port_call("GetClassInfoExA"); hle_scratch_release(m); }
static void u_DefWindowProcW(void) {
    uint32_t msg = A32(1);
    if (msg == 0x0C && A32(3)) { uint32_t m = hle_scratch_mark(); MEM32(g_esp + 16) = port_narrow(A32(3)); port_call("DefWindowProcA"); hle_scratch_release(m); return; }   // WM_SETTEXT
    port_call("DefWindowProcA");
}
static void u_LoadStringW(void) {            // the narrow one reads the same table; RT_STRING is always wide
    uint32_t cap = A32(3), d = A32(2); SCR(b, 4096); char *s = hle_ptr(b); int n = hle_load_string(A32(0), A32(1), s, 4096); if (n <= 0) *s = 0;
    uint32_t r = port_put_wide(d, cap, s); DONE; RET(r, 4);
}
static int wformat(uint32_t d, const char *what, uint32_t fmt, uint32_t args) {   // wsprintfW: no floats there
    uint32_t n = 0; char t[128], f[16];
    while (MEM16(fmt)) {
        uint16_t c = MEM16(fmt); fmt += 2;
        if (c != '%') { MEM16(d + 2 * n++) = c; continue; }
        if (MEM16(fmt) == '%') { MEM16(d + 2 * n++) = '%'; fmt += 2; continue; }
        int k = 0; f[k++] = '%'; while (k < 12 && strchr("-#0123456789.", MEM16(fmt)) && MEM16(fmt)) f[k++] = (char)MEM16(fmt), fmt += 2;
        int narrow = 0, wide64 = 0; for (;; fmt += 2) { c = MEM16(fmt); if (c == 'h') narrow = 1; else if (c == 'I' && MEM16(fmt + 2) == '6') wide64 = 1, fmt += 4; else if (c != 'l' && c != 'w') break; }
        fmt += 2; f[k] = 0;
        if (c == 's' || c == 'S') { uint32_t s = MEM32(args); args += 4; int na = narrow || c == 'S'; int prec = strchr(f, '.') ? atoi(strchr(f, '.') + 1) : 1 << 20; for (int i = 0; s && i < prec; i++) { uint16_t ch = na ? MEM8(s + i) : MEM16(s + 2 * i); if (!ch) break; MEM16(d + 2 * n++) = ch; } continue; }
        if (c == 'c' || c == 'C') { MEM16(d + 2 * n++) = MEM32(args); args += 4; continue; }
        uint64_t v = MEM32(args); args += 4; if (wide64) v |= (uint64_t)MEM32(args) << 32, args += 4; else if (c == 'd' || c == 'i') v = (uint64_t)(int64_t)(int32_t)v;
        if (c == 'p') { strcpy(f, "%08"); c = 'X'; }
        size_t z = strlen(f); f[z] = 'l'; f[z + 1] = 'l'; f[z + 2] = (char)c; f[z + 3] = 0; snprintf(t, sizeof t, f, v);
        for (char *q = t; *q; q++) MEM16(d + 2 * n++) = (uint8_t)*q;
    }
    MEM16(d + 2 * n) = 0; return (int)n;
}
static void u_wsprintfW(void) { RET(wformat(A32(0), "wsprintfW", A32(1), g_esp + 12), 0); }   // cdecl
#define SAME(w, a) static void w(void) { port_call(a); }
SAME(u_DispatchMessageW, "DispatchMessageA") SAME(u_PeekMessageW, "PeekMessageA") SAME(u_GetMessageW, "GetMessageA") SAME(u_PostMessageW, "PostMessageA") SAME(u_SendMessageW, "SendMessageA") SAME(u_PostThreadMessageW, "PostThreadMessageA")
SAME(u_GetWindowLongW, "GetWindowLongA") SAME(u_SetWindowLongW, "SetWindowLongA") SAME(u_GetClassLongW, "GetClassLongA") SAME(u_SetClassLongW, "SetClassLongA") SAME(u_TranslateAcceleratorW, "TranslateAcceleratorA")
SAME(u_SystemParametersInfoW, "SystemParametersInfoA") SAME(u_CallWindowProcW, "CallWindowProcA")
static void u_SetWindowTextW(void) { narrowed("SetWindowTextA", 2); }

#define E(n, f) { n, f }
const win32hle_shim port_wide[] = {
    E("CreateFileW", k_CreateFileW), E("GetFileAttributesW", k_GetFileAttributesW), E("GetFileAttributesExW", k_GetFileAttributesExW), E("SetFileAttributesW", k_SetFileAttributesW),
    E("LoadLibraryW", k_LoadLibraryW), E("GetModuleHandleW", k_GetModuleHandleW), E("SetCurrentDirectoryW", k_SetCurrentDirectoryW), E("CopyFileW", k_CopyFileW), E("MoveFileW", k_MoveFileW),
    E("CreateDirectoryW", k_CreateDirectoryW), E("DeleteFileW", k_DeleteFileW), E("RemoveDirectoryW", k_RemoveDirectoryW), E("CreateEventW", k_CreateEventW), E("CreateMutexW", k_CreateMutexW),
    E("CreateFileMappingW", k_CreateFileMappingW), E("FindResourceW", k_FindResourceW), E("GetPrivateProfileIntW", k_GetPrivateProfileIntW), E("OutputDebugStringW", k_OutputDebugStringW),
    E("GetModuleFileNameW", k_GetModuleFileNameW), E("GetCurrentDirectoryW", k_GetCurrentDirectoryW), E("GetTempPathW", k_GetTempPathW), E("GetSystemDirectoryW", k_GetSystemDirectoryW),
    E("GetTempFileNameW", k_GetTempFileNameW), E("GetFullPathNameW", k_GetFullPathNameW), E("GetFullPathNameA", k_GetFullPathNameA), E("FindFirstFileW", k_FindFirstFileW), E("FindNextFileW", k_FindNextFileW), E("GetVersionExW", k_GetVersionExW),
    E("GetStartupInfoW", k_GetStartupInfoW), E("GetCommandLineW", k_GetCommandLineW), E("lstrcpynW", k_lstrcpynW), E("FormatMessageW", k_FormatMessageW), E("GetPrivateProfileStringW", k_GetPrivateProfileStringW),
    E("WriteConsoleW", k_WriteConsoleW), E("GetVolumeInformationW", k_GetVolumeInformationW), E("GetDiskFreeSpaceW", k_GetDiskFreeSpaceW),
    E("LoadIconW", u_LoadIconW), E("LoadImageW", u_LoadImageW), E("LoadCursorW", u_LoadCursorW), E("UnregisterClassW", u_UnregisterClassW), E("CreateWindowExW", u_CreateWindowExW), E("MessageBoxW", u_MessageBoxW),
    E("RegisterClassExW", u_RegisterClassExW), E("GetClassInfoExW", u_GetClassInfoExW), E("DefWindowProcW", u_DefWindowProcW), E("LoadStringW", u_LoadStringW), E("wsprintfW", u_wsprintfW),
    E("DispatchMessageW", u_DispatchMessageW), E("PeekMessageW", u_PeekMessageW), E("GetMessageW", u_GetMessageW), E("PostMessageW", u_PostMessageW), E("SendMessageW", u_SendMessageW), E("PostThreadMessageW", u_PostThreadMessageW),
    E("GetWindowLongW", u_GetWindowLongW), E("SetWindowLongW", u_SetWindowLongW), E("GetClassLongW", u_GetClassLongW), E("SetClassLongW", u_SetClassLongW), E("TranslateAcceleratorW", u_TranslateAcceleratorW),
    E("SystemParametersInfoW", u_SystemParametersInfoW), E("CallWindowProcW", u_CallWindowProcW), E("SetWindowTextW", u_SetWindowTextW),
    { 0, 0 } };
