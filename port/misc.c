// Windows functions the game needs that pcrecomp's layer lacks: paths (shlwapi), strings and variants (oleaut32),
// monitors and window odds and ends (user32), exceptions, and the network and certificate calls the wrapper names.
#include "port.h"
#include <ctype.h>
#include <sys/stat.h>
int native32_cxx_raise(uint32_t n, uint32_t args);
extern int port_screen_w, port_screen_h;

// ---- exceptions
static void k_RaiseException(void) {
    uint32_t code = A32(0);
    if (port_trace("throw")) port_log("RaiseException(%08X) from sub_%08X", code, g_cur_func);
    if (code == 0xE06D7363u) native32_cxx_raise(A32(2), A32(3));          // returns only if no guest frame catches it
    if (code == 0x406D1388u) RET(0, 4);                                   // "this thread's name is", for a debugger
    extern void port_backtrace(void); port_backtrace();
    hle_fatal("RaiseException(0x%08X) from sub_%08X: nothing caught it", code, g_cur_func);
}

// ---- shlwapi: one body for both character widths
static uint32_t W_;                                                       // width of this call's characters: 1 or 2
static uint32_t ch(uint32_t p, int i) { return W_ == 2 ? MEM16(p + 2 * i) : MEM8(p + i); }
static void set(uint32_t p, int i, uint32_t c) { if (W_ == 2) MEM16(p + 2 * i) = (uint16_t)c; else MEM8(p + i) = (uint8_t)c; }
static int len(uint32_t p) { int n = 0; while (ch(p, n)) n++; return n; }
static uint32_t at(uint32_t p, int i) { return p + W_ * i; }
static int slash(uint32_t c) { return c == '\\' || c == '/'; }
static int name_at(uint32_t p) { int k = 0; for (int i = 0; ch(p, i); i++) if ((slash(ch(p, i)) || ch(p, i) == ':') && ch(p, i + 1) && !slash(ch(p, i + 1))) k = i + 1; return k; }
static int ext_at(uint32_t p) { int n = len(p), k = n; for (int i = 0; i < n; i++) { uint32_t c = ch(p, i); if (c == '.') k = i; else if (c == '\\' || c == ' ') k = n; } return k; }
static int root_len(uint32_t p) { if (ch(p, 0) && ch(p, 1) == ':') return ch(p, 2) == '\\' ? 3 : 2; if (slash(ch(p, 0)) && slash(ch(p, 1))) { int i = 2, s = 0; for (; ch(p, i); i++) if (slash(ch(p, i)) && ++s == 2) break; return i; } return slash(ch(p, 0)) ? 1 : 0; }
static int host_stat(uint32_t p, struct stat *st) { char g[1024], h[1024]; if (!p) return 0; if (W_ == 2) port_utf8(p, g, sizeof g); else snprintf(g, sizeof g, "%s", (char *)hle_ptr(p)); return hle_host_path(g, h, sizeof h) && stat(h, st) == 0; }
#define BOTH(n, ...) static void s_##n(void) __VA_ARGS__ static void s_##n##A(void) { W_ = 1; s_##n(); } static void s_##n##W(void) { W_ = 2; s_##n(); }
BOTH(PathFindFileName, { uint32_t p = A32(0); RET(p ? at(p, name_at(p)) : 0, 1); })
BOTH(PathFindExtension, { uint32_t p = A32(0); RET(p ? at(p, ext_at(p)) : 0, 1); })
BOTH(PathRemoveExtension, { uint32_t p = A32(0); if (p) set(p, ext_at(p), 0); RETV(1); })
BOTH(PathAddExtension, { uint32_t p = A32(0), e = A32(1); if (!p || ch(p, ext_at(p))) RET(0, 2); int n = len(p), i = 0; if (e) while (ch(e, i)) { set(p, n + i, ch(e, i)); i++; } set(p, n + i, 0); RET(1, 2); })
BOTH(PathRenameExtension, { uint32_t p = A32(0), e = A32(1); int n = ext_at(p), i = 0; if (n + len(e) >= 260) RET(0, 2); while (ch(e, i)) { set(p, n + i, ch(e, i)); i++; } set(p, n + i, 0); RET(1, 2); })
BOTH(PathFileExists, { struct stat st; RET(host_stat(A32(0), &st), 1); })
BOTH(PathIsDirectory, { struct stat st; RET(host_stat(A32(0), &st) && S_ISDIR(st.st_mode) ? 16 : 0, 1); })
BOTH(PathIsFileSpec, { uint32_t p = A32(0); int r = p != 0; for (int i = 0; p && ch(p, i); i++) if (ch(p, i) == '\\' || ch(p, i) == ':') r = 0; RET(r, 1); })
BOTH(PathIsRelative, { uint32_t p = A32(0); RET(!p || !ch(p, 0) || !(slash(ch(p, 0)) || ch(p, 1) == ':'), 1); })
BOTH(PathRemoveFileSpec, { uint32_t p = A32(0); int n = len(p), r = root_len(p), k = -1; for (int i = 0; i < n; i++) if (ch(p, i) == '\\') k = i; if (k < r) k = r < n ? r : n; set(p, k, 0); RET(k != n, 1); })
BOTH(PathStripToRoot, { uint32_t p = A32(0); int r = root_len(p); set(p, r, 0); RET(r > 0, 1); })
BOTH(PathCombine, {        // (out, dir, file): joins, then folds . and ..
    uint32_t o = A32(0), d = A32(1), f = A32(2); static uint32_t t[2100]; int n = 0;
    if (!o || (!d && !f)) RET(0, 3);
    if (f && root_len(f) > 1) d = 0;
    if (d) { for (int i = 0; ch(d, i) && n < 1000; i++) t[n++] = ch(d, i); if (f && slash(ch(f, 0))) n = root_len(d) > 2 ? 2 : n; else if (n && !slash(t[n - 1])) t[n++] = '\\'; }
    if (f) for (int i = 0; ch(f, i) && n < 2000; i++) t[n++] = ch(f, i);
    t[n] = 0; int k = 0, root = t[0] && t[1] == ':' ? 3 : 0;
    for (int i = 0; i < n; ) {
        int e = i; while (e < n && !slash(t[e])) e++;
        if (e - i == 1 && t[i] == '.') { i = e + 1; continue; }
        if (e - i == 2 && t[i] == '.' && t[i + 1] == '.') { if (k > root) { k--; while (k > root && t[k - 1] != '\\') k--; } i = e + 1; continue; }
        while (i < e) t[k++] = t[i++];
        if (e < n) t[k++] = '\\'; i = e + 1;
    }
    for (int i = 0; i < k; i++) set(o, i, t[i]); set(o, k, 0); RET(o, 3);
})

