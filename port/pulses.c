// The simulation's thinking, paced by the clock (stage 2 of docs/plan-60fps-big-city.md), and counted (TRACE=pulses).
//
// The game's pulser (TPulser) keeps its units on a wheel of buckets: 101 of them, from the longest wait of 100. Each
// call to the pulser's slot 1 runs one bucket. Every unit in it thinks (the unit's own slot 1, given the pulser's
// bucket count), returns how many buckets it wants to wait, and is put back on the wheel by 0x563C30 at (this bucket
// + wait), spread to the least-loaded bucket nearby. The game calls slot 1 once a frame, unless paused, so every wait is
// counted in frames: a walker thinks every 10 frames, 6 times a second at 60 frames, 0.4 times in Roma et Nero today.
//
// PULSES=clock (the default): we run the wheel instead, 30 buckets a second of real time (the Settings window offers 20,
// 30 or 60; THINK_RATE overrules it). Every wait,
// of every kind of unit, then lasts what it lasted in the original at 30 frames a second, whatever our frame rate. A
// bucket may be split over frames, and thinking takes at most THINK_SHARE of the main thread (0.5; 0.2 while the
// camera moves, THINK_SHARE_MOVING): where a city thinks more than that, its people think less often, as they did on
// a slow PC. Each unit thinks exactly as in the game's loop, through the game's own functions; only the timing changes.
// A floor keeps the city from falling behind: once the current bucket began more than THINK_LAG of game time ago (half a
// second), our runner finishes it in that frame whatever its share, as the game's own loop does. A walker then thinks
// at least every 5 game seconds, or every 10 frames when frames are longer than that. Without it, Roma et Nero at Fast
// thought every 5 to 12 s, burned and lost half its people in a few game months: at Fast more happens per bucket, so a
// bucket costs more, the wheel slows, and each bucket covers more game time again. At Normal it thinks every 3 game seconds
// and the floor stays out of the way. Game time is the scene's own (0x5CE300 adds each frame's, scaled by the speed, and
// nothing while paused).
// PULSES=frames: the game's own loop, one bucket a frame. PULSES=check: the game's own loop, with our model of the
// wheel following it unit by unit, as our runner would go through it.
//
// TRACE=pulses counts and times what is thought: units by class (their slot 1), route searches started (the path
// goals' slot 16) and the path finders' steps (their slot 12), by pointing those table entries at shims here, which
// call the game's own function. Every PULSES_EVERY frames (600) the log gets the averages per frame. No game code changes.
#include "port.h"
#include <time.h>
extern uint32_t port_frames;                    // d3d9.c: frames presented

enum {
    PULSER = 0x0099BF14, BUCKET = 0x00563D60, RESCHEDULE = 0x00563C30,  // TPulser's table, its slot 1 "run one bucket", and "put back on the wheel"
    SCENE_UPDATE = 0x00827C70, SCENE_TIME = 0x100,                      // TGameScene's slot 12, and its game time in seconds (a double)
    P_TICK = 0x10, P_WHEEL = 0x14, P_BUCKETS = 0x1C, P_INDEX = 0x28, P_CURRENT = 0x2C, P_DROP = 0x30, P_SPREAD = 0x31,
    RDATA = 0x996000, RDATA_END = 0xB36000, DATA_END = 0xD2B000,
    MOST = 1 << 13,
};
static const uint32_t SEARCH_START[] = { 0x743D10, 0x744430, 0x744EF0, 0x746AA0, 0x74AD80, 0x74C1C0, 0x74DAE0 };   // the 7 path goals' slot 16
enum { FINDER_STEP = 0x6EF920 };               // the path finders' slot 12
enum { FRAMES, CLOCK, CHECK };
static int mode = CLOCK, tracing, every;
static double rate = 30, share = 0.5, share_moving = 0.2, lag = 0.5;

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
    const char *s = (const char *)hle_ptr(MEM32(col + 12) + 8) + 4; size_t i = 0;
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

// ---- PULSES=check: where our model of the wheel says the game's loop is
static struct { uint32_t pulser, bucket, at, n, tick, index; int on; } model;
static uint64_t c_units, c_buckets, c_wrong;
static void wrong(const char *what, uint32_t a, uint32_t b) {
    if (c_wrong++ < 10) port_log("pulses check: %s (%08X, %08X), bucket %u, frame %u", what, a, b, model.index, port_frames);
}
static void model_sees(uint32_t u) {            // the game's loop is about to let unit u think
    uint32_t begin = MEM32(model.bucket + 4), n = begin ? (MEM32(model.bucket + 8) - begin) / 4 : 0;
    if (n != model.n) wrong("the bucket's length changed while it ran", n, model.n), model.n = n;
    while (model.at < n && !MEM32(begin + model.at * 4)) model.at++;
    if (model.at >= n) { wrong("a unit thought after the bucket's end", u, model.at); return; }
    if (MEM32(begin + model.at * 4) != u) wrong("a unit thought out of turn", u, MEM32(begin + model.at * 4));
    model.at++; c_units++;
}

