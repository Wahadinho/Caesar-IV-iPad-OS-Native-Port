// Hotkeys (docs/hotkeys-plan.md). The map: CaesarIV.ini, through the game's own settings store, holds a "Mac Key <action>"
// line for each action whose keys differ from the defaults ("Mac Key PauseGame" = "K, Pause"; empty for none). "Mac Keys" 0
// leaves the game's key table as shipped; HOTKEYS=0 or 1 overrules it. Step 1: the actions, the map, and the game's own
// table rewritten from it. The defaults are the game's keys, less Delete and Shift-Delete, which remove soldiers without
// asking, plus - and = for slower and faster. Step 2: the dispatcher, for keys the table doesn't run: pressing the game's
// own controls (the speed buttons are 11/400 to 11/403), and turning and tilting the view while Q, E, R or F is held.
// Step 3: the build tools, build menus and buildings, unbound by default. A building whose panel is closed gets the panel's
// button pressed first (read from dbuicontrolevents.dat), then its own at the next input step. Step 4: the overlays (the
// menu on O), the advisors, the game's other screens and the options' Save and Load; a control on the options or the
// advisors gets the city's button for that screen pressed first. Presses with another screen in front run from the pump.
// Step 6: the Game menu (gamemenu.m) runs nine of the actions, whether or not they have a key, and shows their keys. Its
// Command shortcuts are lines of their own, "Mac Menu <action>" = "Command-S", since an action's two keys may both be taken.
// TRACE=hotkeys also names each of the game's bindings that fires, each control pressed, and what the dispatcher does.
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include "port.h"
extern uint32_t port_frames; extern char port_root[];

enum {                                         // the game's own
    HOTKEY_CHECK_SLOT = 0x99DE64, HOTKEY_CHECK = 0x5AAF40,    // UIHotKey: slot 2 of its table, "the key is down as bound" (ecx = the hotkey)
    HK_KEY = 0x08, HK_MODS = 0x0C,                            // in a UIHotKey: the key, up to three modifier keys,
    HK_FIRE = 0x18, HK_PRESS = 0x1C, HK_RELEASE = 0x20, HK_HOLD = 0x24, HK_ARG = 0x28,   // what it does and when,
    ACT_SLOT = 0x24,                                          // what it does: an object, whose slot 9 (argument, hotkey) does it
    HK_MASK = 0x2C, HK_ON = 0x34,                             // the modifiers as a mask (1 Shift, 2 Control, 4 Alt), on or off
    SET_KEY = 0x5AB200, SET_MOD = 0x5AAEE0,                   // a UIHotKey's key (DirectInput code); its modifier (code, slot 0 to 2). Both count its keys again
    FACTORY = 0x846AA0,                                       // an action's name -> its four objects (press, hold, release, fire), as the table's loader makes them
    ADD_HOTKEY = 0x5827F0,                                    // UIForm: key, three modifiers (0x7FFF none), the four objects, layer, held -> a new binding, sorted in
    SORT = 0x580840, SORT_ORDER = 0x99DE6C,                   // (begin, end, order): sorts bindings as AddHotKey leaves them
    FORM_LAYERS = 0x1C, FORM_ALL = 0x2C,                      // in a UIForm: its key layers (16 bytes each, bindings from +4 to +8), and all its bindings (begin, end)
    FORM_OF = 0x5863C0,                                       // EEUIManager: a form by its number, or 0
    KEYBOARD = 0xB96F10, KB_KEYS = 0x10, KB_COUNT = 0x20,     // ISKeyboard: a key object for each DirectInput code
    LAYOUT = 0xD1D330,                                        // "Starting Keyboard Layout": which of the city's key layers are on
    STORE = 0x4988C0, GET_TEXT = 0x562EE0, SET_TEXT = 0x5631F0, SAVE = 0x562B60,     // the settings store: (&name, &text); Save writes CaesarIV.ini
    MAKE_TEXT = 0x401520, MAKE_NARROW = 0x4014A0, TEXTS = 0x557000,   // a text object from a wide or a narrow string and the game's text manager
    MANAGER = 0xD1B334, MGR_FORMS = 0x40, MGR_CITY = 0xC8,    // EEUIManager: its open forms, the front one last; the city's form
    FORM_NUMBER = 0x16C, FORM_HELD = 0x100,                   // a form's number; the control holding the mouse since a left press on it
    CTRL_ID = 0x4C, CTRL_KEY = 0x58,                          // a control's number in its form, and its key in dbuicontrols.dat
    CTRL_RECT = 0x1C,                                         // its place in game pixels: left, top, right, bottom (floats)
    CITY_SPEED = 0x214, PAUSE_CHAIN = 0xD1B344,               // the city form's speed; paused is the byte at [[[PAUSE_CHAIN]+0x34]+0x15C]+0x11C
    CITY = 11, EDITOR = 40,                                   // form numbers
    CONTROL_OF = 0x57E950,                                    // UIForm: a live control by its number in the form, or 0
    USED = 0x58F120, CLICK_SLOT = 0xE4, EVENT = 0x58D0F0, CLICKED = 1008,    // what a click's release runs: the use recorded for the scenario's
                                                              // scripts (cdecl: number, form), the control's slot 57, then its click event queued
    MGR_TOOL = 0x100, TOOL_TYPE = 0x4C, OPEN_PANEL = 0xD1B248,          // the manager's build tool, and a building's type in it; the open build panel,
                                                              // then the overlay menu's open sub-menu and the overlay menu
    OVERLAYS = 0xD23B84, OVERLAY_NOW = 0x0, OVERLAY_SHOWN = 0x8,         // [[OVERLAYS]]: the overlay's name hash (FNV-1 of its name in lower case; the empty
                                                              // name's when none), the one before at +4, and whether it is shown (a byte)
    FORM_FOCUS = 0xFC, TAKES_KEYS_SLOT = 0x20,                // the form's focused control; its slot 8: whether it takes keys, as a text field does
    CTRL_SHOWN = 0x08, CTRL_SEE_THROUGH = 0x81, CTRL_LAYER = 0x84,       // what a click can reach (the form's hit test, 0x57FE30): a control shown,
    LAYER_OF = 0x57EF50, LAYER_HIDDEN = 0x10,                 // not passing the mouse through, on a layer (its panel) not hidden; the layer by the control's key
    BUTTON_ON = 0x192, CHECKBOX_OFF = 0x1EA,                  // a UIButton's press and release do nothing unless it is on; a UICheckBox's, if this is set
    RADIO_SELECTED = 0x1E8,                                   // a UIRadioButton: it is the one selected (a press of it does nothing then)
    BUILDING_STATE = 0x1F8, BUILDING_TYPE = 0x1E8,
    BUILD_RULES = 0x406BC0, NO_TYPE = 0x556E40,               // the game's building rules: the second answers a building button's refresh (0x72DB10, its slot 5),
                                                              // slot 1 (&type) -> its state as above; the type of none                                   // a building's button (COPUIFMGBuildingButton, slot 57 0x72E000): 1 can be built; 0 does nothing;
                                                              // others: locked, and a click gets the game's own answer to that
};

static const char *const DIK_NAME[256] = {     // as CaesarIV.ini names them: by their place on a US keyboard
    [0x01] = "Escape", [0x02] = "1", [0x03] = "2", [0x04] = "3", [0x05] = "4", [0x06] = "5", [0x07] = "6", [0x08] = "7", [0x09] = "8",
    [0x0A] = "9", [0x0B] = "0", [0x0C] = "-", [0x0D] = "=", [0x0E] = "Backspace", [0x0F] = "Tab", [0x10] = "Q", [0x11] = "W",
    [0x12] = "E", [0x13] = "R", [0x14] = "T", [0x15] = "Y", [0x16] = "U", [0x17] = "I", [0x18] = "O", [0x19] = "P", [0x1A] = "[",
    [0x1B] = "]", [0x1C] = "Return", [0x1D] = "Left Control", [0x1E] = "A", [0x1F] = "S", [0x20] = "D", [0x21] = "F", [0x22] = "G",
    [0x23] = "H", [0x24] = "J", [0x25] = "K", [0x26] = "L", [0x27] = ";", [0x28] = "'", [0x29] = "`", [0x2A] = "Left Shift",
    [0x2B] = "\\", [0x2C] = "Z", [0x2D] = "X", [0x2E] = "C", [0x2F] = "V", [0x30] = "B", [0x31] = "N", [0x32] = "M", [0x33] = ",",
    [0x34] = ".", [0x35] = "/", [0x36] = "Right Shift", [0x37] = "Keypad *", [0x38] = "Left Option", [0x39] = "Space", [0x3A] = "Caps Lock",
    [0x3B] = "F1", [0x3C] = "F2", [0x3D] = "F3", [0x3E] = "F4", [0x3F] = "F5", [0x40] = "F6", [0x41] = "F7", [0x42] = "F8",
    [0x43] = "F9", [0x44] = "F10", [0x45] = "Num Lock", [0x46] = "Scroll Lock", [0x47] = "Keypad 7", [0x48] = "Keypad 8",
    [0x49] = "Keypad 9", [0x4A] = "Keypad -", [0x4B] = "Keypad 4", [0x4C] = "Keypad 5", [0x4D] = "Keypad 6", [0x4E] = "Keypad +",
    [0x4F] = "Keypad 1", [0x50] = "Keypad 2", [0x51] = "Keypad 3", [0x52] = "Keypad 0", [0x53] = "Keypad .", [0x57] = "F11",
    [0x58] = "F12", [0x9C] = "Keypad Enter", [0x9D] = "Right Control", [0xB5] = "Keypad /", [0xB7] = "Print Screen",
    [0xB8] = "Right Option", [0xC5] = "Pause", [0xC7] = "Home", [0xC8] = "Up", [0xC9] = "Page Up", [0xCB] = "Left", [0xCD] = "Right",
    [0xCF] = "End", [0xD0] = "Down", [0xD1] = "Page Down", [0xD2] = "Insert", [0xD3] = "Delete",
    [0xE0] = "Control", [0xE1] = "Shift", [0xE2] = "Option",    // the game's own codes for either of a pair
};

static uint32_t key_object(unsigned dik) {     // the keyboard's object for a DirectInput code
    uint32_t kb = MEM32(KEYBOARD); return kb && dik < MEM32(kb + KB_COUNT) ? MEM32(MEM32(kb + KB_KEYS) + 4 * dik) : 0;
}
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

// ---- keys as CaesarIV.ini writes them: "Control-S, F10"
enum { MAX_KEYS = 4 };
typedef struct { uint8_t key, mod[3]; } chord;  // DirectInput codes; a modifier of 0 is none
static int same(const chord *a, int na, const chord *b, int nb) { return na == nb && !memcmp(a, b, sizeof *a * (size_t)na); }
static void tidy(chord *c) {                    // modifiers once each, Control, Shift, Option, the empty slots last
    uint8_t m[3] = { 0 }; int n = 0;
    for (uint8_t code = 0xE0; code <= 0xE2; code++) for (int i = 0; i < 3; i++) if (c->mod[i] == code) { m[n++] = code; break; }
    for (int i = 0; i < 3; i++) if (c->mod[i] && (c->mod[i] < 0xE0 || c->mod[i] > 0xE2) && n < 3) m[n++] = c->mod[i];
    memcpy(c->mod, m, 3);
}
static const char *keys_text(const chord *k, int n, char *buf, size_t size) {
    buf[0] = 0;
    for (int i = 0; i < n; i++) {
        if (i) strlcat(buf, ", ", size);
        for (int j = 0; j < 3; j++) if (k[i].mod[j]) strlcat(buf, DIK_NAME[k[i].mod[j]] ? DIK_NAME[k[i].mod[j]] : "?", size), strlcat(buf, "-", size);
        strlcat(buf, DIK_NAME[k[i].key] ? DIK_NAME[k[i].key] : "?", size);
    }
    return buf;
}
static int parse_keys(const char *s, chord *out) {      // the number of keys, or -1 if not understood
    static const struct { const char *p; uint8_t code; } MOD[] = { { "Control-", 0xE0 }, { "Shift-", 0xE1 }, { "Option-", 0xE2 } };
    int n = 0; while (*s == ' ') s++;
    while (*s) {
        if (n == MAX_KEYS) return -1;
        chord c = { 0 }; int m = 0;
        for (int again = 1; again; ) {
            again = 0;
            for (size_t i = 0; i < 3; i++) { size_t l = strlen(MOD[i].p); if (!strncasecmp(s, MOD[i].p, l) && s[l] && s[l] != ' ') { if (m == 3) return -1; c.mod[m++] = MOD[i].code; s += l; again = 1; break; } }
        }
        size_t best = 0;                        // the longest name that ends where a key ends: "Left Control" before "Left", "Pause" not "P"
        for (int d = 1; d < 256; d++) {
            size_t l = DIK_NAME[d] ? strlen(DIK_NAME[d]) : 0;
            if (l > best && !strncasecmp(s, DIK_NAME[d], l) && (!s[l] || s[l] == ',' || s[l] == ' ')) best = l, c.key = (uint8_t)d;
        }
        if (!best) return -1;
        s += best; tidy(&c); out[n++] = c;
        while (*s == ' ') s++;
        if (*s == ',') { s++; while (*s == ' ') s++; if (!*s) return -1; } else if (*s) return -1;
    }
    return n;
}