// ---- oleaut32: BSTRs carry their byte length at p - 4
static uint32_t bstr(uint32_t src, uint32_t bytes) { uint32_t b = hle_va(hle_alloc(bytes + 24)) + 16; MEM32(b - 4) = bytes; if (src) memcpy(hle_ptr(b), hle_ptr(src), bytes); return b; }
// Windows keeps freed BSTRs in a cache, and the game counts on it: GetEnemyCohortData hands out a string it has just freed. So the last 64 stay readable.
// Its SendGameMessage also frees its text argument, which the caller frees too: freeing a string that is still kept here does nothing.
static void bstr_free(uint32_t b) { static uint32_t ring[64]; static unsigned at; if (!b) return; for (int i = 0; i < 64; i++) if (ring[i] == b) return; uint32_t old = ring[at]; ring[at] = b; at = (at + 1) % 64; if (old) hle_free(hle_ptr(old - 16)); }
void port_bstr_free(uint32_t b) { bstr_free(b); }
uint32_t port_bstr_copy(uint32_t b) { return b ? bstr(b, MEM32(b - 4)) : 0; }
uint32_t port_bstr(const char *utf8) { uint32_t cap = (uint32_t)strlen(utf8) + 1, b = bstr(0, 2 * cap); MEM32(b - 4) = 2 * port_put_wide(b, cap, utf8); return b; }