// One shim per slot: the table comes from the object in ecx, and with it the game's own function.
static int depth[17];
static void through(uint32_t slot) {
    uint32_t vt = MEM32(g_ecx); hook_t *h = find(vt, slot);
    if (!h) hle_fatal("pulses: slot %u called on an object whose table %08X we did not hook", slot, vt);
    if (slot == 1 && model.on && !depth[1]) model_sees(g_ecx);
    if (depth[slot]++) { recomp_lookup(h->orig)(); depth[slot]--; return; }
    uint64_t t0 = now(); recomp_lookup(h->orig)(); h->calls++, h->ns += now() - t0; depth[slot]--;
}
static void slot1(void) { through(1); }
static void slot12(void) { through(12); }
static void slot16(void) { through(16); }

// ---- what a frame thought
typedef struct {
    uint32_t pulser, wheel; uint64_t calls, units, ns, w_calls, w_units, w_ns;
    double credit, charged; uint64_t last_call;  // our runner's, per pulser: buckets owed, how much of the current bucket has been paid, when it last ran
    double began;                               // the game time at which its current bucket began
} pulser_t;
static pulser_t pulsers[16]; static int npulsers;
static uint32_t win_from, frame_of; static uint64_t win_t0, frame_ns, win_frames_busy, win_most_ns;
static uint64_t r_frames, r_limited, r_mid, r_forced; static double r_dropped, r_game, r_last_t;  // r_mid: frames that ended partway through a bucket; r_forced: buckets finished to keep up with game time; all this window
static void report(void);
static void close_frame(void) {
    if (frame_ns > win_most_ns) win_most_ns = frame_ns;
    if (frame_ns) win_frames_busy++;
    frame_ns = 0;
}
static void new_frame(void) {
    if (port_frames == frame_of) return;
    close_frame(); frame_of = port_frames;
    if (!win_t0) win_t0 = now(), win_from = port_frames;
    else if (port_frames - win_from >= (uint32_t)every) report();
}
static pulser_t *pulser_of(uint32_t p) {          // each city loaded makes a new pulser: the one unused longest makes room
    for (int i = 0; i < npulsers; i++) if (pulsers[i].pulser == p) return &pulsers[i];
    pulser_t *q = &pulsers[npulsers < 16 ? npulsers++ : 0];
    if (q == &pulsers[0] && npulsers == 16) for (int i = 1; i < 16; i++) if (pulsers[i].last_call < q->last_call) q = &pulsers[i];
    memset(q, 0, sizeof *q); q->pulser = p; return q;
}

// ---- the game's clock: the scene, noted at its update, keeps the game time
static uint32_t scene; uint32_t port_scene_frame;
static void scene_update(void) { scene = g_ecx, port_scene_frame = port_frames; recomp_lookup(SCENE_UPDATE)(); }
static double game_time(void) { double t = 0; if (scene) memcpy(&t, hle_ptr(scene + SCENE_TIME), sizeof t); return t; }
double port_game_time(void) { return game_time(); }