// ---- the game's own: thiscalls, cdecl calls and text objects
static uint32_t call_cdecl(uint32_t fn, int n, const uint32_t *a) {     // the caller pops its arguments
    uint32_t esp0 = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, a[i]);
    PUSH32(g_esp, RECOMP_RETADDR); recomp_resolve(fn)(); g_esp += 4 * (uint32_t)n;
    if (g_esp != esp0) hle_fatal("hotkeys: %08X left the stack at %08X, not %08X", fn, g_esp, esp0);
    return g_eax;
}
static void let_go(uint32_t text) {           // one reference fewer to a text object's characters
    uint32_t head = text - 16; MEM32(text - 4) -= 1;
    if ((int32_t)MEM32(text - 4) <= 0) { uint32_t mgr = MEM32(head); port_call_this(MEM32(MEM32(mgr) + 4), mgr, 1, &head); }
}
static void make_text(uint32_t at, const char *utf8, int narrow) {   // a text object at `at`
    uint32_t mgr = port_call_this(TEXTS, 0, 0, NULL), len = (uint32_t)strlen(utf8), s = hle_va(hle_alloc(2 * len + 2));
    if (narrow) memcpy(hle_ptr(s), utf8, len + 1); else port_put_wide(s, len + 1, utf8);
    port_call_this(narrow ? MAKE_NARROW : MAKE_TEXT, at, 2, (uint32_t[]){ s, mgr });
    hle_free(hle_ptr(s));
}
int port_store_text(const char *name, char *out, size_t n) {     // 1 and the value if CaesarIV.ini has the line; on the game's thread
    uint32_t box = hle_va(hle_alloc(8)), mgr = port_call_this(TEXTS, 0, 0, NULL);
    make_text(box, name, 0); MEM32(box + 4) = port_call_this(MEM32(MEM32(mgr) + 12), mgr, 0, NULL) + 16;    // an empty text for the value
    int found = (port_call_this(GET_TEXT, port_call_this(STORE, 0, 0, NULL), 2, (uint32_t[]){ box, box + 4 }) & 0xFF) != 0;
    if (found) port_utf8(MEM32(box + 4), out, n); else if (n) *out = 0;
    let_go(MEM32(box + 4)); let_go(MEM32(box)); hle_free(hle_ptr(box));
    return found;
}
void port_store_set_text(const char *name, const char *value) {    // into the store, then CaesarIV.ini
    uint32_t box = hle_va(hle_alloc(8)), store = port_call_this(STORE, 0, 0, NULL);
    make_text(box, name, 0); make_text(box + 4, value, 0);
    port_call_this(SET_TEXT, store, 2, (uint32_t[]){ box, box + 4 });
    let_go(MEM32(box + 4)); let_go(MEM32(box)); hle_free(hle_ptr(box));
    port_call_this(SAVE, store, 0, NULL);
}

// ---- the game's files: its key table (Data/db/dbuihotkey.dat) and its controls (dbuicontrols.dat)
static uint8_t *read_file(const char *name, size_t *size) {
    char path[1200]; snprintf(path, sizeof path, "%s/original/game/Data/db/%s", port_root, name);
    FILE *f = fopen(path, "rb"); if (!f) { port_log("hotkeys: no %s", path); return NULL; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); uint8_t *d = malloc(n > 0 ? (size_t)n : 1);
    *size = n > 0 && fread(d, 1, (size_t)n, f) == (size_t)n ? (size_t)n : 0; fclose(f);
    return d;
}
#define U32(d, at) ((uint32_t)(d)[at] | (uint32_t)(d)[(at) + 1] << 8 | (uint32_t)(d)[(at) + 2] << 16 | (uint32_t)(d)[(at) + 3] << 24)

