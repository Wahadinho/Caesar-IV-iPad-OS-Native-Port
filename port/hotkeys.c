// Hotkeys, step 0 of docs/hotkeys-plan.md: TRACE=hotkeys only watches. It names each of the game's own key bindings
// that fires and each control pressed with the mouse, and reads the "Mac Key" lines of CaesarIV.ini through the game's
// settings store. It changes nothing: without the trace no hook is installed.
#include <pthread.h>
#include "port.h"
extern uint32_t port_frames;

enum {                                         // the game's own
    HOTKEY_CHECK_SLOT = 0x99DE64, HOTKEY_CHECK = 0x5AAF40,    // UIHotKey: slot 2 of its table, "the key is down as bound" (ecx = the hotkey)
    HK_KEY = 0x08, HK_MODS = 0x0C,                            // in a UIHotKey: the key, up to three modifier keys,
    HK_FIRE = 0x18, HK_PRESS = 0x1C, HK_RELEASE = 0x20, HK_HOLD = 0x24, HK_ARG = 0x28,   // what it does and when,
    HK_MASK = 0x2C, HK_ON = 0x34,                             // the modifiers as a mask (1 Shift, 2 Control, 4 Alt), on or off
    KEYBOARD = 0xB96F10, KB_KEYS = 0x10, KB_COUNT = 0x20,     // ISKeyboard: a key object for each DirectInput code
    LAYOUT = 0xD1D330,                                        // "Starting Keyboard Layout": which of the city's key layers are on
    STORE = 0x4988C0, GET_TEXT = 0x562EE0,                    // the settings store: (name, &text) -> found
    MAKE_TEXT = 0x401520, TEXTS = 0x557000,                   // a text object from a wide string and the game's text manager
    MANAGER = 0xD1B334, MGR_FORMS = 0x40, MGR_CITY = 0xC8,    // EEUIManager: its open forms, the front one last; the city's form
    FORM_NUMBER = 0x16C, FORM_HELD = 0x100,                   // a form's number; the control holding the mouse since a left press on it
    CTRL_ID = 0x4C, CTRL_KEY = 0x58,                          // a control's number in its form, and its key in dbuicontrols.dat
};

static const char *const DIK_NAME[256] = {
    [0x01] = "Escape", [0x02] = "1", [0x03] = "2", [0x04] = "3", [0x05] = "4", [0x06] = "5", [0x07] = "6", [0x08] = "7", [0x09] = "8",
    [0x0A] = "9", [0x0B] = "0", [0x0C] = "-", [0x0D] = "=", [0x0E] = "Backspace", [0x0F] = "Tab", [0x10] = "Q", [0x11] = "W",
    [0x12] = "E", [0x13] = "R", [0x14] = "T", [0x15] = "Y", [0x16] = "U", [0x17] = "I", [0x18] = "O", [0x19] = "P", [0x1A] = "[",
    [0x1B] = "]", [0x1C] = "Return", [0x1D] = "Left Control", [0x1E] = "A", [0x1F] = "S", [0x20] = "D", [0x21] = "F", [0x22] = "G",
    [0x23] = "H", [0x24] = "J", [0x25] = "K", [0x26] = "L", [0x27] = ";", [0x28] = "'", [0x29] = "`", [0x2A] = "Left Shift",
    [0x2B] = "\\", [0x2C] = "Z", [0x2D] = "X", [0x2E] = "C", [0x2F] = "V", [0x30] = "B", [0x31] = "N", [0x32] = "M", [0x33] = ",",
    [0x34] = ".", [0x35] = "/", [0x36] = "Right Shift", [0x37] = "Keypad *", [0x38] = "Left Alt", [0x39] = "Space", [0x3A] = "Caps Lock",
    [0x3B] = "F1", [0x3C] = "F2", [0x3D] = "F3", [0x3E] = "F4", [0x3F] = "F5", [0x40] = "F6", [0x41] = "F7", [0x42] = "F8",
    [0x43] = "F9", [0x44] = "F10", [0x45] = "Num Lock", [0x46] = "Scroll Lock", [0x47] = "Keypad 7", [0x48] = "Keypad 8",
    [0x49] = "Keypad 9", [0x4A] = "Keypad -", [0x4B] = "Keypad 4", [0x4C] = "Keypad 5", [0x4D] = "Keypad 6", [0x4E] = "Keypad +",
    [0x4F] = "Keypad 1", [0x50] = "Keypad 2", [0x51] = "Keypad 3", [0x52] = "Keypad 0", [0x53] = "Keypad .", [0x57] = "F11",
    [0x58] = "F12", [0x9C] = "Keypad Enter", [0x9D] = "Right Control", [0xB5] = "Keypad /", [0xB7] = "Print Screen",
    [0xB8] = "Right Alt", [0xC5] = "Pause", [0xC7] = "Home", [0xC8] = "Up", [0xC9] = "Page Up", [0xCB] = "Left", [0xCD] = "Right",
    [0xCF] = "End", [0xD0] = "Down", [0xD1] = "Page Down", [0xD2] = "Insert", [0xD3] = "Delete",
    [0xE0] = "Control", [0xE1] = "Shift", [0xE2] = "Alt",       // the game's own codes for either of a pair
};