// ---- our runner: the game's loop, one unit at a time
static uint32_t bucket_of(uint32_t p) { return MEM32(p + P_BUCKETS) + MEM32(p + P_INDEX) * 16; }
static uint32_t call_this(uint32_t fn, uint32_t self, int n, const uint32_t *a) {     // a __thiscall: the callee pops its arguments
    uint32_t esp0 = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, a[i]);
    PUSH32(g_esp, RECOMP_RETADDR); g_ecx = self;
    recomp_resolve(fn)();
    if (g_esp != esp0) hle_fatal("pulses: %08X left the stack at %08X, not %08X", fn, g_esp, esp0);
    return g_eax;
}
static void think(uint32_t p, uint32_t u) {     // as 0x563D78..0x563DA8
    uint32_t tick = MEM32(p + P_TICK);
    MEM32(p + P_CURRENT) = u;
    uint32_t wait = call_this(MEM32(MEM32(u) + 4), u, 1, &tick);
    if (MEM8(p + P_DROP)) MEM8(p + P_DROP) = 0, wait = 0;       // taken off the wheel while it thought
    uint32_t a[3] = { u, wait, MEM8(p + P_SPREAD) };
    call_this(RESCHEDULE, p, 3, a);
}
static void end_bucket(uint32_t p) {            // as 0x563DB0..0x563E05
    uint32_t b = bucket_of(p), begin = MEM32(b + 4);
    if (begin && MEM32(b + 8) != begin) MEM32(b + 8) = begin;
    MEM32(p + P_TICK) += 1;
    if (++MEM32(p + P_INDEX) >= MEM32(p + P_WHEEL)) MEM32(p + P_INDEX) = 0;
    MEM32(p + P_CURRENT) = 0;
}
// Where we are in the current bucket needs no memory between frames: every entry we have let think is blanked straight
// after (the unit is in another bucket by then, or off the wheel), as a removal blanks one (0x563BC0), so a frame starts
// at the bucket's first entry and skips blanks. That holds after a save, a load or a new city too. The game's loop leaves
// spent entries alone, but it never stops halfway through a bucket. Nothing is ever added to the bucket being run.
static uint64_t last_think; static double outside = -1;           // ns: the rest of the frame, smoothed
static void run(uint32_t p) {
    pulser_t *q = pulser_of(p);
    uint64_t t0 = now(), interval = q->last_call ? t0 - q->last_call : 0; q->last_call = t0;
    double dt = interval / 1e9; if (!interval || dt > 0.25) dt = 0.25;        // after a pause the game was not calling
    if (interval && interval < 1000000000 && interval > last_think) outside = outside < 0 ? interval - last_think : outside * 0.9 + (interval - last_think) * 0.1;
    rate = port_think_rate(); if (rate < 1) rate = 30;
    q->credit += dt * rate;
    if (q->credit > 2) r_dropped += q->credit - 2, q->credit = 2;
    double s = port_frames - port_moved_at < 2 ? share_moving : share;
    uint64_t budget = outside < 0 ? 4000000 : (uint64_t)(s / (1 - s) * outside);
    if (budget < 1000000) budget = 1000000;
    uint32_t keep[4] = { g_ebx, g_esi, g_edi, g_ebp }, units = 0, buckets = 0, at = 0; int cut = 0;
    double t = game_time();
    if (t >= r_last_t && t - r_last_t < 2) r_game += t - r_last_t;  // game time this window (not across a city load)
    r_last_t = t;
    if (q->began > t || !q->began) q->began = t;                 // a new city, or its first frame
    int behind = t - q->began > lag;                             // finish this bucket now, as the game would
    while (q->credit > 0 || behind) {
        uint32_t b = bucket_of(p), begin = MEM32(b + 4), n = begin ? (MEM32(b + 8) - begin) / 4 : 0;
        while (at < n && !MEM32(begin + at * 4)) at++;
        if (at >= n) {                          // done (or empty): the wheel moves on, and the bucket is paid in full
            end_bucket(p); at = 0; buckets++;
            q->credit -= 1 - q->charged, q->charged = 0, q->began = t;
            if (behind) { behind = 0, r_forced++; if (q->credit < 0) q->credit = 0; }
            continue;
        }
        if (!behind && now() - t0 >= budget) { cut = 1; break; }
        uint32_t u = MEM32(begin + at * 4), e = begin + at * 4;
        if (q->charged + 1.0 / n < 1) q->credit -= 1.0 / n, q->charged += 1.0 / n;
        if (tracing) hook(MEM32(u), 1);
        think(p, u), units++;
        e = MEM32(bucket_of(p) + 4) + (e - begin);
        if (MEM32(e) == u) MEM32(e) = 0;
        at++;
    }
    MEM32(p + P_CURRENT) = 0;
    g_ebx = keep[0], g_esi = keep[1], g_edi = keep[2], g_ebp = keep[3];
    last_think = now() - t0; frame_ns += last_think; r_frames++, r_limited += cut, r_mid += at > 0;
    q->wheel = MEM32(p + P_WHEEL), q->calls += buckets, q->units += units, q->ns += last_think;
}

