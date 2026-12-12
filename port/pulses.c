// TRACE=pulses: what the simulation thinks each frame (stage 1 of docs/plan-60fps-big-city.md).
//
// The game's pulsers (TPulser) keep their units on a wheel of buckets. Each call to a pulser's slot 1 runs
// one bucket: every unit in it thinks (the unit's own slot 1), and is put back on the wheel. Route searches
// start in the path goals' slot 16, and the path finders' slot 12 is where they go on. All of these are
// reached through the classes' tables, so we count and time them by pointing those table entries at shims
// here, which call the game's own function. No game code changes. Every PULSES_EVERY frames (600) the log
// gets the averages per frame.
#include "port.h"
#include <time.h>
extern uint32_t port_frames;                    // d3d9.c: frames presented

enum {
    PULSER = 0x0099BF14, BUCKET = 0x00563D60,      // TPulser's table and its slot 1, "run one bucket"
    RDATA = 0x996000, RDATA_END = 0xB36000, DATA_END = 0xD2B000,
    MOST = 1 << 13,
};
static const uint32_t SEARCH_START[] = { 0x743D10, 0x744430, 0x744EF0, 0x746AA0, 0x74AD80, 0x74C1C0, 0x74DAE0 };   // the 7 path goals' slot 16
enum { FINDER_STEP = 0x6EF920 };               // the path finders' slot 12

typedef struct { uint32_t vt, slot, orig; char name[48]; uint64_t calls, ns, w_calls, w_ns; } hook_t;
static hook_t hooks[MOST]; static int nhooks;
static int32_t index_of[MOST * 2];             // open addressing on (vt, slot): hooks index + 1
static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
static uint32_t key(uint32_t vt, uint32_t slot) { return (vt * 2654435761u ^ slot * 40503u) & (MOST * 2 - 1); }
static hook_t *find(uint32_t vt, uint32_t slot) {
    for (uint32_t k = key(vt, slot);; k = (k + 1) & (MOST * 2 - 1)) {
        int32_t i = index_of[k];
        if (!i) return NULL;
        if (hooks[i - 1].vt == vt && hooks[i - 1].slot == slot) return &hooks[i - 1];
    }
}

// The class a table belongs to, from the game's RTTI: the table's -1 entry is its "complete object locator".
static int is_locator(uint32_t col) {
    if (col < RDATA || col >= RDATA_END || MEM32(col) != 0) return 0;
    uint32_t td = MEM32(col + 12);
    return td >= RDATA && td < DATA_END && (!strncmp((const char *)hle_ptr(td + 8), ".?AV", 4) || !strncmp((const char *)hle_ptr(td + 8), ".?AU", 4));
}
static int is_slot(uint32_t p, uint32_t slot) {    // p is entry `slot` of a table: a locator before its start, none in between
    if (!is_locator(MEM32(p - slot * 4 - 4))) return 0;
    for (uint32_t q = p - slot * 4 + 4; q <= p; q += 4) if (is_locator(MEM32(q - 4))) return 0;
    return 1;
}
static int class_name(uint32_t vt, char *out, size_t n) {
    uint32_t col = MEM32(vt - 4);
    if (!is_locator(col)) return 0;
    uint32_t td = MEM32(col + 12);
    if (td < RDATA || td >= DATA_END) return 0;
    const char *s = (const char *)hle_ptr(td + 8);
    if (strncmp(s, ".?AV", 4) && strncmp(s, ".?AU", 4)) return 0;
    s += 4; size_t i = 0;
    while (s[i] && s[i] != '@' && i + 1 < n) out[i] = s[i], i++;
    out[i] = 0; return 1;
}

static uint32_t shim_of_slot(uint32_t slot);
static hook_t *hook(uint32_t vt, uint32_t slot) {
    hook_t *h = find(vt, slot);
    if (h) return h;
    if (nhooks == MOST) return NULL;
    h = &hooks[nhooks++]; h->vt = vt, h->slot = slot, h->orig = MEM32(vt + slot * 4);
    if (!class_name(vt, h->name, sizeof h->name)) snprintf(h->name, sizeof h->name, "table %08X", vt);
    uint32_t k = key(vt, slot);
    while (index_of[k]) k = (k + 1) & (MOST * 2 - 1);
    index_of[k] = nhooks;
    MEM32(vt + slot * 4) = shim_of_slot(slot);
    return h;
}

// One shim per slot: the table comes from the object in ecx, and with it the game's own function.
static int depth[17];
static void through(uint32_t slot) {
    uint32_t vt = MEM32(g_ecx); hook_t *h = find(vt, slot);
    if (!h) hle_fatal("pulses: slot %u called on an object whose table %08X we did not hook", slot, vt);
    if (depth[slot]++) { recomp_lookup(h->orig)(); depth[slot]--; return; }
    uint64_t t0 = now(); recomp_lookup(h->orig)(); h->calls++, h->ns += now() - t0; depth[slot]--;
}
static void slot1(void) { through(1); }
static void slot12(void) { through(12); }
static void slot16(void) { through(16); }

