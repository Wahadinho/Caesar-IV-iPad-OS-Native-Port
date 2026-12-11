// DirectInput 8 answers the runtime's dinput.c lacks: what each axis, button and key is called (wide strings), and
// how far one wheel notch goes. Registered first, so the device's vtable picks these over the runtime's.
#include "port.h"
uint32_t hle_resolve_nth(const char *name, int nth);
#define KIND(o) (*(int *)hle_ptr(MEM32((o) + 8)))           // the runtime's device: 1 mouse, 2 keyboard
static const char *KEY[256] = { [1] = "Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "Backspace", "Tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "[", "]", "Enter", "Ctrl", "A", "S", "D", "F", "G", "H", "J", "K", "L", ";", "'", "`",
    "Shift", "\\", "Z", "X", "C", "V", "B", "N", "M", ",", ".", "/", "Right Shift", "Num *", "Alt", "Space", "Caps Lock", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "Pause", "Scroll Lock", "Num 7", "Num 8", "Num 9", "Num -", "Num 4", "Num 5", "Num 6", "Num +", "Num 1", "Num 2", "Num 3", "Num 0", "Num Del",
    [0x57] = "F11", "F12", [0x9C] = "Num Enter", "Right Ctrl", [0xB5] = "Num /", [0xB7] = "Prnt Scrn", "Right Alt", [0xC5] = "Num Lock", [0xC7] = "Home", "Up", "Page Up", [0xCB] = "Left", [0xCD] = "Right", [0xCF] = "End", "Down", "Page Down", "Insert", "Delete", [0xDB] = "Left Windows", "Right Windows", "Application" };
static void o_GetObjectInfo(void) {                        // (this, DIDEVICEOBJECTINSTANCEW *, object, how)
    static const char *MOUSE[] = { "X-axis", "Y-axis", "Wheel", "Button 0", "Button 1", "Button 2" };
    uint32_t p = A32(1), o = A32(2), how = A32(3), type = 0, size = MEM32(p); const char *n = NULL;
    if (how == 2) o = KIND(A32(0)) == 1 ? ((o & 3) ? (o >> 8 & 0xFFFF) * 4 : 12 + (o >> 8 & 0xFFFF)) : o >> 8 & 0xFFFF;
    if (KIND(A32(0)) == 1) { int i = o < 12 ? (o % 4 ? -1 : (int)o / 4) : o < 15 ? (int)o - 9 : -1; if (i >= 0) n = MOUSE[i], type = i < 3 ? 1 | (uint32_t)i << 8 : 4 | (uint32_t)(i - 3) << 8; }      // DIDFT_RELAXIS, DIDFT_PSHBUTTON
    else if (o < 256 && KEY[o]) n = KEY[o], type = 4 | o << 8;
    if (!n) RET(0x80070002u, 4);
    memset(hle_ptr(p + 4), 0, size - 4); static const uint8_t G[16] = { 0xE0, 0x02, 0x6D, 0xA3, 0xF3, 0xC9, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0, 0 };   // GUID_XAxis and on
    memcpy(hle_ptr(p + 4), G, 16); MEM8(p + 4) = (uint8_t)(KIND(A32(0)) == 2 ? 0xF1 - 0 : o < 12 ? 0xE0 + o / 4 : 0xF0); if (KIND(A32(0)) == 2) memcpy(hle_ptr(p + 4), (const uint8_t[16]){ 0x60, 0x83, 0x72, 0x55, 0x3C, 0xD3, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0, 0 }, 16);
    MEM32(p + 20) = o, MEM32(p + 24) = type; port_put_wide(p + 32, 260, n); RET(0, 4);
}
static void o_GetProperty(void) {                          // (this, id, DIPROPHEADER *): a wheel notch is 120, as Windows reports
    if (A32(1) == 3) { MEM32(A32(2) + 16) = KIND(A32(0)) == 1 && MEM32(A32(2) + 8) == 8 ? 120 : 1; RET(0, 3); }
    recomp_lookup_import(hle_resolve_nth(g_cur_import, 1))();
}
const win32hle_shim port_dinput[] = { { "IDirectInputDeviceA::GetObjectInfo", o_GetObjectInfo }, { "IDirectInputDeviceA::GetProperty", o_GetProperty }, { 0, 0 } };