// The table: 0, a count, then for each binding its form's number, its key, three modifiers (0x7FFF none), its action's name
// (0xA0000001, length, bytes) and a byte, 1 if it acts while held. The loader (0x847DE0) adds each to layer 0 of its form.
static struct record { uint32_t form; chord c; uint8_t held; char name[48]; int action; } *records; static size_t n_records;
static void read_table(void) {
    size_t size = 0, p = 8; uint8_t *d = read_file("dbuihotkey.dat", &size); if (!d) return;
    size_t n = size >= 8 ? U32(d, 4) : 0; records = calloc(n ? n : 1, sizeof *records);
    for (n_records = 0; n_records < n; n_records++) {
        if (p + 28 > size || U32(d, p + 20) != 0xA0000001u || p + 29 + U32(d, p + 24) > size) { port_log("hotkeys: dbuihotkey.dat not as expected at %zx", p); n_records = 0; break; }
        struct record *r = &records[n_records]; uint32_t len = U32(d, p + 24);
        r->form = U32(d, p); r->c.key = (uint8_t)U32(d, p + 4);
        for (int i = 0; i < 3; i++) { uint32_t m = U32(d, p + 8 + 4 * i); r->c.mod[i] = m < 256 ? (uint8_t)m : 0; }
        snprintf(r->name, sizeof r->name, "%.*s", (int)len, (const char *)d + p + 28); r->held = d[p + 28 + len]; r->action = -1;
        p += 29 + len;
    }
    free(d);
}
// The game's text in the player's language, languagetext.xml beside the game: <String id="ROADS">Roads</String>, sorted for lookups
static struct text { char *id, *text; } *texts; static size_t n_texts;
static int by_id(const void *a, const void *b) { return strcmp(((const struct text *)a)->id, ((const struct text *)b)->id); }
static void read_language(void) {
    char path[1200]; snprintf(path, sizeof path, "%s/original/game/languagetext.xml", port_root);
    FILE *f = fopen(path, "rb"); if (!f) { port_log("hotkeys: no %s, the Keys pane names controls by their programmers' names", path); return; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); char *d = malloc(n > 0 ? (size_t)n + 1 : 1); size_t got = n > 0 ? fread(d, 1, (size_t)n, f) : 0; d[got] = 0; fclose(f);
    size_t cap = 0;
    for (char *q = d; (q = strstr(q, "<String id=\"")); ) {
        char *id = q + 12, *e = strchr(id, '"'); if (!e) break;
        char *t = strchr(e, '>'), *end = t ? strstr(t, "</String>") : NULL; if (!end) break;
        if (n_texts == cap) texts = realloc(texts, (cap = cap ? 2 * cap : 4096) * sizeof *texts);
        struct text *x = &texts[n_texts++]; x->id = strndup(id, (size_t)(e - id)); x->text = malloc((size_t)(end - t));
        size_t k = 0; for (char *c = t + 1; c < end; ) {          // the five entities XML has
            static const struct { const char *e; char c; } ENT[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
            int done = 0; for (int i = 0; i < 5 && !done; i++) { size_t l = strlen(ENT[i].e); if (!strncmp(c, ENT[i].e, l)) x->text[k++] = ENT[i].c, c += l, done = 1; }
            if (!done) x->text[k++] = *c++;
        }
        x->text[k] = 0; q = end;
    }
    free(d); qsort(texts, n_texts, sizeof *texts, by_id);
}
static const char *language(const char *id) {  // the text for an id, or NULL
    if (!id || !*id || !n_texts) return NULL;
    struct text key = { (char *)id, NULL }, *x = bsearch(&key, texts, n_texts, sizeof *texts, by_id); return x ? x->text : NULL;
}
// The controls: a count, then for each a record of 0x210 bytes (its name first) and seven strings, wide (hash, 0x80000001,
// length, UTF-16) or narrow (0xA0000001, length, bytes)
static struct control { uint32_t key, form, group, type, id; char name[100], text_id[48], tip_id[72]; } *controls; static size_t n_controls;
static void read_controls(void) {
    size_t size = 0, p = 4; uint8_t *d = read_file("dbuicontrols.dat", &size); if (!d) return;
    size_t n = size >= 4 ? U32(d, 0) : 0; controls = calloc(n ? n : 1, sizeof *controls);
    for (n_controls = 0; n_controls < n && p + 0x210 <= size; n_controls++) {
        struct control *c = &controls[n_controls];
        c->key = U32(d, p + 0x14C), c->form = U32(d, p + 0x150), c->group = U32(d, p + 0x154), c->type = U32(d, p + 0x15C), c->id = U32(d, p + 0x160);
        memcpy(c->name, d + p, sizeof c->name - 1); memcpy(c->tip_id, d + p + 0x1C8, sizeof c->tip_id - 1); p += 0x210;     // its tooltip's text id
        for (const char *k = "WWNWWWN"; *k; k++) {
            int wide = *k == 'W'; size_t head = wide ? 12 : 8;
            if (k - "WWNWWWN" == 6 && p + head <= size && U32(d, p + 4) < sizeof c->text_id) memcpy(c->text_id, d + p + head, U32(d, p + 4));      // the last: its own text's id
            if (p + head > size || U32(d, p + (wide ? 4 : 0)) != (wide ? 0x80000001u : 0xA0000001u)) { port_log("hotkeys: dbuicontrols.dat not as expected at %zx", p); n = 0; break; }
            p += head + U32(d, p + head - 4) * (wide ? 2 : 1);
        }
    }
    free(d);
}
// The controls' events: 0, a count, then for each a number, another, the control's key, the event (1008, a click), a hash,
// and two wide strings (0x80000001, length, UTF-16): the event's name and its argument. A build menu's button has
// "Toggle Group (Param)" with the number of the panel it opens or closes, the group its buildings have in dbuicontrols.dat.
// The overlay menu's buttons have "Toggle Show Overlay Group" and "Toggle Overlay Group", the same way.
static struct opener { uint32_t key; int group; } *openers; static size_t n_openers;
static struct { uint32_t hash; char name[40]; } overlay_names[64]; static int n_overlay_names;     // from the overlay buttons' "ToggleFeedbackOverlay"
static uint32_t fnv1_lower(const char *t) { uint32_t h = 0x811C9DC5u; for (; *t; t++) h = (h * 0x01000193u) ^ (uint8_t)tolower((unsigned char)*t); return h; }
static void read_events(void) {
    size_t size = 0, p = 8; uint8_t *d = read_file("dbuicontrolevents.dat", &size); if (!d) return;
    size_t n = size >= 8 ? U32(d, 4) : 0; openers = calloc(n ? n : 1, sizeof *openers);
    for (size_t i = 0; i < n; i++) {
        uint32_t key = p + 20 <= size ? U32(d, p + 8) : 0; char text[2][64]; p += 20;
        for (int t = 0; t < 2; t++) {
            if (p + 8 > size || U32(d, p) != 0x80000001u || p + 8 + 2 * (size_t)U32(d, p + 4) > size) { port_log("hotkeys: dbuicontrolevents.dat not as expected at %zx", p); free(d); n_openers = 0; return; }
            uint32_t len = U32(d, p + 4); size_t k = 0; for (uint32_t j = 0; j < len && k < sizeof text[t] - 1; j++) text[t][k++] = d[p + 8 + 2 * j] < 128 ? (char)d[p + 8 + 2 * j] : '?';
            text[t][k] = 0; p += 8 + 2 * (size_t)len;
        }
        if (!strncmp(text[0], "Toggle ", 7) && strstr(text[0], "Group") && text[1][0] >= '0' && text[1][0] <= '9') openers[n_openers++] = (struct opener){ key, atoi(text[1]) };
        if (!strcmp(text[0], "ToggleFeedbackOverlay") && n_overlay_names < 64) { overlay_names[n_overlay_names].hash = fnv1_lower(text[1]); snprintf(overlay_names[n_overlay_names++].name, 40, "%s", text[1]); }
    }
    free(d);
}
#undef U32
static const char *control_name(uint32_t key) {
    for (size_t i = 0; i < n_controls; i++) if (controls[i].key == key) return controls[i].name;
    return "?";
}

// ---- the actions. Route T: the game's table, one action for each name, on every screen where it has the city's keys
// (TakeSnapshot is F9 and Print Screen on all of them); a screen with other keys for it gets an action of its own,
// named after the screen ("Editor QuickSave" is F4). Route P: each of the game's buttons, radio buttons and check boxes,
// named by form and number ("11/402", Slow); pressing them comes in step 2.
enum { MAX_FORMS = 48 };
static struct action {
    char name[64], game[100]; char route;      // its name after "Mac Key "; the game's name for it, or the control's
    uint32_t forms[MAX_FORMS]; int n_forms; uint8_t held;      // T: the screens it has keys on, by number
    uint32_t form, control, group; int opener; // P: the control's form, number and panel (group), and 1 + the action of the button that opens that panel; C: the city
    int via;                                   // P: 1 + the action of the city's button that opens the control's screen, when it isn't the city's
    uint32_t type; char title[96]; int from_text;     // P: the control's type (1012 a building); the Keys pane's name for it, in the game's language where the game has one; from the control's own text
    chord ship[MAX_KEYS]; int n_ship;          // T: its keys in the game's table as shipped
    int8_t turn, tilt;                         // C: which way, as the camera's own turn takes them
    chord def[MAX_KEYS], now[MAX_KEYS], want[MAX_KEYS]; int n_def, n_now, n_want;      // its keys by default, in the game's table now, in the map
    int in_menu; chord menu, menu_def;         // an item of the Game menu; its shortcut there, with Command (a key of 0: none), and the one by default
} *actions; static size_t n_actions, cap_actions;
static struct slot { int action; uint32_t form, hk; } *slots; static size_t n_slots, cap_slots;   // the live bindings of each action on each screen, in order
static struct screen { uint32_t number; uint8_t on; } screens[64]; static int n_screens;          // whether a form's layer 0 was on when the map was first applied
static int on = -1;                            // the map is used; -1 until the game's table is found
static int known;                              // the game's version is the one these addresses are from

static struct action *new_action(const char *name, const char *game, char route) {
    if (n_actions == cap_actions) actions = realloc(actions, (cap_actions = cap_actions ? 2 * cap_actions : 256) * sizeof *actions);
    struct action *a = memset(&actions[n_actions++], 0, sizeof *actions);
    snprintf(a->name, sizeof a->name, "%s", name); snprintf(a->game, sizeof a->game, "%s", game); a->route = route; return a;
}
static int chords_of(const char *name, uint32_t form, chord *out) {    // the table's keys for this name on this screen
    int n = 0; for (size_t i = 0; i < n_records; i++) if (records[i].form == form && !strcmp(records[i].name, name) && n < MAX_KEYS) out[n++] = records[i].c;
    return n;
}
static const struct { const char *name; chord shortcut; } MENU[] = {     // the Game menu's actions, with their Command shortcuts by default
    { "PauseGame" }, { "11/402" }, { "11/401" }, { "11/403" }, { "QuickSave", { 0x1F } }, { "QuickLoad" }, { "28/7", { 0x1F, { 0xE1 } } }, { "28/5", { 0x18 } }, { "11/538" } };
static void make_actions(void) {
    for (size_t i = 0; i < n_records; i++) {
        if (records[i].action >= 0) continue;
        const char *name = records[i].name; chord main[MAX_KEYS]; int n = chords_of(name, CITY, main);
        if (!n) n = chords_of(name, records[i].form, main);
        int first = (int)n_actions; struct action *a = new_action(name, name, 'T'); a->held = records[i].held;
        memcpy(a->def, main, sizeof main); a->n_def = n; memcpy(a->now, main, sizeof main); a->n_now = n; memcpy(a->ship, main, sizeof main); a->n_ship = n;
        if (!strcmp(name, "KillAllUnits") || !strcmp(name, "KillAllSelectedUnits")) a->n_def = 0;      // they remove soldiers without asking
        for (size_t j = i; j < n_records; j++) {
            if (records[j].action >= 0 || strcmp(records[j].name, name)) continue;
            uint32_t f = records[j].form; chord k[MAX_KEYS]; int nk = chords_of(name, f, k); int to = first;
            if (!same(k, nk, main, n)) {       // other keys here: an action of its own
                char screen[80]; if (f == EDITOR) snprintf(screen, sizeof screen, "Editor %s", name); else snprintf(screen, sizeof screen, "Screen %u %s", f, name);
                struct action *b = new_action(screen, name, 'T'); b->held = records[j].held;
                memcpy(b->def, k, sizeof k); memcpy(b->now, k, sizeof k); memcpy(b->ship, k, sizeof k); b->n_def = b->n_now = b->n_ship = nk; to = (int)n_actions - 1;
            }
            struct action *t = &actions[to]; if (t->n_forms < MAX_FORMS) t->forms[t->n_forms++] = f;
            for (size_t r = j; r < n_records; r++) if (records[r].form == f && !strcmp(records[r].name, name)) records[r].action = to;
        }
    }
    static const char *const KEYLESS[] = { "AdminReport", "PeopleReport", "ResourcesReport", "FollowUnitNoWatchZoom" };   // known to the game, on no key
    for (size_t i = 0; i < sizeof KEYLESS / sizeof *KEYLESS; i++) { struct action *a = new_action(KEYLESS[i], KEYLESS[i], 'T'); a->forms[a->n_forms++] = CITY; }
    for (size_t i = 0; i < n_actions; i++) {   // the MacBook has no keypad: - and = as second keys for the speed
        struct action *a = &actions[i]; uint8_t k = !strcmp(a->name, "DecreaseSpeed") ? 0x0C : !strcmp(a->name, "IncreaseSpeed") ? 0x0D : 0;
        if (k && a->n_def < MAX_KEYS) a->def[a->n_def++] = (chord){ k, { 0 } };
    }
    new_action("FullScreen", "the window's full screen", 'O'); new_action("TrackpadControls", "the trackpad controls, on or off", 'O');    // route O: the Mac window's
    static const struct { const char *name, *does; uint8_t key; int8_t turn, tilt; } CAMERA[] = {      // route C, held
        { "TurnLeft", "turns the view left", 0x10, 1, 0 }, { "TurnRight", "turns the view right", 0x12, -1, 0 },
        { "TiltUp", "tilts the view up, toward the horizon", 0x13, 0, 1 }, { "TiltDown", "tilts the view down, toward the ground", 0x21, 0, -1 } };
    for (size_t i = 0; i < sizeof CAMERA / sizeof *CAMERA; i++) {
        struct action *a = new_action(CAMERA[i].name, CAMERA[i].does, 'C'); a->form = CITY, a->held = 1, a->turn = CAMERA[i].turn, a->tilt = CAMERA[i].tilt;
        a->def[0] = (chord){ CAMERA[i].key, { 0 } }; a->n_def = 1;
    }
    for (size_t i = 0; i < n_controls; i++) {
        const struct control *c = &controls[i];
        if ((c->type != 1 && c->type != 2 && c->type != 11 && c->type != 1012) || !strncmp(c->name, "zzz", 3) || c->name[0] == 'x') continue;   // buttons, check boxes, radio buttons, buildings; not the game's unused ones
        char name[32]; snprintf(name, sizeof name, "%u/%u", c->form, c->id);
        struct action *a = new_action(name, c->name, 'P'); a->form = c->form, a->control = c->id, a->group = c->group, a->type = c->type;
        const char *t = language(c->text_id); if (!t || !*t) t = language(c->tip_id);
        if (t && *t) { size_t k = 0; while (t[k] && t[k] != '\\' && k < sizeof a->title - 1) a->title[k] = t[k], k++;     // a tooltip's first line, without its colon
            while (k && (a->title[k - 1] == ':' || a->title[k - 1] == ' ')) k--; a->title[k] = 0; }
        a->from_text = language(c->text_id) && *language(c->text_id);
    }
    for (size_t i = 0; i < n_actions; i++) {   // the button that opens each control's panel, as a player would press it first
        struct action *a = &actions[i]; if (a->route != 'P') continue;
        for (size_t o = 0; o < n_openers && !a->opener; o++) {
            if (openers[o].group != (int)a->group) continue;
            const struct control *c = NULL; for (size_t k = 0; k < n_controls && !c; k++) if (controls[k].key == openers[o].key) c = &controls[k];
            for (size_t j = 0; c && j < n_actions && !a->opener; j++) if (actions[j].route == 'P' && actions[j].form == a->form && c->form == a->form && actions[j].control == c->id && j != i) a->opener = (int)j + 1;
        }
    }
    static const struct { uint32_t form, by_form, by; } SCREENS[] = { { 28, CITY, 24 }, { 42, CITY, 86 } };     // the options (Save, Load), from the city's
    for (size_t i = 0; i < n_actions; i++) for (size_t k = 0; k < sizeof SCREENS / sizeof *SCREENS; k++)         // options button; the advisors, from its Forum button
        if (actions[i].route == 'P' && actions[i].form == SCREENS[k].form)
            for (size_t j = 0; j < n_actions; j++) if (actions[j].route == 'P' && actions[j].form == SCREENS[k].by_form && actions[j].control == SCREENS[k].by) actions[i].via = (int)j + 1;
    // Building, roads, clear land and undo have no default keys (decision 8). The overlay menu has O
    for (size_t i = 0; i < n_actions; i++) if (actions[i].route == 'P' && actions[i].form == CITY && actions[i].control == 870) actions[i].def[0] = (chord){ 0x18, { 0 } }, actions[i].n_def = 1;
    for (size_t i = 0; i < n_actions; i++) for (size_t m = 0; m < sizeof MENU / sizeof *MENU; m++) if (!strcmp(actions[i].name, MENU[m].name)) actions[i].in_menu = 1, actions[i].menu = actions[i].menu_def = MENU[m].shortcut;
}

// ---- the game's live bindings
static uint32_t form_of(uint32_t number) { uint32_t mgr = MEM32(MANAGER); return mgr ? port_call_this(FORM_OF, mgr, 1, &number) : 0; }
static uint32_t layer0(uint32_t form, uint32_t *end) { uint32_t layers = MEM32(form + FORM_LAYERS); if (!layers || layers == MEM32(form + FORM_LAYERS + 4)) { *end = 0; return 0; } *end = MEM32(layers + 8); return MEM32(layers + 4); }
static int matches(uint32_t hk, const chord *c) {
    if (MEM32(hk + HK_KEY) != key_object(c->key)) return 0;
    for (int i = 0; i < 3; i++) if (MEM32(hk + HK_MODS + 4 * i) != (c->mod[i] ? key_object(c->mod[i]) : 0)) return 0;
    return 1;
}
static int screen_on(uint32_t number) { for (int i = 0; i < n_screens; i++) if (screens[i].number == number) return screens[i].on; return 1; }
static void add_slot(int action, uint32_t form, uint32_t hk) {
    if (n_slots == cap_slots) slots = realloc(slots, (cap_slots = cap_slots ? 2 * cap_slots : 256) * sizeof *slots);
    slots[n_slots++] = (struct slot){ action, form, hk };
}
static size_t find_bindings(void) {            // each record's live binding; 0 until the game has loaded its table
    size_t found = 0;
    for (size_t i = 0; i < n_records; i++) {
        uint32_t form = form_of(records[i].form), end, b = form ? layer0(form, &end) : 0; if (!b) continue;
        for (; b < end; b += 4) {
            uint32_t hk = MEM32(b); int taken = 0;
            if (!matches(hk, &records[i].c)) continue;
            for (size_t s = 0; s < n_slots && !taken; s++) taken = slots[s].hk == hk;
            if (taken) continue;
            add_slot(records[i].action, records[i].form, hk); found++;
            int known = 0; for (int s = 0; s < n_screens; s++) known |= screens[s].number == records[i].form;
            if (!known && n_screens < 64) screens[n_screens++] = (struct screen){ records[i].form, MEM8(hk + HK_ON) };
            break;
        }
    }
    if (!found) n_slots = 0, n_screens = 0;
    return found;
}
static void sort(uint32_t form) {              // as AddHotKey leaves a form: its layer 0, then all its bindings
    uint32_t end, begin = layer0(form, &end);
    if (begin) call_cdecl(SORT, 3, (uint32_t[]){ begin, end, SORT_ORDER });
    call_cdecl(SORT, 3, (uint32_t[]){ MEM32(form + FORM_ALL), MEM32(form + FORM_ALL + 4), SORT_ORDER });
}
static void retarget(uint32_t hk, const chord *c) {    // through the game's own setters, which count the binding's keys again
    MEM32(hk + HK_MODS) = MEM32(hk + HK_MODS + 4) = MEM32(hk + HK_MODS + 8) = 0; MEM32(hk + HK_MASK) = 0;
    port_call_this(SET_KEY, hk, 1, (uint32_t[]){ c->key });
    for (int i = 0; i < 3; i++) if (c->mod[i]) port_call_this(SET_MOD, hk, 2, (uint32_t[]){ c->mod[i], (uint32_t)i });
}
static uint32_t add(const struct action *a, uint32_t form, uint32_t number, const chord *c) {   // a new binding, as the table's loader adds one
    uint8_t held = a->held; for (size_t i = 0; i < n_records; i++) if (records[i].form == number && !strcmp(records[i].name, a->game)) { held = records[i].held; break; }
    uint32_t box = hle_va(hle_alloc(20)); memset(hle_ptr(box), 0, 20); make_text(box, a->game, 1);
    int made = (port_call_this(FACTORY, 0, 5, (uint32_t[]){ box, box + 4, box + 8, box + 12, box + 16 }) & 0xFF) != 0;
    let_go(MEM32(box)); uint32_t hk = 0;
    if (made) {
        uint32_t end, begin = layer0(form, &end), n = begin ? (end - begin) / 4 : 0, *before = calloc(n + 1, 4);
        for (uint32_t i = 0; i < n; i++) before[i] = MEM32(begin + 4 * i);
        uint32_t m[3]; for (int i = 0; i < 3; i++) m[i] = c->mod[i] ? c->mod[i] : 0x7FFF;
        port_call_this(ADD_HOTKEY, form, 10, (uint32_t[]){ c->key, m[0], m[1], m[2], MEM32(box + 4), MEM32(box + 8), MEM32(box + 12), MEM32(box + 16), 0, held });
        for (begin = layer0(form, &end); begin && begin < end && !hk; begin += 4) {
            uint32_t h = MEM32(begin), old = 0; for (uint32_t i = 0; i < n && !old; i++) old = before[i] == h;
            if (!old) hk = h;
        }
        free(before);
    }
    hle_free(hle_ptr(box));
    if (!hk) port_log("hotkeys: the game made no binding for %s on screen %u", a->game, number);
    return hk;
}
static void apply(int ai) {                    // the action's live bindings to its keys in the map
    struct action *a = &actions[ai]; if (a->route != 'T') return;
    for (int f = 0; f < a->n_forms; f++) {
        uint32_t number = a->forms[f], form = form_of(number); if (!form) continue;
        size_t have[16]; int n = 0;
        for (size_t s = 0; s < n_slots && n < 16; s++) if (slots[s].action == ai && slots[s].form == number) have[n++] = s;
        for (int i = 0; i < a->n_want; i++) {
            if (i < n) { retarget(slots[have[i]].hk, &a->want[i]); MEM8(slots[have[i]].hk + HK_ON) = (uint8_t)screen_on(number); }
            else { uint32_t hk = add(a, form, number, &a->want[i]); if (hk) MEM8(hk + HK_ON) = (uint8_t)screen_on(number), add_slot(ai, number, hk); }
        }
        for (int i = a->n_want; i < n; i++) MEM8(slots[have[i]].hk + HK_ON) = 0;
        sort(form);
    }
    memcpy(a->now, a->want, sizeof a->want); a->n_now = a->n_want;
}
static void check_conflicts(void) {           // two actions on one key on one screen: the game takes whichever it meets first
    for (size_t i = 0; i < n_slots; i++) {
        if (!MEM8(slots[i].hk + HK_ON)) continue;
        for (size_t j = i + 1; j < n_slots; j++) {
            if (slots[j].form != slots[i].form || !MEM8(slots[j].hk + HK_ON) || slots[j].action == slots[i].action) continue;
            uint32_t a = slots[i].hk, b = slots[j].hk;
            if (MEM32(a + HK_KEY) != MEM32(b + HK_KEY) || MEM32(a + HK_MASK) != MEM32(b + HK_MASK)) continue;
            char k[32]; port_log("hotkeys: %s and %s both have %s on screen %u", actions[slots[i].action].name, actions[slots[j].action].name, key_name(MEM32(a + HK_KEY), k, sizeof k), slots[i].form);
        }
    }
}

// ---- the dispatcher: keys for the actions the table doesn't run. Route P presses the game's own control, as a click on it
// does; route C turns or tilts the view while its key is held. main.m's pump hands it each key before the game sees it.
// A key bound to such an action on the screen in front is kept from the game, unless a text field has the focus; what it
// does runs at the city's next input step (trackpad.c's hook), on the game's thread. Step 2: on the city's screen only.
enum { TURN_RATE = 90, TILT_RATE = 45, MAX_HOLDS = 8, MAX_QUEUE = 8 };     // degrees a second
static const uint8_t DIK_OF_VK[256] = {        // Windows' virtual keys, as main.m sends them, to DirectInput's codes
    [0x1B] = 0x01, ['1'] = 0x02, ['2'] = 0x03, ['3'] = 0x04, ['4'] = 0x05, ['5'] = 0x06, ['6'] = 0x07, ['7'] = 0x08, ['8'] = 0x09,
    ['9'] = 0x0A, ['0'] = 0x0B, [0xBD] = 0x0C, [0xBB] = 0x0D, [0x08] = 0x0E, [0x09] = 0x0F, ['Q'] = 0x10, ['W'] = 0x11, ['E'] = 0x12,
    ['R'] = 0x13, ['T'] = 0x14, ['Y'] = 0x15, ['U'] = 0x16, ['I'] = 0x17, ['O'] = 0x18, ['P'] = 0x19, [0xDB] = 0x1A, [0xDD] = 0x1B,
    [0x0D] = 0x1C, ['A'] = 0x1E, ['S'] = 0x1F, ['D'] = 0x20, ['F'] = 0x21, ['G'] = 0x22, ['H'] = 0x23, ['J'] = 0x24, ['K'] = 0x25,
    ['L'] = 0x26, [0xBA] = 0x27, [0xDE] = 0x28, [0xC0] = 0x29, [0xDC] = 0x2B, ['Z'] = 0x2C, ['X'] = 0x2D, ['C'] = 0x2E, ['V'] = 0x2F,
    ['B'] = 0x30, ['N'] = 0x31, ['M'] = 0x32, [0xBC] = 0x33, [0xBE] = 0x34, [0xBF] = 0x35, [0x6A] = 0x37, [0x20] = 0x39, [0x70] = 0x3B,
    [0x71] = 0x3C, [0x72] = 0x3D, [0x73] = 0x3E, [0x74] = 0x3F, [0x75] = 0x40, [0x76] = 0x41, [0x77] = 0x42, [0x78] = 0x43, [0x79] = 0x44,
    [0x67] = 0x47, [0x68] = 0x48, [0x69] = 0x49, [0x6D] = 0x4A, [0x64] = 0x4B, [0x65] = 0x4C, [0x66] = 0x4D, [0x6B] = 0x4E, [0x61] = 0x4F,
    [0x62] = 0x50, [0x63] = 0x51, [0x60] = 0x52, [0x6E] = 0x53, [0x7A] = 0x57, [0x7B] = 0x58, [0x6F] = 0xB5, [0x13] = 0xC5, [0x24] = 0xC7,
    [0x26] = 0xC8, [0x21] = 0xC9, [0x25] = 0xCB, [0x27] = 0xCD, [0x23] = 0xCF, [0x28] = 0xD0, [0x22] = 0xD1, [0x2D] = 0xD2, [0x2E] = 0xD3,
};
static int caught[256];                        // by virtual key: 1 + the action its key down was kept from the game for
struct queued { int action, opened, waits, last; uint32_t after; };       // a control to press from frame after on; the panels or screen opened for it so far,
static struct queued queue[MAX_QUEUE]; static int n_queue;     // the frames waited for one to open, and 1 + the action last pressed to open one
static struct hold { int action; double last, held, heading, down; } holds[MAX_HOLDS]; static int n_holds;

static unsigned mask_of(const chord *c) {      // as a UIHotKey keeps its modifiers: 1 Shift, 2 Control, 4 Option
    unsigned m = 0;
    for (int i = 0; i < 3; i++) { uint8_t d = c->mod[i]; m |= d == 0xE1 || d == 0x2A || d == 0x36 ? 1 : d == 0xE0 || d == 0x1D || d == 0x9D ? 2 : d == 0xE2 || d == 0x38 || d == 0xB8 ? 4 : 0; }
    return m;
}
static unsigned held_mask(void) { return (hle_input_vk(0x10) & 0x80 ? 1u : 0) | (hle_input_vk(0x11) & 0x80 ? 2u : 0) | (hle_input_vk(0x12) & 0x80 ? 4u : 0); }
static uint32_t front_form(void) {             // the last of the manager's open forms
    uint32_t mgr = MEM32(MANAGER); if (!mgr) return 0;
    uint32_t first = MEM32(mgr + MGR_FORMS), end = MEM32(mgr + MGR_FORMS + 4); return end > first ? MEM32(end - 4) : 0;
}
static int typing(uint32_t form) {             // the game's own test, before its bindings: the focused control takes keys
    uint32_t f = MEM32(form + FORM_FOCUS); return f && (port_call_this(MEM32(MEM32(f) + TAKES_KEYS_SLOT), f, 0, NULL) & 0xFF) != 0;
}
static int dispatched(const struct action *a) { return a->route == 'P' || a->route == 'C' || a->route == 'O'; }
static int on_screen(const struct action *a, uint32_t number) {     // a key for it works on this screen: its own, or the one its screen is opened from
    return a->route == 'O' || a->form == number || (a->via && actions[a->via - 1].form == number);
}
static int bound(uint32_t number, uint8_t dik, unsigned mask) {      // the dispatcher's action for this key on this screen, or -1
    for (size_t i = 0; i < n_actions; i++) {
        const struct action *a = &actions[i]; if (!dispatched(a) || !on_screen(a, number)) continue;
        for (int k = 0; k < a->n_want; k++) if (a->want[k].key == dik && mask_of(&a->want[k]) == mask) return (int)i;
    }
    return -1;
}
static int derives(uint32_t obj, const char *name) {    // its class, or one it is built on, by its run-time type information
    uint32_t vt = MEM32(obj), col = vt ? MEM32(vt - 4) : 0, hier = col ? MEM32(col + 16) : 0; if (!hier) return 0;
    uint32_t n = MEM32(hier + 8), bases = MEM32(hier + 12);
    for (uint32_t i = 0; i < n && i < 16; i++) { uint32_t b = MEM32(bases + 4 * i), td = b ? MEM32(b) : 0; const char *s = td ? (const char *)hle_ptr(td + 8) : NULL; if (s && !strcmp(s, name)) return 1; }
    return 0;
}
static int panel_shown(uint32_t form, uint32_t c) {
    uint32_t layer = MEM32(c + CTRL_LAYER); if (!layer) layer = port_call_this(LAYER_OF, form, 1, (uint32_t[]){ MEM32(c + CTRL_KEY) });
    return layer && !MEM32(layer + LAYER_HIDDEN);
}
static int why_not(uint32_t form, uint32_t c) {        // what a player could click: in the form in front, shown, its panel shown; a button not locked. 0, or 'h' hidden, 'l' locked
    if (front_form() != form || !MEM8(c + CTRL_SHOWN) || MEM8(c + CTRL_SEE_THROUGH) || !panel_shown(form, c)) return 'h';
    if (derives(c, ".?AVUIButton@@") && !MEM8(c + BUTTON_ON)) return 'l';
    return derives(c, ".?AVUICheckBox@@") && MEM8(c + CHECKBOX_OFF) ? 'l' : 0;
}
static uint32_t build_tool(uint32_t *type) { uint32_t mgr = MEM32(MANAGER), t = mgr ? MEM32(mgr + MGR_TOOL) : 0; *type = t ? MEM32(t + TOOL_TYPE) : 0; return t; }
struct seen { uint32_t front, tool, type, panel[3], overlay, shown; };    // TRACE=hotkeys: what the trace follows
static void see(struct seen *s) {
    uint32_t holder = MEM32(OVERLAYS), o = holder ? MEM32(holder) : 0;
    *s = (struct seen){ front_form(), 0, 0, { MEM32(OPEN_PANEL), MEM32(OPEN_PANEL + 4), MEM32(OPEN_PANEL + 8) }, o ? MEM32(o + OVERLAY_NOW) : 0, o ? MEM8(o + OVERLAY_SHOWN) : 0 };
    s->tool = build_tool(&s->type);
}
static struct { int action; uint32_t frame, radio; uint8_t selected; struct seen was; } pressed;   // what a press changed, a little later; a radio button and whether it was selected
static void queue_press(struct queued q) { if (n_queue < MAX_QUEUE) queue[n_queue++] = q; }

static void fired(uint32_t hk, const char *by) {    // TRACE=hotkeys: a binding of the game's table, and what it does
    char k[32], m[3][32], a[4][96]; const char *mods[3];
    for (int i = 0; i < 3; i++) mods[i] = MEM32(hk + HK_MODS + 4 * i) ? key_name(MEM32(hk + HK_MODS + 4 * i), m[i], sizeof m[i]) : NULL;
    port_log("hotkeys: frame %u, %s%s%s%s%s%s%s%s (mask %u): press %s, hold %s, release %s, fire %s, argument %08X", port_frames, by,
             mods[0] ? mods[0] : "", mods[0] ? "-" : "", mods[1] ? mods[1] : "", mods[1] ? "-" : "", mods[2] ? mods[2] : "", mods[2] ? "-" : "",
             key_name(MEM32(hk + HK_KEY), k, sizeof k), MEM32(hk + HK_MASK),
             class_of(MEM32(hk + HK_PRESS), a[0], sizeof a[0]), class_of(MEM32(hk + HK_HOLD), a[1], sizeof a[1]),
             class_of(MEM32(hk + HK_RELEASE), a[2], sizeof a[2]), class_of(MEM32(hk + HK_FIRE), a[3], sizeof a[3]), MEM32(hk + HK_ARG));
}
static uint32_t binding_of(int ai, uint32_t number) { for (size_t s = 0; s < n_slots; s++) if (slots[s].action == ai && slots[s].form == number) return slots[s].hk; return 0; }
static const char *run_by = "the Game menu"; // what asked for it, for the trace
static void run_binding(int ai) {              // an action of the game's own table, from the Game menu or a gesture: what its binding does when its key is pressed and let go (0x5AAF40), key or no key
    uint32_t front = front_form(), hk = front && !typing(front) ? binding_of(ai, MEM32(front + FORM_NUMBER)) : 0;
    if (port_trace("hotkeys")) { char by[64]; snprintf(by, sizeof by, "%s, as ", run_by); if (hk) fired(hk, by); else port_log("hotkeys: frame %u, %s: its screen isn't in front, so not run", port_frames, actions[ai].name); }
    static const int WHEN[] = { HK_PRESS, HK_RELEASE };
    for (int i = 0; hk && i < 2; i++) { uint32_t what = MEM32(hk + WHEN[i]); if (what) port_call_this(MEM32(MEM32(what) + ACT_SLOT), what, 2, (uint32_t[]){ MEM32(hk + HK_ARG), hk }); }
}
enum { MAX_OPENS = 3, MAX_WAITS = 15 };       // panels or screens opened for one press: a menu, its sub-menu, one to spare; frames to wait for one
static void press(struct queued q) {           // as a click's release on it (0x5989E0) does, with no pointer
    const struct action *a = &actions[q.action]; int trace = port_trace("hotkeys"); if (a->route == 'T') { run_binding(q.action); return; }
    uint32_t form = form_of(a->form), id = a->control, c = form ? port_call_this(CONTROL_OF, form, 1, &id) : 0;
    struct queued again = q; again.after = port_frames + 1;
    if (!form || front_form() != form) {       // its screen isn't in front: open it from the city, as a player would
        const struct action *v = a->via ? &actions[a->via - 1] : NULL; uint32_t vform = v ? form_of(v->form) : 0;
        if (q.last && q.last == a->via && q.waits < MAX_WAITS) { again.waits++; queue_press(again); return; }    // opened, but not in front yet
        if (v && vform && front_form() == vform && q.opened < MAX_OPENS) {
            if (trace) port_log("hotkeys: frame %u, %s's screen %u isn't in front: pressing %s (%s) to open it", port_frames, a->name, a->form, v->name, v->game);
            press((struct queued){ a->via - 1, MAX_OPENS, 0, 0, 0 }); again.opened++, again.waits = 0, again.last = a->via; queue_press(again); return;
        }
        if (trace) port_log("hotkeys: frame %u, %s (%s): its screen %u isn't in front, so not pressed", port_frames, a->name, a->game, a->form); return;
    }
    if (!c || MEM32(c + CTRL_ID) != id) { port_log("hotkeys: %s (%s): no such control in its form now", a->name, a->game); return; }
    int why = why_not(form, c);
    if (why == 'h' && a->opener && MEM8(c + CTRL_SHOWN) && !panel_shown(form, c)) {      // its panel is closed: open it first, as a player would
        for (int oi = a->opener - 1, depth = 0; oi >= 0 && depth < MAX_OPENS; oi = actions[oi].opener - 1, depth++) {      // up the panels to the first whose button can be clicked
            const struct action *o = &actions[oi]; uint32_t oid = o->control, oc = port_call_this(CONTROL_OF, form, 1, &oid);
            if (!oc || MEM32(oc + CTRL_ID) != oid || !MEM8(oc + CTRL_SHOWN)) break;
            if (!panel_shown(form, oc)) continue;  // its own panel is closed too: a sub-menu's button, its menu's first
            if (why_not(form, oc)) break;
            if (oi + 1 == q.last) {            // pressed already: wait for its panel, never press it twice
                if (q.waits < MAX_WAITS) again.waits++, queue_press(again); else if (trace) port_log("hotkeys: frame %u, %s (%s): its panel didn't open, so not pressed", port_frames, a->name, a->game);
                return;
            }
            if (q.opened >= MAX_OPENS) break;
            if (trace) port_log("hotkeys: frame %u, %s's panel %u is closed: pressing %s (%s) to open it", port_frames, a->name, a->group, o->name, o->game);
            press((struct queued){ oi, MAX_OPENS, 0, 0, 0 }); again.opened++, again.waits = 0, again.last = oi + 1; queue_press(again); return;
        }
    }
    if (why) { if (trace) port_log("hotkeys: frame %u, %s (%s) %s, so not pressed", port_frames, a->name, a->game, why == 'l' ? "is greyed out (locked, or nothing to do)" : "isn't shown"); return; }
    if (trace) pressed.action = q.action + 1, pressed.frame = port_frames, see(&pressed.was), pressed.radio = derives(c, ".?AVUIRadioButton@@") ? c : 0, pressed.selected = pressed.radio && MEM8(c + RADIO_SELECTED);
    call_cdecl(USED, 2, (uint32_t[]){ id, a->form });
    port_call_this(MEM32(MEM32(c) + CLICK_SLOT), c, 0, NULL);
    port_call_this(EVENT, c, 1, (uint32_t[]){ CLICKED });
    if (trace) {
        char k[96], state[64] = ""; if (derives(c, ".?AVCOPUIFMGBuildingButton@@")) { uint32_t b = MEM32(c + BUILDING_STATE); snprintf(state, sizeof state, b == 1 ? ", can be built" : b ? ", locked (state %u): the game answers as to a click" : ", locked in this scenario: a click does nothing either", b); }
        port_log("hotkeys: frame %u, pressed %s (%s, %s), at %.0f %.0f to %.0f %.0f%s", port_frames, a->name, a->game, class_of(c, k, sizeof k), MEMF(c + CTRL_RECT), MEMF(c + CTRL_RECT + 4), MEMF(c + CTRL_RECT + 8), MEMF(c + CTRL_RECT + 12), state);
    }
}
static void start(int ai, const char *by) {
    const struct action *a = &actions[ai];
    if (port_trace("hotkeys")) port_log("hotkeys: frame %u, %s: %s (%s)", port_frames, by, a->name, a->game);
    if (a->route == 'T') run_by = by;
    if (a->route == 'P' || a->route == 'T') { queue_press((struct queued){ ai, 0, 0, 0, port_frames }); return; }
    if (a->route == 'O') { port_mac_action(a->name); return; }
    for (int i = 0; i < n_holds; i++) if (holds[i].action == ai) return;
    double h, d; port_camera_angles(&h, &d); if (n_holds < MAX_HOLDS) holds[n_holds++] = (struct hold){ ai, port_seconds(), 0, h, d };
}
static void stop(int ai) {
    for (int i = 0; i < n_holds; i++) {
        if (holds[i].action != ai) continue;
        if (port_trace("hotkeys")) {
            double h, d; port_camera_angles(&h, &d); double turned = fmod(h - holds[i].heading + 540, 360) - 180;
            port_log("hotkeys: frame %u, %s let go after %.2f s: heading %.1f -> %.1f (%+.1f), %.1f -> %.1f degrees below the horizon", port_frames, actions[ai].name, holds[i].held, holds[i].heading, h, turned, holds[i].down, d);
        }
        holds[i] = holds[--n_holds]; return;
    }
}
int port_hotkeys_key(int down, unsigned vk, int repeat) {     // from main.m's pump: 1 if the key is kept from the game
    vk &= 0xFF;
    if (!down) { int ai = caught[vk] - 1; if (ai < 0) return 0; caught[vk] = 0; stop(ai); return 1; }
    if (caught[vk]) return 1;                  // held: the Mac repeats it
    if (repeat || on != 1 || !DIK_OF_VK[vk] || !pthread_main_np()) return 0;
    uint32_t front = front_form(), number = front ? MEM32(front + FORM_NUMBER) : 0;
    if (!front || typing(front)) return 0;
    int ai = bound(number, DIK_OF_VK[vk], held_mask()); if (ai < 0) return 0;
    char by[48], k[32]; chord c = { DIK_OF_VK[vk], { 0 } }; snprintf(by, sizeof by, "key %s", keys_text(&c, 1, k, sizeof k));
    caught[vk] = ai + 1; start(ai, by); return 1;
}
void port_hotkeys_let_go(void) {               // main.m: the app went to the background, where the keys' ups now go
    for (int v = 0; v < 256; v++) if (caught[v]) stop(caught[v] - 1), caught[v] = 0;
}
int port_hotkeys_do(const char *name, int down) {    // as the action's key would
    struct action *a = NULL; for (size_t i = 0; i < n_actions && !a; i++) if (!strcasecmp(actions[i].name, name)) a = &actions[i];
    if (!a) { port_log("hotkeys: do %s: no such action", name); return 0; }
    if (!dispatched(a)) { if (down) port_log("hotkeys: do %s: the game's own table runs it, by its keys", a->name); return 0; }
    if (!down) { stop((int)(a - actions)); return 1; }
    uint32_t front = front_form(), number = front ? MEM32(front + FORM_NUMBER) : 0;
    if (on != 1 || !front || !on_screen(a, number) || typing(front)) { port_log("hotkeys: do %s: not now (the map is off, its screen isn't in front, or a text field has the focus)", a->name); return 0; }
    start((int)(a - actions), "do"); return 1;
}
static void run_queue(void) {                 // the presses due; one may queue another, for a later frame
    int n = n_queue; struct queued q[MAX_QUEUE]; memcpy(q, queue, sizeof queue); n_queue = 0;
    for (int i = 0; i < n; i++) if (port_frames >= q[i].after) press(q[i]); else queue_press(q[i]);
}
void port_hotkeys_city(void) {                 // trackpad.c: the city's input step, before the game's own
    run_queue();
    double now = port_seconds();
    for (int i = 0; i < n_holds; i++) {
        struct hold *h = &holds[i]; const struct action *a = &actions[h->action];
        double dt = now - h->last; if (dt > 0.1) dt = 0.1; if (dt <= 0) continue;      // after another screen was in front, not all of that time
        h->last = now; if (port_camera_turn(a->turn * TURN_RATE * dt, a->tilt * TILT_RATE * dt)) h->held += dt;
    }
}
static void check_caught(void) {               // a dispatcher's key hides whatever else has it on its screen
    for (size_t i = 0; i < n_actions; i++) {
        const struct action *a = &actions[i]; if (!dispatched(a)) continue;
        uint32_t screens[2] = { a->form, a->via ? actions[a->via - 1].form : 0 };   // its own screen, and the one it is opened from
        for (int sc = 0; sc < 2; sc++) {
            uint32_t number = screens[sc], form = number ? form_of(number) : 0; if (!number) continue;
            for (int k = 0; k < a->n_want; k++) {
                const chord *c = &a->want[k]; char t[32]; keys_text(c, 1, t, sizeof t);
                for (size_t j = i + 1; j < n_actions; j++) {
                    const struct action *b = &actions[j]; if (!dispatched(b) || !on_screen(b, number)) continue;
                    for (int m = 0; m < b->n_want; m++) if (b->want[m].key == c->key && mask_of(&b->want[m]) == mask_of(c)) port_log("hotkeys: %s and %s both have %s on screen %u", a->name, b->name, t, number);
                }
                uint32_t layers = form ? MEM32(form + FORM_LAYERS) : 0, end = form ? MEM32(form + FORM_LAYERS + 4) : 0;
                for (uint32_t l = layers; l && l < end; l += 16) for (uint32_t b = MEM32(l + 4); b < MEM32(l + 8); b += 4) {
                    uint32_t hk = MEM32(b); if (!MEM8(hk + HK_ON) || MEM32(hk + HK_KEY) != key_object(c->key) || MEM32(hk + HK_MASK) != mask_of(c)) continue;
                    const char *what = NULL; char cls[96]; for (size_t s = 0; s < n_slots && !what; s++) if (slots[s].hk == hk) what = actions[slots[s].action].name;
                    port_log("hotkeys: %s takes %s on screen %u from the game's %s", a->name, t, number, what ? what : class_of(MEM32(hk + HK_PRESS), cls, sizeof cls));
                }
            }
        }
    }
}

// ---- the map
static int map_on(void) {
    const char *e = getenv("HOTKEYS"); if (e) return atoi(e) != 0;
    char v[16]; return !port_store_text("Mac Keys", v, sizeof v) || atoi(v) != 0;
}
static const char *menu_text(const chord *c, char *buf, size_t n) {     // "Command-Shift-S", or nothing
    char t[64]; buf[0] = 0; if (c->key) snprintf(buf, n, "Command-%s", keys_text(c, 1, t, sizeof t)); return buf;
}
static int parse_menu(const char *s, chord *out) {      // one chord with Command, or nothing; 0 if not understood
    char t[100]; snprintf(t, sizeof t, "%s", s); memset(out, 0, sizeof *out); if (!t[strspn(t, " ")]) return 1;
    char *c = strcasestr(t, "Command-"); if (!c) return 0; memmove(c, c + 8, strlen(c + 8) + 1);
    chord k[MAX_KEYS]; if (parse_keys(t, k) != 1) return 0; *out = k[0]; return 1;
}
static void read_menu(struct action *a) {      // its Command shortcut in the Game menu, the same way
    char line[100], v[300]; if (!a->in_menu) return;
    snprintf(line, sizeof line, "Mac Menu %s", a->name); a->menu = a->menu_def; chord c;
    if (!port_store_text(line, v, sizeof v) || !strcasecmp(v, "Default")) return;
    if (parse_menu(v, &c)) a->menu = c; else port_log("hotkeys: CaesarIV.ini \"%s\" = \"%s\" not understood, its default kept", line, v);
}
static void read_map(struct action *a) {       // its keys from CaesarIV.ini, or its defaults
    read_menu(a); char line[100], v[300]; snprintf(line, sizeof line, "Mac Key %s", a->name);
    memcpy(a->want, a->def, sizeof a->def); a->n_want = a->n_def;
    if (!port_store_text(line, v, sizeof v) || !strcasecmp(v, "Default")) return;     // "Default": as with no line, which the game's store can't remove
    chord k[MAX_KEYS]; int n = parse_keys(v, k);
    if (n < 0) { port_log("hotkeys: CaesarIV.ini \"%s\" = \"%s\" not understood, its defaults kept", line, v); return; }
    memcpy(a->want, k, sizeof k); a->n_want = n;
}
static void use_map(void) {
    int changed = 0; char was[100], now[100];
    for (size_t i = 0; i < n_actions; i++) {
        struct action *a = &actions[i]; read_map(a);
        if (dispatched(a) && !same(a->want, a->n_want, a->def, a->n_def)) port_log("hotkeys: %s (%s): %s", a->name, a->game, keys_text(a->want, a->n_want, now, sizeof now)[0] ? now : "no key");
        if (a->route != 'T' || same(a->want, a->n_want, a->now, a->n_now)) continue;
        keys_text(a->now, a->n_now, was, sizeof was); apply((int)i); changed++;
        port_log("hotkeys: %s: %s -> %s", a->name, was[0] ? was : "no key", keys_text(a->now, a->n_now, now, sizeof now)[0] ? now : "no key");
    }
    check_conflicts(); check_caught();
    port_log("hotkeys: the map is on, %d of the game's actions changed", changed);
}
int port_hotkeys_bind(const char *name, const char *keys) {   // as the Keys pane will: into CaesarIV.ini, and into the game's table at once
    if (!pthread_main_np() || on < 0) { port_log("hotkeys: bind %s: the game's table isn't ready", name); return 0; }
    struct action *a = NULL; for (size_t i = 0; i < n_actions && !a; i++) if (!strcasecmp(actions[i].name, name)) a = &actions[i];
    chord k[MAX_KEYS]; int n = parse_keys(keys, k); char text[100], line[100];
    if (!a || n < 0) { port_log("hotkeys: bind %s = %s: %s", name, keys, a ? "keys not understood" : "no such action"); return 0; }
    snprintf(line, sizeof line, "Mac Key %s", a->name); port_store_set_text(line, keys_text(k, n, text, sizeof text));
    port_log("hotkeys: bind %s = %s, written to CaesarIV.ini", a->name, text[0] ? text : "no key");
    memcpy(a->want, k, sizeof k); a->n_want = n;
    if (!on) { port_log("hotkeys: the map is off (Mac Keys 0), so the game's table is left as it is"); return 1; }
    apply((int)(a - actions)); check_conflicts(); check_caught();
    return 1;
}

// ---- the Keys pane (settings.m): the list, grouped as in the plan's section 2, and changes to it. On the game's thread,
// which is AppKit's. The game's controls are named by the game's own text; its table's actions, the camera's and the
// Mac window's have names of ours, since the game has none for them.
static const struct { const char *name, *title; } TITLES[] = {
    { "PauseGame", "Pause and resume" }, { "DecreaseSpeed", "Slower" }, { "IncreaseSpeed", "Faster" },
    { "ScrollUp", "Scroll up" }, { "ScrollDown", "Scroll down" }, { "ScrollLeft", "Scroll left" }, { "ScrollRight", "Scroll right" },
    { "ZoomIn", "Zoom in" }, { "ZoomOut", "Zoom out" }, { "TurnLeft", "Turn left (held)" }, { "TurnRight", "Turn right (held)" },
    { "TiltUp", "Tilt up (held)" }, { "TiltDown", "Tilt down (held)" }, { "ReturnToHome", "Back to the start view" },
    { "EnableMouseMovement", "Turn with the mouse (held)" }, { "FollowUnitWatchZoom", "Follow the walker, zoomed in" },
    { "FollowUnitNoWatchNoZoom", "Follow the walker" }, { "FollowUnitNoWatchZoom", "Follow the walker, zooming in" },
    { "ToggleOverlay", "Last overlay on and off" }, { "DisplayAdvisorChief", "Chief advisor" },
    { "AdminReport", "Selected building: workers" }, { "PeopleReport", "Selected building: people" }, { "ResourcesReport", "Selected building: goods" },
    { "DisplayOptions", "Options" }, { "CloseWindow", "Close or cancel" }, { "DisplayScenIntro", "Briefing" }, { "ShowPreviousMessages", "Message log" },
    { "DisplayEmpireLevel", "Empire map" }, { "DisplayCityLevel", "Back to the city" }, { "ToggleMainGameUI", "Hide the panels" }, { "DisplayChat", "Chat" },
    { "QuickSave", "Quick save" }, { "QuickLoad", "Quick load" }, { "AutoLoad", "Load the last autosave" },
    { "SelectNextInFamily", "Next building of the same kind" }, { "SelectHome", "Home of the selected walker" },
    { "UnconstrainDrag", "Free a drag's shape (held)" }, { "KillAllUnits", "Remove all soldiers" }, { "KillAllSelectedUnits", "Remove the selected soldiers" },
    { "TakeSnapshot", "Picture" }, { "TakeNoUISnapshot", "Picture without the interface" }, { "TakeCitySnapshot", "Picture of the city" },
    { "ExitEditor", "Leave the editor" }, { "LoadTriggersOnly", "Load the triggers only" }, { "SaveTriggersOnly", "Save the triggers only" },
    { "FullScreen", "Full screen" }, { "TrackpadControls", "Trackpad controls on and off" },
};
static const struct { const char *title; const char *const members[24]; } GROUPS[] = {      // the controls by form/number; a build or overlay menu opens to its own
    { "Game speed", { "PauseGame", "11/400", "11/402", "11/401", "11/403", "DecreaseSpeed", "IncreaseSpeed" } },
    { "Camera", { "ScrollUp", "ScrollDown", "ScrollLeft", "ScrollRight", "ZoomIn", "ZoomOut", "TurnLeft", "TurnRight", "TiltUp", "TiltDown", "ReturnToHome",
        "EnableMouseMovement", "FollowUnitWatchZoom", "FollowUnitNoWatchNoZoom", "FollowUnitNoWatchZoom" } },
    { "Build tools", { "11/316", "11/89", "11/166", "11/229", "11/798" } },
    { "Build menus", { "11/91", "11/93", "11/95", "11/97", "11/98", "11/799", "11/800", "11/801", "11/802", "11/803", "11/804" } },
    { "Overlays", { "11/870", "ToggleOverlay", "11/871", "11/872", "11/873", "11/874", "11/875", "11/876", "11/877", "11/878", "11/879", "11/880" } },
    { "Advisors and reports", { "DisplayAdvisorChief", "11/86", "42/1", "42/2", "42/3", "42/4", "42/5", "42/6", "42/7", "42/8", "42/9", "42/10", "42/11", "42/12",
        "AdminReport", "PeopleReport", "ResourcesReport" } },
    { "Panels and windows", { "11/24", "DisplayOptions", "CloseWindow", "DisplayScenIntro", "ShowPreviousMessages", "11/87", "DisplayEmpireLevel", "11/90",
        "DisplayCityLevel", "ToggleMainGameUI", "DisplayChat", "11/889" } },
    { "Saving", { "QuickSave", "QuickLoad", "AutoLoad", "28/7", "28/5" } },
    { "Selection and soldiers", { "SelectNextInFamily", "SelectHome", "UnconstrainDrag", "KillAllUnits", "KillAllSelectedUnits" } },
    { "Editing", { "11/538" } },
    { "Pictures", { "TakeSnapshot", "TakeNoUISnapshot", "TakeCitySnapshot" } },
    { "Mac window", { "FullScreen", "TrackpadControls" } },
};
static int action_named(const char *name) { for (size_t i = 0; i < n_actions; i++) if (!strcasecmp(actions[i].name, name)) return (int)i; return -1; }
int port_hotkeys_find(const char *name) { return action_named(name); }
static const char *title_of(const struct action *a, char *buf, size_t n) {
    if (a->route == 'P' && a->title[0]) return a->title;
    const char *name = a->name, *where = NULL; char screen[32];
    if (!strncmp(name, "Editor ", 7)) name += 7, where = "in the editor";
    else if (!strncmp(name, "Screen ", 7)) { unsigned f = (unsigned)atoi(name + 7); name = strchr(name + 7, ' ') ? strchr(name + 7, ' ') + 1 : name; snprintf(screen, sizeof screen, f == 7 ? "on the empire map" : "on screen %u", f); where = screen; }
    const char *t = name; for (size_t i = 0; i < sizeof TITLES / sizeof *TITLES; i++) if (!strcmp(TITLES[i].name, name)) t = TITLES[i].title;
    if (where) snprintf(buf, n, "%s, %s", t, where); else snprintf(buf, n, "%s", t);
    return buf;
}
static int locked(const struct action *a) {    // a building the scenario doesn't allow, or doesn't show: greyed in the pane
    if (a->route != 'P' || a->type != 1012) return 0;
    uint32_t form = form_of(a->form), id = a->control, c = form ? port_call_this(CONTROL_OF, form, 1, &id) : 0;
    if (!c || MEM32(c + CTRL_ID) != id || !derives(c, ".?AVCOPUIFMGBuildingButton@@")) return 0;
    if (!MEM8(c + CTRL_SHOWN)) return 1;
    // its state is set only when its panel opens, so ask the rule its refresh asks, which changes nothing
    uint32_t rules = port_call_this(BUILD_RULES, 0, 0, NULL), b = rules ? MEM32(rules + 8) : 0, e = rules ? MEM32(rules + 12) : 0, none = port_call_this(NO_TYPE, 0, 0, NULL);
    if (!b || e - b < 8 || (none && MEM32(c + BUILDING_TYPE) == MEM32(none))) return 0;
    uint32_t rule = MEM32(b + 4); return rule && port_call_this(MEM32(MEM32(rule) + 4), rule, 1, (uint32_t[]){ c + BUILDING_TYPE }) != 1;
}
static int in_pane(int ai) {                   // listed by a group, or under a listed menu
    for (size_t g = 0; g < sizeof GROUPS / sizeof *GROUPS; g++) for (int m = 0; GROUPS[g].members[m]; m++) if (!strcasecmp(GROUPS[g].members[m], actions[ai].name)) return 1;
    return 0;
}
static int child_of(const struct action *c, int parent) {      // a building of a build menu, or an entry of an overlay's sub-menu: its own text, opened by it
    return c->route == 'P' && c->opener == parent + 1 && c->from_text && !in_pane((int)(c - actions));
}
static void row(struct port_key_row *r, int ai, int depth) {
    const struct action *a = &actions[ai]; char t[96]; memset(r, 0, sizeof *r);
    r->action = ai, r->depth = depth; snprintf(r->title, sizeof r->title, "%s", title_of(a, t, sizeof t)); snprintf(r->name, sizeof r->name, "%s", a->name);
    for (int k = 0; k < 2 && k < a->n_want; k++) keys_text(&a->want[k], 1, r->keys[k], sizeof r->keys[k]);
    r->held = a->held; r->menu = a->in_menu; if (a->in_menu) menu_text(&a->menu, r->keys[2], sizeof r->keys[2]);
    r->n_keys = a->n_want; r->changed = !same(a->want, a->n_want, a->def, a->n_def) || memcmp(&a->menu, &a->menu_def, sizeof a->menu); r->locked = locked(a);
    for (size_t i = 0; i < n_actions; i++) if (child_of(&actions[i], ai)) r->children++;
}
int port_hotkeys_pane(struct port_key_row *out, int max) {      // the rows: a group's title (action -1), its actions, each menu's own under it (depth 1)
    int n = 0; char *placed = calloc(n_actions ? n_actions : 1, 1);
    for (size_t g = 0; g < sizeof GROUPS / sizeof *GROUPS; g++) {
        if (n < max) memset(&out[n], 0, sizeof *out), out[n].action = -1, snprintf(out[n].title, sizeof out[n].title, "%s", GROUPS[g].title), n++;
        for (int m = 0; GROUPS[g].members[m]; m++) {
            int ai = action_named(GROUPS[g].members[m]); if (ai < 0 || placed[ai]) continue;
            placed[ai] = 1; if (n < max) row(&out[n++], ai, 0);
            for (size_t c = 0; c < n_actions; c++) if (child_of(&actions[c], ai) && !placed[c]) { placed[c] = 1; if (n < max) row(&out[n++], (int)c, 1); }
        }
    }
    int other = n;                             // the game's actions on other screens, the editor's among them
    for (size_t i = 0; i < n_actions; i++) {
        if (placed[i] || (actions[i].route != 'T' && same(actions[i].want, actions[i].n_want, actions[i].def, actions[i].n_def))) continue;     // and any other control given a key in CaesarIV.ini
        if (n == other && n < max) memset(&out[n], 0, sizeof *out), out[n].action = -1, snprintf(out[n].title, sizeof out[n].title, "Other screens, the scenario editor and other controls"), n++;
        placed[i] = 1; if (n < max) row(&out[n++], (int)i, 0);
    }
    free(placed); return n;
}
int port_hotkeys_ready(void) { return known && on >= 0; }
int port_hotkeys_enabled(void) { return on == 1; }
static int shares_screen(const struct action *a, const struct action *b) {     // a key of one would hide the other's
    if (a->route == 'O' || b->route == 'O') return 1;
    uint32_t sa[MAX_FORMS + 2], sb[MAX_FORMS + 2]; int na = 0, nb = 0;
    const struct action *x[2] = { a, b }; uint32_t *out[2] = { sa, sb }; int *cnt[2] = { &na, &nb };
    for (int i = 0; i < 2; i++) {
        if (x[i]->route == 'T') for (int f = 0; f < x[i]->n_forms; f++) out[i][(*cnt[i])++] = x[i]->forms[f];
        else { out[i][(*cnt[i])++] = x[i]->form; if (x[i]->via) out[i][(*cnt[i])++] = actions[x[i]->via - 1].form; }
    }
    for (int i = 0; i < na; i++) for (int j = 0; j < nb; j++) if (sa[i] == sb[j]) return 1;
    return 0;
}
static int write_keys(int ai, const chord *k, int n) {          // into CaesarIV.ini and the game, as bind does
    char text[100]; keys_text(k, n, text, sizeof text); return port_hotkeys_bind(actions[ai].name, text);
}
static uint16_t char_of(uint8_t dik) {         // the character a Mac menu shows for a key, or 0 if it has none (the keypad, Pause, a modifier)
    static const struct { uint8_t dik; uint16_t c; } NAMED[] = { { 0x01, 0x1B }, { 0x0E, 8 }, { 0x0F, 9 }, { 0x1C, 13 }, { 0x39, ' ' }, { 0x57, 0xF70E }, { 0x58, 0xF70F },
        { 0xC7, 0xF729 }, { 0xC8, 0xF700 }, { 0xC9, 0xF72C }, { 0xCB, 0xF702 }, { 0xCD, 0xF703 }, { 0xCF, 0xF72B }, { 0xD0, 0xF701 }, { 0xD1, 0xF72D }, { 0xD3, 0xF728 } };
    const char *n = DIK_NAME[dik]; if (n && !n[1]) return (uint16_t)tolower((unsigned char)n[0]);
    if (dik >= 0x3B && dik <= 0x44) return (uint16_t)(0xF704 + dik - 0x3B);      // F1 to F10
    for (size_t i = 0; i < sizeof NAMED / sizeof *NAMED; i++) if (NAMED[i].dik == dik) return NAMED[i].c;
    return 0;
}
static int the_macs(const chord *c) {          // a Command chord the Mac or the port's other menus use
    static const struct { uint8_t dik, mask; } TAKEN[] = { { 0x33, 0 }, { 0x10, 0 }, { 0x10, 2 }, { 0x23, 0 }, { 0x23, 4 }, { 0x32, 0 }, { 0x0F, 0 }, { 0x0F, 1 }, { 0x39, 0 }, { 0x39, 4 },
        { 0x29, 0 }, { 0x29, 1 }, { 0x04, 1 }, { 0x05, 1 }, { 0x06, 1 }, { 0x04, 3 }, { 0x05, 3 }, { 0x01, 4 }, { 0x21, 2 } };     // , Q H M Tab Space ` 3 4 5 Escape F
    for (size_t i = 0; i < sizeof TAKEN / sizeof *TAKEN; i++) if (TAKEN[i].dik == c->key && TAKEN[i].mask == mask_of(c)) return 1;
    return 0;
}
static int write_menu(int ai, const chord *c) {
    struct action *a = &actions[ai]; char line[100], t[64]; snprintf(line, sizeof line, "Mac Menu %s", a->name); port_store_set_text(line, menu_text(c, t, sizeof t)); a->menu = *c;
    port_log("hotkeys: %s's shortcut in the Game menu = %s, written to CaesarIV.ini", a->name, t[0] ? t : "none"); return 1;
}
static int record_menu(int ai, const char *key, int answer, char *who, size_t n) {      // as port_hotkeys_record, for the Game menu's shortcut
    const struct action *a = &actions[ai]; chord c;
    if (!a->in_menu) { if (who) snprintf(who, n, "only the Game menu's items have shortcuts"); return 0; }
    if (!parse_menu(key, &c)) { if (who) snprintf(who, n, "\"%s\" isn't a key with Command", key); return 0; }
    if (c.key && !char_of(c.key)) { if (who) snprintf(who, n, "a menu can't have %s", key); return 0; }
    if (c.key && the_macs(&c)) { if (who) snprintf(who, n, "%s belongs to the Mac or to another menu", key); return 0; }
    for (size_t j = 0; c.key && j < n_actions; j++) {
        struct action *b = &actions[j]; if ((int)j == ai || !b->in_menu || memcmp(&b->menu, &c, sizeof c)) continue;
        char t[96]; if (who) snprintf(who, n, "%s", title_of(b, t, sizeof t));
        if (answer <= 0) { port_log("hotkeys: Keys pane: %s for %s: %s has it, %s", key, a->name, b->name, answer ? "asking" : "cancelled"); return 2; }
        write_menu((int)j, &(chord){ 0 });
    }
    return write_menu(ai, &c);
}
// A key recorded for an action's first (0) or second (1) key, or for its shortcut in the Game menu (2, "Command-S"); "" clears it. answer: -1 ask, 0 cancel, 1 take it from the
// action that has it. Returns 1 done; 2 another action on the same screen has it (who names it, nothing changed); 0 refused (who says why).
int port_hotkeys_record(int ai, int slot, const char *key, int answer, char *who, size_t n) {
    if (who && n) *who = 0;
    if (ai < 0 || (size_t)ai >= n_actions || slot < 0 || slot > 2) { if (who) snprintf(who, n, "no such action"); return 0; }
    if (!port_hotkeys_ready()) { if (who) snprintf(who, n, "the game's keys aren't loaded yet"); return 0; }
    if (slot == 2) return record_menu(ai, key, answer, who, n);
    struct action *a = &actions[ai]; chord k[MAX_KEYS], c; int nk = a->n_want; memcpy(k, a->want, sizeof k);
    if (!*key) {                               // cleared
        if (slot >= nk) return 1;
        memmove(&k[slot], &k[slot + 1], sizeof *k * (size_t)(nk - slot - 1)); nk--;
        port_log("hotkeys: Keys pane: %s's key %d cleared", a->name, slot + 1); return write_keys(ai, k, nk);
    }
    if (parse_keys(key, &c) != 1) { if (who) snprintf(who, n, "\"%s\" isn't a key the game knows", key); return 0; }
    for (int i = 0; i < nk; i++) if (i != slot && !memcmp(&k[i], &c, sizeof c)) { if (who) snprintf(who, n, "%s already has it", a->name); return 0; }
    for (size_t j = 0; j < n_actions; j++) {   // another action on a screen this one shares
        struct action *b = &actions[j]; if ((int)j == ai || !shares_screen(a, b)) continue;
        int at = -1; for (int i = 0; i < b->n_want; i++) if (!memcmp(&b->want[i], &c, sizeof c)) at = i;
        if (at < 0) continue;
        char t[96]; if (who) snprintf(who, n, "%s", title_of(b, t, sizeof t));
        if (answer < 0) { port_log("hotkeys: Keys pane: %s for %s: %s has it, asking", key, a->name, b->name); return 2; }
        if (!answer) { port_log("hotkeys: Keys pane: %s for %s: cancelled, %s keeps it", key, a->name, b->name); return 2; }
        chord kb[MAX_KEYS]; int nb = b->n_want; memcpy(kb, b->want, sizeof kb); memmove(&kb[at], &kb[at + 1], sizeof *kb * (size_t)(nb - at - 1)); nb--;
        port_log("hotkeys: Keys pane: %s taken from %s for %s", key, b->name, a->name); write_keys((int)j, kb, nb);
    }
    if (slot < nk) k[slot] = c; else if (nk < MAX_KEYS) k[nk++] = c;
    port_log("hotkeys: Keys pane: %s's key %d = %s", a->name, slot + 1, key); return write_keys(ai, k, nk);
}
static int reset(int ai, int say) {            // "Default" in CaesarIV.ini, since the game's store can't drop a line; its defaults at once
    struct action *a = &actions[ai]; char line[100], v[300]; snprintf(line, sizeof line, "Mac Key %s", a->name);
    int had = port_store_text(line, v, sizeof v) && strcasecmp(v, "Default");
    if (had) { port_store_set_text(line, "Default"); memcpy(a->want, a->def, sizeof a->def); a->n_want = a->n_def; if (on == 1) apply(ai); }
    snprintf(line, sizeof line, "Mac Menu %s", a->name);
    if (a->in_menu && port_store_text(line, v, sizeof v) && strcasecmp(v, "Default")) had = 1, port_store_set_text(line, "Default"), a->menu = a->menu_def;
    if (!had) return 0;
    if (say) port_log("hotkeys: Keys pane: %s reset to its defaults", a->name);
    return 1;
}
void port_hotkeys_reset(int ai) { if (port_hotkeys_ready() && ai >= 0 && (size_t)ai < n_actions && reset(ai, 1) && on == 1) check_conflicts(), check_caught(); }
int port_hotkeys_restore_all(void) {           // every action to its defaults
    if (!port_hotkeys_ready()) return 0;
    int n = 0; for (size_t i = 0; i < n_actions; i++) n += reset((int)i, 0);
    if (on == 1) check_conflicts(), check_caught();
    port_log("hotkeys: Keys pane: Restore Defaults, %d actions back to their defaults", n); return n;
}
void port_hotkeys_enable(int yes) {            // "Use hotkeys": Mac Keys in CaesarIV.ini, at once
    if (!port_hotkeys_ready() || yes == (on == 1)) return;
    port_store_set_text("Mac Keys", yes ? "1" : "0");
    if (getenv("HOTKEYS")) port_log("hotkeys: Keys pane: Mac Keys %d written, but HOTKEYS=%s overrules it", yes, getenv("HOTKEYS"));
    if (yes) { on = 1; use_map(); return; }
    for (size_t i = 0; i < n_actions; i++) {   // the game's table as shipped, and nothing caught
        struct action *a = &actions[i]; if (a->route != 'T') continue;
        memcpy(a->want, a->ship, sizeof a->ship); a->n_want = a->n_ship; apply((int)i); read_map(a);      // the table as shipped; the pane still shows the map
    }
    on = 0; n_queue = 0; n_holds = 0; memset(caught, 0, sizeof caught);
    port_log("hotkeys: Keys pane: the map is off, the game's own keys as shipped");
}
const char *port_hotkeys_name_key(unsigned vk, int control, int shift, int option, char *out, size_t n) {    // a recorded key's name, or NULL if the game has no such key
    uint8_t dik = vk < 256 ? DIK_OF_VK[vk] : 0; if (!dik || !DIK_NAME[dik]) return NULL;
    chord c = { dik, { control ? 0xE0 : 0, shift ? 0xE1 : 0, option ? 0xE2 : 0 } }; tidy(&c); return keys_text(&c, 1, out, n);
}
const char *port_hotkeys_name_modifier(unsigned dik, char *out, size_t n) {   // a modifier alone: Left Control and the like
    if (dik > 255 || !DIK_NAME[dik]) return NULL; snprintf(out, n, "%s", DIK_NAME[dik]); return out;
}

// ---- the Game menu (gamemenu.m). Its items run the same actions as the keys do, also with the map off
static int can_run(int ai) {                   // now, as a key or a click could
    const struct action *a = &actions[ai]; uint32_t front = front_form(), number = front ? MEM32(front + FORM_NUMBER) : 0;
    if (!front || typing(front)) return 0;
    if (a->route == 'T') return binding_of(ai, number) != 0;
    if (a->route != 'P' || !on_screen(a, number)) return 0;
    if (a->form != number) a = &actions[a->via - 1];     // on the options: the city's button for them
    uint32_t id = a->control, c = port_call_this(CONTROL_OF, front, 1, &id);
    return c && MEM32(c + CTRL_ID) == id && !why_not(front, c);
}
int port_hotkeys_menu(const char *name, struct port_menu_state *st) {      // how its item is now; 0 if the game's keys aren't loaded yet
    memset(st, 0, sizeof *st); int ai = action_named(name); if (!port_hotkeys_ready() || ai < 0) return 0;
    const struct action *a = &actions[ai]; st->can = can_run(ai);
    uint32_t mgr = MEM32(MANAGER), city = mgr ? MEM32(mgr + MGR_CITY) : 0, root = MEM32(PAUSE_CHAIN), p1 = root ? MEM32(root + 0x34) : 0, p2 = p1 ? MEM32(p1 + 0x15C) : 0;
    int speed = a->form != CITY ? -1 : a->control == 402 ? 0 : a->control == 401 ? 1 : a->control == 403 ? 2 : -1;
    st->on = !strcmp(a->name, "PauseGame") ? p2 && MEM8(p2 + 0x11C) : speed >= 0 && city && p2 && (int)MEM32(city + CITY_SPEED) == speed;
    const chord *c = a->menu.key ? &a->menu : on == 1 ? (a->n_want ? &a->want[0] : NULL) : a->route == 'T' && a->n_now ? &a->now[0] : NULL;     // with the map off, the game's keys as shipped
    if (c && char_of(c->key)) st->key = char_of(c->key), st->mods = mask_of(c) | (a->menu.key ? 8u : 0);
    return 1;
}
int port_hotkeys_menu_run(const char *name) {
    int ai = action_named(name); if (!pthread_main_np() || !port_hotkeys_ready() || ai < 0) return 0;
    const struct action *a = &actions[ai];
    if (!can_run(ai)) { if (port_trace("hotkeys")) port_log("hotkeys: frame %u, Game menu: %s (%s): not now", port_frames, a->name, a->game); return 0; }
    start(ai, "the Game menu"); return 1;
}
int port_hotkeys_once(const char *name) { int ai = action_named(name); return ai >= 0 && !actions[ai].held; }
int port_hotkeys_run(const char *name, const char *by) {      // a gesture's action, as its key would: its panel or screen is opened for it
    int ai = action_named(name); if (!pthread_main_np() || !port_hotkeys_ready() || ai < 0 || actions[ai].held) return 0;
    uint32_t front = front_form(), number = front ? MEM32(front + FORM_NUMBER) : 0; const struct action *a = &actions[ai];
    if (!front || typing(front) || (a->route == 'T' ? !binding_of(ai, number) : !on_screen(a, number))) { if (port_trace("hotkeys")) port_log("hotkeys: frame %u, %s: %s (%s): not now", port_frames, by, a->name, a->game); return 0; }
    start(ai, by); return 1;
}
const char *port_hotkeys_menu_match(unsigned key, unsigned mods) {      // the item whose Command shortcut this is (its character; 1 Shift, 2 Control, 4 Option), or NULL
    for (size_t i = 0; i < n_actions && port_hotkeys_ready(); i++) if (actions[i].in_menu && actions[i].menu.key && char_of(actions[i].menu.key) == key && mask_of(&actions[i].menu) == mods) return actions[i].name;
    return NULL;
}

// ---- TRACE=hotkeys: each binding that fires, each change of the form in front, each control pressed
static void check(void) {                      // the game's own check, on the same stack frame; then say what fired
    uint32_t hk = g_ecx;
    recomp_lookup(HOTKEY_CHECK)();
    if (!(g_eax & 0xFF)) return;
    static uint32_t last, last_frame;          // a key held down fires each frame: say it once
    int again = hk == last && port_frames - last_frame <= 2; last = hk, last_frame = port_frames;
    if (!again) fired(hk, "");
}
static void trace_settings(void) {
    char v[200];
    port_log("hotkeys: \"Starting Keyboard Layout\" now %u (0: the city's layer 0 keys, 1: layer 1, 2: both)", MEM32(LAYOUT));
    if (port_store_text("Mac Keys", v, sizeof v)) port_log("hotkeys: CaesarIV.ini \"Mac Keys\" = \"%s\"", v); else port_log("hotkeys: CaesarIV.ini has no \"Mac Keys\"");
    size_t t = 0, p = 0, c = 0; for (size_t i = 0; i < n_actions; i++) actions[i].route == 'T' ? t++ : actions[i].route == 'P' ? p++ : c++;
    port_log("hotkeys: %zu bindings in the game's table, %zu found live; %zu of the game's actions, %zu controls to press, %zu for the camera", n_records, n_slots, t, p, c);
}
static void trace_frame(void) {
    uint32_t mgr = MEM32(MANAGER); if (!mgr) return;
    uint32_t front = front_form();
    static uint32_t was_front, was_held; char a[96], b[96];
    if (front != was_front) {                  // a dialog or panel form in front of the city takes the keys and clicks
        was_front = front;
        if (front) port_log("hotkeys: frame %u, front form %u (%s)%s", port_frames, MEM32(front + FORM_NUMBER), class_of(front, a, sizeof a), front == MEM32(mgr + MGR_CITY) ? ", the city" : "");
    }
    uint32_t city = MEM32(mgr + MGR_CITY), root = MEM32(PAUSE_CHAIN), p1 = root ? MEM32(root + 0x34) : 0, p2 = p1 ? MEM32(p1 + 0x15C) : 0;
    static int was_speed = -1, was_paused = -1; int speed = city ? (int)MEM32(city + CITY_SPEED) : -1, paused = p2 ? MEM8(p2 + 0x11C) : -1;
    if (city && p2 && (speed != was_speed || paused != was_paused))
        was_speed = speed, was_paused = paused, port_log("hotkeys: frame %u, game speed %d (0 Slow, 1 Normal, 2 Fast)%s", port_frames, speed, paused ? ", paused" : "");
    struct seen now; see(&now); static struct seen was;
    if (now.tool != was.tool || now.type != was.type) port_log("hotkeys: frame %u, build tool %s, building type %08X", port_frames, now.tool ? class_of(now.tool, a, sizeof a) : "none", now.tool ? now.type : 0);
    if (memcmp(now.panel, was.panel, sizeof now.panel)) port_log("hotkeys: frame %u, open panels %08X %08X %08X (build, overlay's, overlay menu)", port_frames, now.panel[0], now.panel[1], now.panel[2]);
    if (now.overlay != was.overlay || now.shown != was.shown) {
        const char *name = now.overlay == 0x811C9DC5u ? "none" : NULL; for (int i = 0; i < n_overlay_names && !name; i++) if (overlay_names[i].hash == now.overlay) name = overlay_names[i].name;
        port_log("hotkeys: frame %u, overlay %s%s", port_frames, name ? name : "(not named)", now.shown ? ", shown" : "");
    }
    was = now;
    if (pressed.action && port_frames - pressed.frame >= 20) {
        if (!memcmp(&now, &pressed.was, sizeof now) && !(pressed.radio && !pressed.selected && MEM8(pressed.radio + RADIO_SELECTED))) port_log("hotkeys: frame %u, %s (%s) changed nothing the trace follows: the screen in front, the build tool, the panels, the overlay, or a radio button selected", port_frames, actions[pressed.action - 1].name, actions[pressed.action - 1].game);
        pressed.action = 0;
    }
    uint32_t held = front ? MEM32(front + FORM_HELD) : 0;
    if (held != was_held && (was_held = held))
        port_log("hotkeys: frame %u, pressed in form %u (%s): control %u, key %u \"%s\" (%s)", port_frames, MEM32(front + FORM_NUMBER), class_of(front, b, sizeof b),
                 MEM32(held + CTRL_ID), MEM32(held + CTRL_KEY), control_name(MEM32(held + CTRL_KEY)), class_of(held, a, sizeof a));
}

void port_hotkeys_frame(void) {                // from main.m's pump, each frame
    if (!known || !pthread_main_np()) return;
    if (on < 0 && MEM32(0xD1CECC) && MEM32(0xD1CEF0) && MEM32(MANAGER) && find_bindings()) {    // the settings store has its keys, and the game has loaded its table
        on = map_on(); port_gestures_load();
        if (port_trace("hotkeys")) trace_settings();
        if (on) use_map(); else { for (size_t i = 0; i < n_actions; i++) read_map(&actions[i]);      // for the Keys pane, which shows the map while it is off
            port_log("hotkeys: the map is off (%s), the game's own keys as shipped", getenv("HOTKEYS") ? "HOTKEYS" : "Mac Keys 0"); }
    }
    uint32_t front = on >= 0 && n_queue ? front_form() : 0;
    if (front && MEM32(front + FORM_NUMBER) != CITY) run_queue();      // with another screen in front, from here: the city's input step doesn't run
    if (port_trace("hotkeys")) trace_frame();
}

const win32hle_shim port_hotkeys[] = { { "Hotkeys::Check", check }, { 0, 0 } };
void port_hotkeys_init(void) {                 // after the game is loaded
    if (MEM32(HOTKEY_CHECK_SLOT) != HOTKEY_CHECK) { port_log("hotkeys: not the game's version we know, its own keys left as they are"); return; }
    known = 1; read_table(); read_language(); read_controls(); read_events(); make_actions();
    if (port_trace("hotkeys")) MEM32(HOTKEY_CHECK_SLOT) = hle_resolve("Hotkeys::Check");
}