static int dik_of(uint32_t key) {              // the DirectInput code the keyboard keeps this key object at, or -1
    uint32_t kb = MEM32(KEYBOARD); if (!kb || !key) return -1;
    uint32_t keys = MEM32(kb + KB_KEYS), n = MEM32(kb + KB_COUNT);
    for (uint32_t i = 0; i < n && i < 256; i++) if (MEM32(keys + 4 * i) == key) return (int)i;
    return -1;
}
static const char *key_name(uint32_t key, char *buf, size_t n) {
    int d = dik_of(key);
    if (d >= 0 && DIK_NAME[d]) return DIK_NAME[d];
    snprintf(buf, n, d >= 0 ? "DIK %02X" : "key %08X", d >= 0 ? (uint32_t)d : key); return buf;
}
static const char *class_of(uint32_t obj, char *buf, size_t n) {     // the C++ class name its run-time type information gives
    if (!obj) return "-";
    uint32_t vt = MEM32(obj), col = vt ? MEM32(vt - 4) : 0, td = col ? MEM32(col + 12) : 0;
    const char *s = td ? (const char *)hle_ptr(td + 8) : NULL;
    if (!s || strncmp(s, ".?AV", 4)) { snprintf(buf, n, "%08X", vt); return buf; }
    snprintf(buf, n, "%s", s + 4); char *at = strstr(buf, "@@"); if (at) *at = 0;
    return buf;
}

// ---- the names of the game's controls, from Data/db/dbuicontrols.dat: a count, then for each a record of 0x210 bytes
// (its name first) and seven strings, wide (hash, 0x80000001, length, UTF-16) or narrow (0xA0000001, length, bytes)
static struct control { uint32_t key; char name[100]; } *controls; static size_t n_controls;
static void read_controls(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { port_log("hotkeys: no %s", path); return; }
    fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); uint8_t *d = malloc((size_t)size);
    if (fread(d, 1, (size_t)size, f) != (size_t)size) size = 0; fclose(f);
    #define U32(at) ((uint32_t)d[at] | (uint32_t)d[(at) + 1] << 8 | (uint32_t)d[(at) + 2] << 16 | (uint32_t)d[(at) + 3] << 24)
    size_t p = 4, n = size >= 4 ? U32(0) : 0; controls = calloc(n ? n : 1, sizeof *controls);
    for (n_controls = 0; n_controls < n && p + 0x210 <= (size_t)size; n_controls++) {
        struct control *c = &controls[n_controls]; c->key = U32(p + 0x14C);
        memcpy(c->name, d + p, sizeof c->name - 1); p += 0x210;
        for (const char *k = "WWNWWWN"; *k; k++) {
            int wide = *k == 'W'; size_t head = wide ? 12 : 8;
            if (p + head > (size_t)size || U32(p + (wide ? 4 : 0)) != (wide ? 0x80000001u : 0xA0000001u)) { port_log("hotkeys: %s not as expected at %zx", path, p); n = 0; break; }
            p += head + U32(p + head - 4) * (wide ? 2 : 1);
        }
    }
    #undef U32
    free(d);
}
static const char *control_name(uint32_t key) {
    for (size_t i = 0; i < n_controls; i++) if (controls[i].key == key) return controls[i].name;
    return "?";
}

static void check(void) {                      // the game's own check, on the same stack frame; then say what fired
    uint32_t hk = g_ecx;
    recomp_lookup(HOTKEY_CHECK)();
    if (!(g_eax & 0xFF)) return;
    static uint32_t last, last_frame;          // a key held down fires each frame: say it once
    int again = hk == last && port_frames - last_frame <= 2; last = hk, last_frame = port_frames;
    if (again) return;
    char k[32], m[3][32], a[4][96]; const char *mods[3];
    for (int i = 0; i < 3; i++) mods[i] = MEM32(hk + HK_MODS + 4 * i) ? key_name(MEM32(hk + HK_MODS + 4 * i), m[i], sizeof m[i]) : NULL;
    port_log("hotkeys: frame %u, %s%s%s%s%s%s%s (mask %u): press %s, hold %s, release %s, fire %s, argument %08X", port_frames,
             mods[0] ? mods[0] : "", mods[0] ? "-" : "", mods[1] ? mods[1] : "", mods[1] ? "-" : "", mods[2] ? mods[2] : "", mods[2] ? "-" : "",
             key_name(MEM32(hk + HK_KEY), k, sizeof k), MEM32(hk + HK_MASK),
             class_of(MEM32(hk + HK_PRESS), a[0], sizeof a[0]), class_of(MEM32(hk + HK_HOLD), a[1], sizeof a[1]),
             class_of(MEM32(hk + HK_RELEASE), a[2], sizeof a[2]), class_of(MEM32(hk + HK_FIRE), a[3], sizeof a[3]), MEM32(hk + HK_ARG));
}