// SAFEARRAYs with one dimension, all the game uses. VT_BSTR (8) or plain 4-byte values; 0x100 marks an array that owns strings
uint32_t port_safearray(int vt, uint32_t n) {
    static const uint8_t SIZE[] = { 0, 0, 2, 4, 4, 8, 8, 8, 4, 4, 4, 2, 16, 4, 0, 0, 1, 1, 2, 4, 8, 8, 4, 4 }; uint32_t each = vt >= 0 && vt < (int)sizeof SIZE ? SIZE[vt] : 0; if (!each) hle_fatal("SafeArray of type %d", vt);
    uint32_t a = hle_va(hle_alloc(24)), d = hle_va(hle_alloc(n * each + 4)); MEM16(a) = 1; MEM16(a + 2) = (uint16_t)(vt == 8 ? 0x100 : 0); MEM32(a + 4) = each; MEM32(a + 8) = 0; MEM32(a + 12) = d; MEM32(a + 16) = n; MEM32(a + 20) = 0; memset(hle_ptr(d), 0, n * each + 4); return a;
}
uint32_t *port_safearray_data(uint32_t a) { return hle_ptr(MEM32(a + 12)); }
void port_safearray_free(uint32_t a) { if (!a) return; if (MEM16(a + 2) & 0x100) for (uint32_t i = 0; i < MEM32(a + 16); i++) bstr_free(port_safearray_data(a)[i]); hle_free(hle_ptr(MEM32(a + 12))); hle_free(hle_ptr(a)); }
static uint32_t sa_at(uint32_t a, uint32_t index) { int64_t i = (int64_t)(int32_t)MEM32(index) - (int32_t)MEM32(a + 20); return i < 0 || i >= MEM32(a + 16) ? 0 : MEM32(a + 12) + (uint32_t)i * MEM32(a + 4); }
static void o_SafeArrayCreateVector(void) { uint32_t a = port_safearray((int)A32(0), A32(2)); MEM32(a + 20) = A32(1); RET(a, 3); }
static void o_SafeArrayDestroy(void) { port_safearray_free(A32(0)); RET(0, 1); }
static void o_SafeArrayGetDim(void) { RET(A32(0) ? MEM16(A32(0)) : 0, 1); }
static void o_SafeArrayGetLBound(void) { if (A32(1) != 1) { RET(0x8002000Bu, 3); return; } MEM32(A32(2)) = MEM32(A32(0) + 20); RET(0, 3); }       // DISP_E_BADINDEX
static void o_SafeArrayGetUBound(void) { if (A32(1) != 1) { RET(0x8002000Bu, 3); return; } MEM32(A32(2)) = MEM32(A32(0) + 20) + MEM32(A32(0) + 16) - 1; RET(0, 3); }
static void o_SafeArrayAccessData(void) { MEM32(A32(0) + 8)++; MEM32(A32(1)) = MEM32(A32(0) + 12); RET(0, 2); }
static void o_SafeArrayUnaccessData(void) { MEM32(A32(0) + 8)--; RET(0, 1); }
static void o_SafeArrayGetElement(void) { uint32_t a = A32(0), e = sa_at(a, A32(1)), o = A32(2); if (!e) { RET(0x8002000Bu, 3); return; } if (MEM16(a + 2) & 0x100) MEM32(o) = port_bstr_copy(MEM32(e)); else memcpy(hle_ptr(o), hle_ptr(e), MEM32(a + 4)); RET(0, 3); }
static void o_SafeArrayPutElement(void) { uint32_t a = A32(0), e = sa_at(a, A32(1)), v = A32(2); if (!e) { RET(0x8002000Bu, 3); return; } if (MEM16(a + 2) & 0x100) { bstr_free(MEM32(e)); MEM32(e) = port_bstr_copy(v); } else memcpy(hle_ptr(e), hle_ptr(v), MEM32(a + 4)); RET(0, 3); }
static void o_SysAllocString(void) { uint32_t s = A32(0); RET(s ? bstr(s, 2 * port_wcslen(s)) : 0, 1); }
static void o_SysAllocStringLen(void) { RET(bstr(A32(0), 2 * A32(1)), 2); }
static void o_SysAllocStringByteLen(void) { RET(bstr(A32(0), A32(1)), 2); }
static void o_SysFreeString(void) { bstr_free(A32(0)); RETV(1); }
static void o_SysStringLen(void) { RET(A32(0) ? MEM32(A32(0) - 4) / 2 : 0, 1); }
static void o_SysStringByteLen(void) { RET(A32(0) ? MEM32(A32(0) - 4) : 0, 1); }
static void o_VariantInit(void) { memset(APTR(0), 0, 16); RETV(1); }
static void guest_release(uint32_t obj) { if (obj) hle_call_guest(MEM32(MEM32(obj) + 8), 1, &obj); }
static void variant_clear(uint32_t v) { uint32_t t = MEM16(v); if (t == 8) bstr_free(MEM32(v + 8)); else if (t == 9 || t == 13) guest_release(MEM32(v + 8)); memset(hle_ptr(v), 0, 16); }
static void o_VariantClear(void) { variant_clear(A32(0)); RET(0, 1); }
static void o_VariantCopy(void) { uint32_t d = A32(0), s = A32(1); if (d != s) { variant_clear(d); memcpy(hle_ptr(d), hle_ptr(s), 16); uint32_t t = MEM16(s), p = MEM32(s + 8); if (t == 8 && p) MEM32(d + 8) = bstr(p, MEM32(p - 4)); else if ((t == 9 || t == 13) && p) hle_call_guest(MEM32(MEM32(p) + 4), 1, &p); } RET(0, 2); }
static void o_GetErrorInfo(void) { if (A32(1)) MEM32(A32(1)) = 0; RET(1, 2); }
static void o_LoadRegTypeLib(void) { RET(0x8002801Du, 5); }                // TYPE_E_LIBNOTREGISTERED