// ---- the buckets, and the frame they ran in
typedef struct { uint32_t pulser, wheel; uint64_t calls, units, ns, w_calls, w_units, w_ns; } pulser_t;
static pulser_t pulsers[16]; static int npulsers;
static uint32_t win_from, frame_of; static uint64_t win_t0, frame_ns, win_frames_busy, win_most_ns;
static int every;
static void report(void);
static void close_frame(void) {
    if (frame_ns > win_most_ns) win_most_ns = frame_ns;
    if (frame_ns) win_frames_busy++;
    frame_ns = 0;
}
static void bucket(void) {
    uint32_t p = g_ecx;
    if (port_frames != frame_of) {
        close_frame(); frame_of = port_frames;
        if (!win_t0) win_t0 = now(), win_from = port_frames;
        else if (port_frames - win_from >= (uint32_t)every) report();
    }
    uint32_t b = MEM32(p + 0x1C) + MEM32(p + 0x28) * 16, units = 0;
    for (uint32_t e = MEM32(b + 4); e < MEM32(b + 8); e += 4) {
        uint32_t u = MEM32(e);
        if (u) units++, hook(MEM32(u), 1);
    }
    pulser_t *q = NULL;
    for (int i = 0; i < npulsers; i++) if (pulsers[i].pulser == p) q = &pulsers[i];
    if (!q && npulsers < 16) q = &pulsers[npulsers++], q->pulser = p;
    uint64_t t0 = now(); recomp_lookup(BUCKET)(); uint64_t took = now() - t0;
    frame_ns += took;
    if (q) q->wheel = MEM32(p + 0x14), q->calls++, q->units += units, q->ns += took;
}

static int by_ns(const void *a, const void *b) {
    const hook_t *x = *(hook_t *const *)a, *y = *(hook_t *const *)b;
    return x->w_ns < y->w_ns ? 1 : x->w_ns > y->w_ns ? -1 : 0;
}
static void report(void) {
    close_frame();
    uint32_t frames = port_frames - win_from; double f = frames ? frames : 1, wall = (double)(now() - win_t0) / 1e6;
    char line[2048]; int n = 0; uint64_t units = 0, ns = 0;
    for (int i = 0; i < npulsers; i++) {
        pulser_t *q = &pulsers[i];
        q->w_calls = q->calls - q->w_calls, q->w_units = q->units - q->w_units, q->w_ns = q->ns - q->w_ns;
        units += q->w_units, ns += q->w_ns;
        n += snprintf(line + n, sizeof line - n, "%s pulser %08X: wheel %u, %.2f buckets, %.0f units, %.1f ms", i ? ";" : "",
            q->pulser, q->wheel, q->w_calls / f, q->w_units / f, q->w_ns / 1e6 / f);
        q->w_calls = q->calls, q->w_units = q->units, q->w_ns = q->ns;
    }
    port_log("pulses frames %u-%u: a frame %.1f ms; thinking %.0f units in %.1f ms (the most in one frame %.1f ms, %llu frames with thinking).%s",
        win_from, port_frames, wall / f, units / f, ns / 1e6 / f, win_most_ns / 1e6, (unsigned long long)win_frames_busy, line);
    static hook_t *sorted[MOST]; int m = 0;
    for (int i = 0; i < nhooks; i++) {
        hook_t *h = &hooks[i]; uint64_t c = h->calls, t = h->ns;
        h->w_calls = c - h->w_calls, h->w_ns = t - h->w_ns;
        if (h->w_calls) sorted[m++] = h;
    }
    qsort(sorted, m, sizeof *sorted, by_ns);
    for (uint32_t slot = 1; slot <= 16; slot++) {
        if (slot != 1 && slot != 12 && slot != 16) continue;
        n = 0; uint64_t calls = 0, sns = 0;
        for (int i = 0; i < m; i++) if (sorted[i]->slot == slot) calls += sorted[i]->w_calls, sns += sorted[i]->w_ns;
        for (int i = 0, k = 0; i < m && k < 14; i++) if (sorted[i]->slot == slot)
            n += snprintf(line + n, sizeof line - n, "%s %s %.1f (%.2f ms)", k++ ? "," : "", sorted[i]->name, sorted[i]->w_calls / f, sorted[i]->w_ns / 1e6 / f);
        port_log("pulses %s: %.1f a frame, %.2f ms.%s", slot == 1 ? "units thinking (slot 1), by class" : slot == 12 ? "path finders going on (slot 12)" : "route searches started (slot 16)",
            calls / f, sns / 1e6 / f, line);
    }
    for (int i = 0; i < nhooks; i++) hooks[i].w_calls = hooks[i].calls, hooks[i].w_ns = hooks[i].ns;
    win_from = port_frames, win_t0 = now(), win_most_ns = 0, win_frames_busy = 0;
}

const win32hle_shim port_pulse_shims[] = { { "Game::bucket", bucket }, { "Game::slot1", slot1 }, { "Game::slot12", slot12 }, { "Game::slot16", slot16 }, { 0, 0 } };
static uint32_t shim_of_slot(uint32_t slot) { return hle_resolve(slot == 1 ? "Game::slot1" : slot == 12 ? "Game::slot12" : "Game::slot16"); }

void port_pulses_init(void) {
    if (!port_trace("pulses")) return;
    const char *e = getenv("PULSES_EVERY"); every = e && atoi(e) > 0 ? atoi(e) : 600;
    if (MEM32(PULSER + 4) != BUCKET) { port_log("pulses: TPulser's table is not where we know it; not traced"); return; }
    MEM32(PULSER + 4) = hle_resolve("Game::bucket");
    int searches = 0, finders = 0;
    for (uint32_t p = RDATA; p < RDATA_END; p += 4) {
        uint32_t v = MEM32(p);
        if (v == FINDER_STEP && is_slot(p, 12)) hook(p - 12 * 4, 12), finders++;
        for (size_t i = 0; i < sizeof SEARCH_START / sizeof *SEARCH_START; i++)
            if (v == SEARCH_START[i] && is_slot(p, 16)) hook(p - 16 * 4, 16), searches++;
    }
    port_log("pulses: traced; %d path goal tables and %d path finder tables hooked; a report every %d frames", searches, finders, every);
}
