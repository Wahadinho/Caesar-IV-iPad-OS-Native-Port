// Game functions done by host code, for speed. RECOMP_OVERRIDE (port/patch_runtime.py) enters them at the start of the
// translated function, which runs as before when port_fast_off is set. FAST=0 turns them all off; FAST=check runs the
// game's own function after ours, every time, and logs any difference.
//
// 0x479110, the game's case-blind string hash. h starts as the seed, then for each UTF-16 unit c of the string
// h = h * 0x01000193 ^ towlower(c) (FNV-1). The game names its constants, goals and much else by it, and looks
// them up while its people think. In Roma et Nero at Normal speed that was 9% of the main thread: the C runtime's
// towlower finds the thread's locale through four Windows calls (GetLastError, TlsGetValue, FlsGetValue,
// SetLastError) for every character. In the "C" locale towlower changes only A to Z. The game never sets another
// locale; if one were set, the game's own function would run.
#include "port.h"

int port_fast_off;
static int check;
static uint64_t checked, differ;
enum { HASH = 0x00479110, PTLOCINFO = 0x00B458C0 };      // the C runtime's global locale; its LC_CTYPE handle is at +0x14, 0 for "C"

__attribute__((constructor)) static void fast_init(void) {
    const char *e = getenv("FAST");
    if (e && !strcmp(e, "check")) check = 1;
    else if (e && atoi(e) <= 0) port_fast_off = 1;
}

static uint32_t game_hash(uint32_t s, uint32_t seed) {
    uint32_t a[2] = { s, seed };
    port_fast_off = 1; uint32_t h = hle_call_guest(HASH, 2, a); port_fast_off = 0;
    return h;
}
uint32_t port_hash_lower(uint32_t s, uint32_t seed) {
    if (MEM32(MEM32(PTLOCINFO) + 0x14)) return game_hash(s, seed);
    uint32_t h = seed;
    for (uint32_t p = s, c; (c = MEM16(p)); p += 2) h = h * 0x01000193u ^ (c - 'A' < 26u ? c + 32 : c);
    if (check) {
        uint32_t g = game_hash(s, seed); checked++;
        if (g != h && differ++ < 10) {
            char t[64]; int n = 0;
            for (uint32_t p = s, c; n < 60 && (c = MEM16(p)); p += 2) t[n++] = c < 128 ? (char)c : '?';
            t[n] = 0; port_log("fast: the hash of \"%s\" (seed %08X) is %08X here, %08X in the game", t, seed, h, g);
        }
        if (checked % 200000 == 0) port_log("fast check so far: %llu hashes compared with the game's: %llu differ", (unsigned long long)checked, (unsigned long long)differ);
        return g;
    }
    return h;
}