// ---- ole32
static void c_CoTaskMemAlloc(void) { RETP(hle_alloc(A32(0)), 1); }
static void c_CoTaskMemFree(void) { if (A32(0)) hle_free(APTR(0)); RETV(1); }
static void c_CoInitializeSecurity(void) { RET(0, 9); }
static void c_CoSetProxyBlanket(void) { RET(0, 8); }
static void c_CLSIDFromProgID(void) { char b[200]; port_log("CLSIDFromProgID(%s): not registered", port_utf8(A32(0), b, sizeof b)); memset(APTR(1), 0, 16); RET(0x800401F3u, 2); }
static void c_CoGetClassObject(void) { char g[40]; hle_guid_string(APTR(0), g); port_log("CoGetClassObject(%s): not registered", g); if (A32(4)) MEM32(A32(4)) = 0; RET(0x80040154u, 5); }

// ---- user32 and friends
static void rect(uint32_t p, int l, int t, int r, int b) { MEM32(p) = l, MEM32(p + 4) = t, MEM32(p + 8) = r, MEM32(p + 12) = b; }
static void u_MonitorFromWindow(void) { RET(0x10001, 2); }
static void u_MonitorFromRect(void) { RET(0x10001, 2); }
static void monitor(int wide) {
    uint32_t m = A32(1), size = MEM32(m); rect(m + 4, 0, 0, port_screen_w, port_screen_h); rect(m + 20, 0, 0, port_screen_w, port_screen_h); MEM32(m + 36) = 1;
    if (size > 40) { if (wide) port_put_wide(m + 40, 32, "\\\\.\\DISPLAY1"); else strcpy(hle_ptr(m + 40), "\\\\.\\DISPLAY1"); }
    RET(1, 2);
}
static void u_GetMonitorInfoA(void) { monitor(0); }
static void u_GetMonitorInfoW(void) { monitor(1); }
static void display_mode(int wide) {                                      // (device, mode, &DEVMODE)
    static const int M[][2] = { { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1280, 800 }, { 1280, 1024 }, { 1440, 900 }, { 1600, 900 }, { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 } };
    int i = (int)A32(1), n = 0, w = 0, h = 0;
    if (i < 0) w = port_screen_w, h = port_screen_h;
    else { for (size_t k = 0; k < sizeof M / sizeof *M; k++) if (M[k][0] <= port_screen_w && M[k][1] <= port_screen_h && n++ == i) w = M[k][0], h = M[k][1]; if (!w && n == i) w = port_screen_w, h = port_screen_h; if (!w) RET(0, 3); }

    uint32_t tail = A32(2) + (wide ? 168 : 104);                  // dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency
    MEM32(A32(2) + (wide ? 72 : 40)) = 0x5C0000; MEM32(tail) = 32, MEM32(tail + 4) = w, MEM32(tail + 8) = h, MEM32(tail + 12) = 0, MEM32(tail + 16) = 60;
    RET(1, 3);
}
static void u_EnumDisplaySettingsA(void) { display_mode(0); }
static void u_EnumDisplaySettingsW(void) { display_mode(1); }
static void u_ChangeDisplaySettingsA(void) { RET(0, 2); }
static void u_GetWindowPlacement(void) { uint32_t p = A32(1); int l, t, r, b; hle_window_screen_rect(A32(0), &l, &t, &r, &b); memset(hle_ptr(p), 0, 44); MEM32(p) = 44; MEM32(p + 8) = 1; rect(p + 28, l, t, r, b); RET(1, 2); }
static void u_SetWindowPlacement(void) { RET(1, 2); }
static void u_IsIconic(void) { RET(0, 1); }
static void u_IsZoomed(void) { RET(0, 1); }
static void u_IsChild(void) { uint32_t h = A32(1), r = 0; while ((h = hle_window_parent(h))) if (h == A32(0)) r = 1; RET(r, 2); }
static void u_SystemParametersInfoA(void) {                               // (action, param, ptr, winini)
    uint32_t a = A32(0), p = A32(2), r = 1;
    if (a == 0x30 && p) rect(p, 0, 0, port_screen_w, port_screen_h);      // SPI_GETWORKAREA
    else if (a == 0x68 && p) MEM32(p) = 3;                                // wheel scroll lines
    else if (a == 3 && p) MEM32(p) = 0, MEM32(p + 4) = 0, MEM32(p + 8) = 0;
    else if ((a == 0x10 || a == 0x0E || a == 0x32 || a == 0x34 || a == 0x3A) && p) { if (a == 0x32 || a == 0x34 || a == 0x3A) memset(hle_ptr(p + 4), 0, MEM32(p) - 4); else MEM32(p) = 0; }   // screen saver, sticky keys...
    else if (port_trace("user")) port_log("SystemParametersInfo(%X) ignored", a);
    RET(r, 4);
}
static void u_TrackMouseEvent(void) { RET(1, 1); }
static void u_GetWindowThreadProcessId(void) { if (A32(1)) MEM32(A32(1)) = 0x1000; RET(hle_thread_id(), 2); }
static void u_AttachThreadInput(void) { RET(1, 3); }
static void u_EnumWindows(void) { RET(1, 2); }
static void u_CharNextA(void) { uint32_t p = A32(0); RET(MEM8(p) ? p + 1 : p, 1); }
static struct { uint32_t h, v[12]; } cls[64];                             // class longs, by window
static uint32_t *cls_slot(uint32_t h, int idx) { int k = idx < 0 ? (-idx / 2) % 12 : 0; for (int i = 0; i < 64; i++) { if (!cls[i].h) cls[i].h = h; if (cls[i].h == h) return &cls[i].v[k]; } return &cls[0].v[k]; }
static void u_GetClassLongA(void) { RET(*cls_slot(A32(0), (int)A32(1)), 2); }
static void u_SetClassLongA(void) { uint32_t *s = cls_slot(A32(0), (int)A32(1)), o = *s; *s = A32(2); RET(o, 3); }
static void u_UnregisterClassA(void) { RET(1, 2); }
static void u_IsClipboardFormatAvailable(void) { RET(0, 1); }
static void u_GetMessagePos(void) { int x, y; hle_input_position(&x, &y); RET((uint32_t)(x & 0xFFFF) | (uint32_t)y << 16, 0); }
static void u_DestroyIcon(void) { RET(1, 1); }
static void u_DestroyAcceleratorTable(void) { RET(1, 1); }