// ---- TPulser's slot 1
static void bucket(void) {
    uint32_t p = g_ecx;
    new_frame();
    if (mode == CLOCK) { run(p); RETV(0); }
    uint32_t b = bucket_of(p), units = 0;
    for (uint32_t e = MEM32(b + 4); e < MEM32(b + 8); e += 4) {
        uint32_t u = MEM32(e);
        if (u) units++, hook(MEM32(u), 1);
    }
    if (mode == CHECK) {
        uint32_t begin = MEM32(b + 4);
        model.pulser = p, model.bucket = b, model.at = 0, model.n = begin ? (MEM32(b + 8) - begin) / 4 : 0;
        model.tick = MEM32(p + P_TICK), model.index = MEM32(p + P_INDEX), model.on = 1;
    }
    uint64_t t0 = now(); recomp_lookup(BUCKET)(); uint64_t took = now() - t0;
    if (mode == CHECK) {
        model.on = 0; c_buckets++;
        uint32_t begin = MEM32(b + 4);
        while (model.at < model.n && begin && !MEM32(begin + model.at * 4)) model.at++;      // emptied already: blanks at the end were skipped
        if (model.at < model.n && begin && MEM32(b + 8) != begin) wrong("units were left in the bucket", model.at, model.n);
        if (begin && MEM32(b + 8) != begin) wrong("the bucket was not emptied", MEM32(b + 8), begin);
        if (MEM32(p + P_TICK) != model.tick + 1) wrong("the bucket count did not move on by one", MEM32(p + P_TICK), model.tick);
        if (MEM32(p + P_INDEX) != (model.index + 1 == MEM32(p + P_WHEEL) ? 0 : model.index + 1)) wrong("the wheel did not move on by one", MEM32(p + P_INDEX), model.index);
        if (MEM32(p + P_CURRENT)) wrong("a unit is still marked as thinking", MEM32(p + P_CURRENT), 0);
        if (c_buckets % 600 == 0) port_log("pulses check so far: %llu buckets, %llu units followed: %llu differ from our model",
            (unsigned long long)c_buckets, (unsigned long long)c_units, (unsigned long long)c_wrong);
    }
    frame_ns += took;
    pulser_t *q = pulser_of(p);
    q->wheel = MEM32(p + P_WHEEL), q->calls++, q->units += units, q->ns += took, q->last_call = now();
}

static int by_ns(const void *a, const void *b) {
    const hook_t *x = *(hook_t *const *)a, *y = *(hook_t *const *)b;
    return x->w_ns < y->w_ns ? 1 : x->w_ns > y->w_ns ? -1 : 0;
}
static void report(void) {
    close_frame();
    uint32_t frames = port_frames - win_from; double f = frames ? frames : 1, secs = (double)(now() - win_t0) / 1e9;
    char line[2048]; int n = 0; uint64_t units = 0, ns = 0, buckets = 0;
    for (int i = 0; i < npulsers; i++) {
        pulser_t *q = &pulsers[i];
        q->w_calls = q->calls - q->w_calls, q->w_units = q->units - q->w_units, q->w_ns = q->ns - q->w_ns;
        units += q->w_units, ns += q->w_ns, buckets += q->w_calls;
        if (q->w_calls || q->w_units) n += snprintf(line + n, sizeof line - n, "%s pulser %08X: wheel %u, %.2f buckets, %.0f units, %.1f ms", n ? ";" : "",
            q->pulser, q->wheel, q->w_calls / f, q->w_units / f, q->w_ns / 1e6 / f);
        q->w_calls = q->calls, q->w_units = q->units, q->w_ns = q->ns;
    }
    double game = r_game;
    if (mode == CLOCK && r_frames)
        port_log("pulses clock, frames %u-%u: %.1f buckets a second (the original at %.0f frames a second), a walker thinks every %.2f s, %.2f s of game time; "
            "thinking %.1f ms a frame of %.1f, %.0f units; %.0f%% of frames stopped by the share of the frame, %.0f%% ended partway through a bucket; "
            "%llu buckets finished to keep up with game time; %.1f buckets dropped; %.2f s of game time a second",
            win_from, port_frames, buckets / secs, buckets / secs, buckets ? 10 * secs / buckets : 0, buckets && game > 0 ? 10 * game / buckets : 0,
            ns / 1e6 / f, secs * 1e3 / f, units / f, 100.0 * r_limited / r_frames, 100.0 * r_mid / r_frames, (unsigned long long)r_forced, r_dropped, game > 0 ? game / secs : 0);
    r_frames = r_limited = r_mid = r_forced = 0, r_dropped = r_game = 0;
    if (tracing) {
        port_log("pulses frames %u-%u: a frame %.1f ms; thinking %.0f units in %.1f ms (the most in one frame %.1f ms, %llu frames with thinking).%s",
            win_from, port_frames, secs * 1e3 / f, units / f, ns / 1e6 / f, win_most_ns / 1e6, (unsigned long long)win_frames_busy, line);
        static hook_t *sorted[MOST]; int m = 0;
        for (int i = 0; i < nhooks; i++) {
            hook_t *h = &hooks[i];
            h->w_calls = h->calls - h->w_calls, h->w_ns = h->ns - h->w_ns;
            if (h->w_calls) sorted[m++] = h;
        }
        qsort(sorted, m, sizeof *sorted, by_ns);
        static const uint32_t SLOTS[] = { 1, 12, 16 };
        for (int k = 0; k < 3; k++) {
            uint32_t slot = SLOTS[k]; uint64_t calls = 0, sns = 0; n = 0;
            for (int i = 0; i < m; i++) if (sorted[i]->slot == slot) calls += sorted[i]->w_calls, sns += sorted[i]->w_ns;
            for (int i = 0, c = 0; i < m && c < 14; i++) if (sorted[i]->slot == slot)
                n += snprintf(line + n, sizeof line - n, "%s %s %.1f (%.2f ms)", c++ ? "," : "", sorted[i]->name, sorted[i]->w_calls / f, sorted[i]->w_ns / 1e6 / f);
            port_log("pulses %s: %.1f a frame, %.2f ms.%s", slot == 1 ? "units thinking (slot 1), by class" : slot == 12 ? "path finders going on (slot 12)" : "route searches started (slot 16)",
                calls / f, sns / 1e6 / f, line);
        }
        for (int i = 0; i < nhooks; i++) hooks[i].w_calls = hooks[i].calls, hooks[i].w_ns = hooks[i].ns;
    }
    win_from = port_frames, win_t0 = now(), win_most_ns = 0, win_frames_busy = 0;
}