// ---- the settings store, as text: the game keeps every line of CaesarIV.ini there, its own and any other, and writes them all back
static void let_go(uint32_t text) {           // one reference fewer to a text object's characters
    uint32_t head = text - 16; MEM32(text - 4) -= 1;
    if ((int32_t)MEM32(text - 4) <= 0) { uint32_t mgr = MEM32(head); port_call_this(MEM32(MEM32(mgr) + 4), mgr, 1, &head); }
}
int port_store_text(const char *name, char *out, size_t n) {     // 1 and the value if CaesarIV.ini has the line; on the game's thread
    uint32_t mgr = port_call_this(TEXTS, 0, 0, NULL);
    uint32_t box = hle_va(hle_alloc(8)), wide = hle_va(hle_alloc(2 * (uint32_t)strlen(name) + 2));
    port_put_wide(wide, (uint32_t)strlen(name) + 1, name);
    port_call_this(MAKE_TEXT, box, 2, (uint32_t[]){ wide, mgr });
    MEM32(box + 4) = port_call_this(MEM32(MEM32(mgr) + 12), mgr, 0, NULL) + 16;    // an empty text for the value
    int found = (port_call_this(GET_TEXT, port_call_this(STORE, 0, 0, NULL), 2, (uint32_t[]){ box, box + 4 }) & 0xFF) != 0;
    if (found) port_utf8(MEM32(box + 4), out, n); else if (n) *out = 0;
    let_go(MEM32(box + 4)); let_go(MEM32(box));
    hle_free(hle_ptr(wide)); hle_free(hle_ptr(box));
    return found;
}

static void settings(void) {                   // what the settings hold, once the game has them
    char v[200];
    port_log("hotkeys: \"Starting Keyboard Layout\" now %u (0: the city's layer 0 keys, 1: layer 1, 2: both)", MEM32(LAYOUT));
    static const char *const LINES[] = { "Mac Keys", "Mac Key PauseGame", "Mac Key NoSuchAction" };
    for (size_t i = 0; i < sizeof LINES / sizeof *LINES; i++)
        if (port_store_text(LINES[i], v, sizeof v)) port_log("hotkeys: CaesarIV.ini \"%s\" = \"%s\"", LINES[i], v);
        else port_log("hotkeys: CaesarIV.ini has no \"%s\"", LINES[i]);
}
void port_hotkeys_frame(void) {                // from main.m's pump, each frame
    if (!port_trace("hotkeys") || !pthread_main_np()) return;
    static int read; if (!read && MEM32(0xD1CECC) && MEM32(0xD1CEF0)) read = 1, settings();
    uint32_t mgr = MEM32(MANAGER); if (!mgr) return;
    uint32_t first = MEM32(mgr + MGR_FORMS), end = MEM32(mgr + MGR_FORMS + 4), front = end > first ? MEM32(end - 4) : 0;
    static uint32_t was_front, was_held; char a[96], b[96];
    if (front != was_front) {                  // a dialog or panel form in front of the city takes the keys and clicks
        was_front = front;
        if (front) port_log("hotkeys: frame %u, front form %u (%s)%s", port_frames, MEM32(front + FORM_NUMBER), class_of(front, a, sizeof a), front == MEM32(mgr + MGR_CITY) ? ", the city" : "");
    }
    uint32_t held = front ? MEM32(front + FORM_HELD) : 0;
    if (held != was_held && (was_held = held))
        port_log("hotkeys: frame %u, pressed in form %u (%s): control %u, key %u \"%s\" (%s)", port_frames, MEM32(front + FORM_NUMBER), class_of(front, b, sizeof b),
                 MEM32(held + CTRL_ID), MEM32(held + CTRL_KEY), control_name(MEM32(held + CTRL_KEY)), class_of(held, a, sizeof a));
}

const win32hle_shim port_hotkeys[] = { { "Hotkeys::Check", check }, { 0, 0 } };
void port_hotkeys_init(void) {                 // after the game is loaded
    if (!port_trace("hotkeys")) return;
    read_controls("original/game/Data/db/dbuicontrols.dat"); port_log("hotkeys: %zu control names", n_controls);
    if (MEM32(HOTKEY_CHECK_SLOT) != HOTKEY_CHECK) { port_log("hotkeys: not the game's version we know"); return; }
    MEM32(HOTKEY_CHECK_SLOT) = hle_resolve("Hotkeys::Check");
}