// ---- kernel32
static void k_GetFileAttributesExA(void) {                                // (name, level, &WIN32_FILE_ATTRIBUTE_DATA): the first 36 bytes of a find
    uint32_t m = hle_scratch_mark(), b = hle_scratch(400), d = A32(2), a[2] = { A32(0), b };
    for (int i = 1; i >= 0; i--) PUSH32(g_esp, a[i]); PUSH32(g_esp, RECOMP_RETADDR); port_call("FindFirstFileA");
    uint32_t h = g_eax; if (h != 0xFFFFFFFFu) { memcpy(hle_ptr(d), hle_ptr(b), 36); PUSH32(g_esp, h); PUSH32(g_esp, RECOMP_RETADDR); port_call("FindClose"); } else hle_set_last_error(2);
    hle_scratch_release(m); RET(h != 0xFFFFFFFFu, 3);
}
static void k_IsDebuggerPresent(void) { RET(0, 0); }
static void k_DisableThreadLibraryCalls(void) { RET(1, 1); }
static void k_GetFileSizeEx(void) { uint32_t p = A32(1); PUSH32(g_esp, p + 4); PUSH32(g_esp, MEM32(g_esp + 8)); PUSH32(g_esp, RECOMP_RETADDR); port_call("GetFileSize"); MEM32(p) = g_eax; RET(g_eax != 0xFFFFFFFFu, 2); }
static void k_GetConsoleCP(void) { RET(437, 0); }
static void k_FlushViewOfFile(void) { RET(1, 2); }
static void k_GetShortPathNameA(void) { uint32_t n = (uint32_t)strlen(ASTR(0)); if (A32(1) && n < A32(2)) memmove(APTR(1), APTR(0), n + 1); else n++; RET(n, 3); }
static void k_OpenThread(void) { static int me; RET(hle_handle_alloc(HLE_H_OTHER, &me), 3); }
static void k_SuspendThread(void) { RET(0, 1); }
static void k_TerminateThread(void) { port_log("TerminateThread(%08X) ignored", A32(0)); RET(1, 2); }
static void k_InitCSAndSpin(void) { PUSH32(g_esp, A32(0)); PUSH32(g_esp, RECOMP_RETADDR); port_call("InitializeCriticalSection"); RET(1, 2); }
static void k_IsDBCSLeadByte(void) { RET(0, 1); }