const win32hle_shim port_pulse_shims[] = { { "Game::bucket", bucket }, { "Game::scene", scene_update }, { "Game::slot1", slot1 }, { "Game::slot12", slot12 }, { "Game::slot16", slot16 }, { 0, 0 } };
static uint32_t shim_of_slot(uint32_t slot) { return hle_resolve(slot == 1 ? "Game::slot1" : slot == 12 ? "Game::slot12" : "Game::slot16"); }
static double env(const char *name, double dflt, double lo, double hi) {
    const char *e = getenv(name); double v = e ? atof(e) : dflt;
    return v < lo ? lo : v > hi ? hi : v;
}

void port_pulses_init(void) {
    const char *m = getenv("PULSES");
    mode = m && !strcmp(m, "frames") ? FRAMES : m && !strcmp(m, "check") ? CHECK : CLOCK;
    tracing = port_trace("pulses");
    lag = env("THINK_LAG", 0.5, 0.05, 60);
    rate = port_think_rate(), share = env("THINK_SHARE", 0.5, 0.05, 0.95), share_moving = env("THINK_SHARE_MOVING", 0.2, 0.05, 0.95);
    every = (int)env("PULSES_EVERY", tracing ? 600 : 3600, 1, 1e9);
    if (mode == FRAMES && !tracing) return;
    if (MEM32(PULSER + 4) != BUCKET) { port_log("pulses: TPulser's table is not where we know it; the game's own loop runs"); return; }
    MEM32(PULSER + 4) = hle_resolve("Game::bucket");
    {                                           // the game scene's update, for the game's clock: thinking's floor, and resting while paused (d3d9.c)
        int found = 0;
        for (uint32_t a = RDATA; a < RDATA_END; a += 4) if (MEM32(a) == SCENE_UPDATE && is_slot(a, 12)) MEM32(a) = hle_resolve("Game::scene"), found++;
        if (!found) port_log("pulses: no table holds the game scene's update; thinking keeps no floor in game time, and the game doesn't rest while paused");
    }
    if (mode == CLOCK) port_log("pulses: the clock paces thinking, %g buckets a second, within %g of the main thread (%g while the camera moves)", rate, share, share_moving);
    if (!tracing) return;
    int searches = 0, finders = 0;
    for (uint32_t p = RDATA; p < RDATA_END; p += 4) {
        uint32_t v = MEM32(p);
        if (v == FINDER_STEP && is_slot(p, 12)) hook(p - 12 * 4, 12), finders++;
        for (size_t i = 0; i < sizeof SEARCH_START / sizeof *SEARCH_START; i++)
            if (v == SEARCH_START[i] && is_slot(p, 16)) hook(p - 16 * 4, 16), searches++;
    }
    port_log("pulses: traced; %d path goal tables and %d path finder tables hooked; a report every %d frames", searches, finders, every);
}