static void h_ShellExecuteExW(void) { char f[600], a[600]; uint32_t p = A32(0); port_log("ShellExecuteEx(%s %s): refused", port_utf8(MEM32(p + 16), f, sizeof f), port_utf8(MEM32(p + 20), a, sizeof a) ? a : ""); MEM32(p + 32) = 2; MEM32(p + 56) = 0; hle_set_last_error(2); RET(0, 1); }
static void h_GetProfileStringA(void) { const char *d = A32(2) ? ASTR(2) : ""; uint32_t n = A32(4), z = (uint32_t)strlen(d); if (!n) RET(0, 5); if (z >= n) z = n - 1; memcpy(APTR(3), d, z); MEM8(A32(3) + z) = 0; RET(z, 5); }   // win.ini has nothing for us
static void h_ExpandEnvironmentStringsA(void) { const char *s = ASTR(0); uint32_t n = (uint32_t)strlen(s) + 1; if (n <= A32(2)) strcpy(ASTR(1), s); RET(n, 3); }
static void h_none0(void) { RET(0, 0); } static void h_nodrv1(void) { RET(6, 1); } static void h_nodrv2(void) { RET(6, 2); } static void h_nodrv3(void) { RET(6, 3); } static void h_nodrv5(void) { RET(6, 5); }      // no MIDI or CD mixer here: MMSYSERR_NODRIVER
static void h_GetIconInfo(void) { hle_set_last_error(1402); RET(0, 2); }    // no cursor here has a picture: the game draws its own
static void h_ShellExecuteW(void) { char f[600]; port_log("ShellExecute(%s): refused", port_utf8(A32(2), f, sizeof f)); RET(2, 6); }

// ---- the network: there is none. The wrapper's activation code names these; the game itself has an online mode.
static void n_fail0(void) { RET(0, 0); }
static void n_WSAStartup(void) { RET(10091, 2); }                         // WSASYSNOTREADY
static void n_WSACleanup(void) { RET(0xFFFFFFFFu, 0); }
static void n_InternetOpenA(void) { RET(0, 5); }
static void n_Netbios(void) { RET(0x23, 1); }
static void a_RegEnumValueA(void) { RET(259, 8); }                        // ERROR_NO_MORE_ITEMS

// What a PC of 2006 says: MMX, SSE, time stamp counter, SSE2 (and compare-exchange), but no 3DNow!, which isn't translated. D3DX picks its maths by this
static void k_IsProcessorFeaturePresent(void) { uint32_t f = A32(0); RET(f == 2 || f == 3 || f == 6 || f == 8 || f == 10, 1); }

#define E(n, f) { n, f }
#define AW(n) { #n "A", s_##n##A }, { #n "W", s_##n##W }
const win32hle_shim port_misc[] = {
    E("RaiseException", k_RaiseException), E("IsProcessorFeaturePresent", k_IsProcessorFeaturePresent),
    AW(PathFindFileName), AW(PathFindExtension), AW(PathRemoveExtension), AW(PathAddExtension), AW(PathRenameExtension), AW(PathFileExists), AW(PathIsDirectory), AW(PathIsFileSpec),
    AW(PathIsRelative), AW(PathRemoveFileSpec), AW(PathStripToRoot), AW(PathCombine),
    E("SysAllocString", o_SysAllocString), E("SysAllocStringLen", o_SysAllocStringLen), E("SysAllocStringByteLen", o_SysAllocStringByteLen), E("SysFreeString", o_SysFreeString), E("SysStringLen", o_SysStringLen),
    E("SysStringByteLen", o_SysStringByteLen), E("VariantInit", o_VariantInit), E("VariantClear", o_VariantClear), E("VariantCopy", o_VariantCopy), E("GetErrorInfo", o_GetErrorInfo),
    E("SafeArrayCreateVector", o_SafeArrayCreateVector), E("SafeArrayDestroy", o_SafeArrayDestroy), E("SafeArrayGetDim", o_SafeArrayGetDim), E("SafeArrayGetLBound", o_SafeArrayGetLBound), E("SafeArrayGetUBound", o_SafeArrayGetUBound),
    E("SafeArrayAccessData", o_SafeArrayAccessData), E("SafeArrayUnaccessData", o_SafeArrayUnaccessData), E("SafeArrayGetElement", o_SafeArrayGetElement), E("SafeArrayPutElement", o_SafeArrayPutElement), E("LoadRegTypeLib", o_LoadRegTypeLib),
    E("CoTaskMemAlloc", c_CoTaskMemAlloc), E("CoTaskMemFree", c_CoTaskMemFree), E("CoInitializeSecurity", c_CoInitializeSecurity), E("CoSetProxyBlanket", c_CoSetProxyBlanket), E("CLSIDFromProgID", c_CLSIDFromProgID), E("CoGetClassObject", c_CoGetClassObject),
    E("MonitorFromWindow", u_MonitorFromWindow), E("MonitorFromRect", u_MonitorFromRect), E("GetMonitorInfoA", u_GetMonitorInfoA), E("GetMonitorInfoW", u_GetMonitorInfoW), E("EnumDisplaySettingsA", u_EnumDisplaySettingsA), E("EnumDisplaySettingsW", u_EnumDisplaySettingsW),
    E("ChangeDisplaySettingsA", u_ChangeDisplaySettingsA), E("GetWindowPlacement", u_GetWindowPlacement), E("SetWindowPlacement", u_SetWindowPlacement), E("IsIconic", u_IsIconic), E("IsZoomed", u_IsZoomed), E("IsChild", u_IsChild),
    E("SystemParametersInfoA", u_SystemParametersInfoA), E("TrackMouseEvent", u_TrackMouseEvent), E("GetWindowThreadProcessId", u_GetWindowThreadProcessId), E("AttachThreadInput", u_AttachThreadInput), E("EnumWindows", u_EnumWindows), E("CharNextA", u_CharNextA),
    E("GetClassLongA", u_GetClassLongA), E("SetClassLongA", u_SetClassLongA), E("UnregisterClassA", u_UnregisterClassA), E("IsClipboardFormatAvailable", u_IsClipboardFormatAvailable), E("GetMessagePos", u_GetMessagePos), E("DestroyIcon", u_DestroyIcon), E("DestroyAcceleratorTable", u_DestroyAcceleratorTable),
    E("GetFileAttributesExA", k_GetFileAttributesExA), E("IsDebuggerPresent", k_IsDebuggerPresent), E("DisableThreadLibraryCalls", k_DisableThreadLibraryCalls), E("GetFileSizeEx", k_GetFileSizeEx), E("GetConsoleCP", k_GetConsoleCP), E("GetConsoleOutputCP", k_GetConsoleCP),
    E("FlushViewOfFile", k_FlushViewOfFile), E("GetShortPathNameA", k_GetShortPathNameA), E("IsDBCSLeadByte", k_IsDBCSLeadByte),
    E("OpenThread", k_OpenThread), E("SuspendThread", k_SuspendThread), E("TerminateThread", k_TerminateThread), E("InitializeCriticalSectionAndSpinCount", k_InitCSAndSpin),
    E("GetIconInfo", h_GetIconInfo), E("GetProfileStringA", h_GetProfileStringA), E("ExpandEnvironmentStringsA", h_ExpandEnvironmentStringsA), E("auxGetNumDevs", h_none0), E("auxGetDevCapsA", h_nodrv3), E("auxSetVolume", h_nodrv2), E("auxGetVolume", h_nodrv2),
    E("midiOutOpen", h_nodrv5), E("midiOutClose", h_nodrv1), E("midiOutReset", h_nodrv1), E("midiOutShortMsg", h_nodrv2), E("midiOutLongMsg", h_nodrv3), E("midiOutPrepareHeader", h_nodrv3), E("midiOutUnprepareHeader", h_nodrv3), E("ShellExecuteExW", h_ShellExecuteExW), E("ShellExecuteW", h_ShellExecuteW),
    E("WSAStartup", n_WSAStartup), E("WSACleanup", n_WSACleanup), E("InternetOpenA", n_InternetOpenA), E("Netbios", n_Netbios), E("RegEnumValueA", a_RegEnumValueA),
    { 0, 0 } };
