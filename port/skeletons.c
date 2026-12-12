// Granny's skeletons on several threads (docs/plan-a-skeletons-on-all-cores.md, steps 3 and 4).
//
// Step 3 makes sampling safe on several threads:
// - Granny's timers. Each timed function registers its timer the first time it runs, and two threads doing that at once could use
//   a record that is still zero. port_skeletons_init registers all of them at the start, Granny's own way (the list is
//   work/port/gen/granny_timers.inc, from port/granny_timers.py). After that, threads share only Granny's statistics counters,
//   which the game never reads, and every such write lands in Granny's timer table.
// - The scratch pose. The game gives the same scratch pose to every sample (0xD1A014). Each worker slot gets its own
//   (port_skeletons_scratch), made with GrannyNewLocalPose as the game's is, and grown as the game's grows.
// - Granny's choice of SIMD routines is made once, on loading; two threads making it at once would write the same values.
//
// Step 4 samples ahead, on all cores. Each frame the game walks a list of models (0x666860 over the list at 0xD1A170). For each
// animated skeleton (SkeletalTransform::Update, 0x63B1B0) it sets the game speed on its animations if it changed, sets the model's
// clock (GrannySetModelClock), has Granny work out its bones (the sampling), then updates its animations and sounds and its nested
// models. When the walk sets the first model's clock, this looks ahead through the rest of the list for the models the walk will
// sample, by the walk's own rules, and samples them all at once on all cores: each one's clock set, then its bones, into a pose of
// our own. When the walk reaches such a model, the game's sample is replaced by a copy of ours, if nothing about the model changed
// in between: the same arguments, and its animation controls as our sample left them, byte for byte. Otherwise the game samples
// it as before. Left on the old path: a model whose animations another model shares (two threads would move one clock), one whose
// game speed changes this frame, nested models (about 1% of samples), and the first model of each walk.
//
// It samples ahead only while the game falls behind its frame limit (60, or 30 on battery): in a city that keeps up, it would only
// spread the same work over more cores, for a little more power. It starts when the game's own work for a frame (port_pace_work)
// passes 95% of the time a frame may take, and stops when the work, plus what the samples made ahead would have taken in the old
// order, less the time of the batches, comes under 90%. With no frame limit (FPS=0) it always samples ahead.
//
// A model that changed between its sample ahead and its turn (its controls no longer as our sample left them when the walk sets
// its clock) gets back the clocks our sample moved, wherever nothing else has written them since, and the game sets its clock and
// samples it itself. A batch in which any model's game speed differs is dropped: that frame runs the old way. A batch uses about
// one thread for every 150 models (SKELETONS_PER_THREAD), so a small city doesn't wake every core; one that would get a single
// thread runs the old way.
//
// SKELETONS=0 keeps the old order, as today's build always does (there, SKELETONS=check runs its jobs one after another).
// SKELETONS=check samples ahead as above, then puts each control back as it was and lets the game sample at the old place; after
// the game's sample it compares the bones (world and composite matrices) and the controls with ours, bit for bit. It also counts
// models sampled ahead that the walk then did not sample. SKELETONS=resample is step 3's check: each sample the game makes is
// made again on every worker slot at once and compared. SKELETONS_FILL=1 (with check) fills our pose with a pattern before sampling:
// if nothing differs, Granny doesn't read what the pose held, so it needn't start as a copy of the game's.
// Kept samples (SKELETONS_REUSE, on unless 0, with sampling ahead and in check mode). A sample is a function of its arguments, the
// model instance, the bindings in its ring, its controls' first 0x6C bytes, and Granny's data: skeletons, animations and their
// detail tables. Plan A's audit showed it writes only the pose, the scratch pose and the controls' first 0x6C bytes. So a model
// whose arguments, model, bindings and controls are byte for byte as at its last sample, while no animation table and no Granny
// file changed (port_granny_changes) and its result pose still holds what that sample wrote (a checksum), keeps those bones: its
// controls get the bytes that sample left. While the game is paused, every model is such a model from its third frame on. All this
// happens only while the walk's clock stands where it was the frame before (the game is paused): when it moves, no animated model
// could keep its sample, so nothing is tested or noted and the frame costs what it did before. A model
// that will likely keep its sample (its controls as at its last sample, its clock where the walk sets it) is left out of the batch;
// at its turn the full test decides. Only the game's own Update reads the scratch pose (0xD1A014), and only to give it to the
// sample, so it may be left as it is. SKELETONS=check tests every sample this way, lets the game sample anyway and compares the
// bones and controls bit for bit with what keeping would have given.
// TRACE=controls counts calls to Granny's control functions on a model sampled ahead that is still waiting for its turn: such a
// call would see its clock early. SKELETONS_AUDIT=<n> runs the nth batch on this thread alone and compares all writable guest memory
// with a copy from before: every byte the batch wrote outside what is expected is logged.
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <math.h>
#include <time.h>
#include "port.h"
#include "granny_timers.inc"
extern uint32_t port_frames; extern double port_pace_work, port_pace_period;

enum { REGISTER = 0x500423E0, TIMERS_MADE = 0x500890E0, TIMER_NOW = 0x5006F4A0,  // Granny's own: a timer record for a name, how many, the running one
    SAMPLE = 0x50056650, SET_CLOCK = 0x50056590, IMPORT_CLOCK = 0xF3C318,  // SampleModelAnimationsAcceleratedLOD, SetModelClock (exported; inside, 0x50002960), the game's import of it
    NEW_LOCAL = 0x500593C0, FREE_LOCAL = 0x500593D0, NEW_WORLD = 0x5005B530, FREE_WORLD = 0x5005B540,     // New/FreeLocalPose, New/FreeWorldPose
    POSE_4X4 = 4, POSE_COMPOSITE = 8, BONE = 64,                           // a world pose: bone count, then its two lists of 4x4 matrices
    MODEL_BINDINGS = 4, BINDING_NEXT = 0x14,                               // a model's controls: a ring of bindings, each pointing at its control
    CONTROL_BYTES = 0x6C,                                                  // a control up to the game's own data: clocks, speed, loops, ease, weight, its bindings
    CONTROL_CLOCK = 0x30, CONTROL_LOOP = 0x44,                             // what setting a clock and sampling change: clock, pending time, local clock; loop
    WALK = 0xD1A174, WALK_END = 0xD1A178,                                  // the list the walk goes through this time
    SKELETAL = 0x009ACBF4, UPDATE = 0x0063B1B0, NEEDS_UPDATE = 0x006063B0, // SkeletalTransform's table, its Update and "needs update" (flag 4 at 0x1A)
    T_ALWAYS = 0x10, T_FLAGS = 0x1A, T_BONES = 0xD8, T_MODEL = 0xDC, T_RESULT = 0xE4,     // a SkeletalTransform, as Update reads it
    T_ANIMS = 0x120, T_ANIMS_END = 0x124, T_SPEED = 0x12C, T_UNTIL = 0x134, T_ERROR = 0x138,
    IMPORT_FREE_MODEL = 0xF3C2AC, FREE_MODEL = 0x50056570,                // the game's import of FreeModelInstance, and Granny's
    SLOTS = 32 };                              // as many as workers.c has

static int mode = -1;                          // 0 old order, 1 sample ahead, 2 check, 3 step 3's resample check
int port_skeletons_mode(void) {
    if (mode < 0) {
        const char *e = getenv("SKELETONS");
#ifdef RECOMP_THREADS
        mode = !e ? 1 : !strcmp(e, "check") ? 2 : !strcmp(e, "resample") ? 3 : !strcmp(e, "on") || atoi(e) > 0 ? 1 : 0;
#else
        mode = !e ? 0 : !strcmp(e, "check") ? 2 : !strcmp(e, "resample") ? 3 : 0;
#endif
    }
    return mode;
}
static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

static uint32_t timers_at_start;
static int reuse;                              // samples kept (SKELETONS_REUSE)
static int still;                              // the walk's clock is where it was last frame (the game is paused): only then are samples kept or noted
static uint32_t clock_now, clock_frame;
static void install_watch(void);
void port_skeletons_init(void) {
    int made = 0;
    for (size_t i = 0; i < sizeof GRANNY_TIMERS / sizeof *GRANNY_TIMERS; i++) {
        uint32_t flags = GRANNY_TIMERS[i].flags, bit = GRANNY_TIMERS[i].bit, name = GRANNY_TIMERS[i].name;
        if (MEM8(flags) & bit) continue;       // its function ran already
        MEM32(flags) |= bit; MEM32(GRANNY_TIMERS[i].record) = hle_call_guest(REGISTER, 1, &name); made++;
    }
    timers_at_start = MEM32(TIMERS_MADE);
    port_log("Granny's timers: %d of %zu registered now, %u in all", made, sizeof GRANNY_TIMERS / sizeof *GRANNY_TIMERS, timers_at_start);
    if (port_skeletons_mode() != 1 && mode != 2) return;
    if (MEM32(IMPORT_CLOCK) != SET_CLOCK || MEM32(SKELETAL + 0x44) != UPDATE || MEM32(SKELETAL + 0x50) != NEEDS_UPDATE) {
        port_log("skeletons: not the game or granny2.dll we know; sampling in the old order"); mode = 0; return;
    }
    MEM32(IMPORT_CLOCK) = hle_resolve("Granny::SetModelClock");
    const char *e = getenv("SKELETONS_REUSE"); reuse = !e || atoi(e) > 0;
    if (port_trace("controls")) install_watch();
    else if (reuse && MEM32(IMPORT_FREE_MODEL) != FREE_MODEL) { port_log("skeletons: the game's import of FreeModelInstance is not where we know it; no samples kept"); reuse = 0; }
    else if (reuse) MEM32(IMPORT_FREE_MODEL) = hle_resolve("Granny::FreeModelInstance");
}

// ---- each slot's own scratch pose, and our own world poses: made and grown on the game's thread before a batch
static uint32_t scratch[SLOTS], scratch_bones[SLOTS];
static void grow_scratch(int slots, uint32_t bones) {
    for (int s = 0; s < slots && s < SLOTS; s++) if (scratch_bones[s] < bones) {
        if (scratch[s]) hle_call_guest(FREE_LOCAL, 1, &scratch[s]);
        scratch[s] = hle_call_guest(NEW_LOCAL, 1, &bones), scratch_bones[s] = bones;
    }
}
uint32_t port_skeletons_scratch(void) { return scratch[port_worker_slot()]; }
typedef struct { uint32_t at, bones; } pose_t;            // a world pose of ours: where, and for how many bones
static void grow_pose(pose_t *p, uint32_t bones) {
    if (p->bones >= bones) return;
    if (p->at) hle_call_guest(FREE_WORLD, 1, &p->at);
    bones = (bones + 15) & ~15u; p->at = hle_call_guest(NEW_WORLD, 1, &bones), p->bones = bones;
}
static void copy_pose(uint32_t to, uint32_t from, uint32_t bones) {      // both lists, where both poses have them
    uint32_t t4 = MEM32(to + POSE_4X4), f4 = MEM32(from + POSE_4X4), tc = MEM32(to + POSE_COMPOSITE), fc = MEM32(from + POSE_COMPOSITE);
    memcpy(hle_ptr(t4), hle_ptr(f4), bones * BONE);
    if (tc && fc) memcpy(hle_ptr(tc), hle_ptr(fc), bones * BONE);
}
static int pose_differs(uint32_t a, uint32_t b, uint32_t bones, uint32_t *bone, int *composite) {
    uint32_t a4 = MEM32(a + POSE_4X4), b4 = MEM32(b + POSE_4X4), ac = MEM32(a + POSE_COMPOSITE), bc = MEM32(b + POSE_COMPOSITE);
    for (int c = 0; c < 2; c++) {
        if (c && (!ac || !bc)) break;
        const uint8_t *x = hle_ptr(c ? ac : a4), *y = hle_ptr(c ? bc : b4);
        if (!memcmp(x, y, bones * BONE)) continue;
        uint32_t k = 0; while (k < bones && !memcmp(x + k * BONE, y + k * BONE, BONE)) k++;
        *bone = k, *composite = c; return 1;
    }
    return 0;
}

// ---- the batch: the models of this walk sampled ahead
enum { WAITING, USED, CHANGED, CHECKED, FORESEEN };   // FORESEEN: likely to keep its last sample, so left out of the batch
typedef struct { uint32_t item, model, bones, result, error, index, first, n; int state, restored; uint32_t rec; int kept; } early_t;
static early_t *ent; static uint32_t nent, ent_room;
static uint32_t *todo, ntodo, todo_room;                 // the entries a batch samples
static uint32_t *ctl; static uint32_t nctl, ctl_room;    // their controls, in the order of each model's ring
static uint8_t *after, *before;                          // CONTROL_BYTES of each: as our sample left them; in check mode, as they were
static pose_t *pose; static uint32_t npose;              // our world pose for each
static uint32_t walk_b, walk_e, walk_t, walk_frame; static int live;
static struct { uint32_t key, val; } *hash; static uint32_t hmask;   // model ^ 1 and its controls -> entry + 1 (models and controls are 4-aligned)
static uint32_t *hput(uint32_t key) {
    for (uint32_t h = (key * 2654435761u) & hmask;; h = (h + 1) & hmask) if (!hash[h].key || hash[h].key == key) { hash[h].key = key; return &hash[h].val; }
}
static uint32_t hget(uint32_t key) {
    for (uint32_t h = (key * 2654435761u) & hmask;; h = (h + 1) & hmask) { if (!hash[h].key) return 0; if (hash[h].key == key) return hash[h].val; }
}
static early_t *find(uint32_t model) { if (!live || !hash) return NULL; uint32_t v = hget(model ^ 1); return v ? &ent[v - 1] : NULL; }
static early_t *waiting(uint32_t key) {         // the model, or a control of the model, sampled ahead and waiting for its turn
    uint32_t v = live && hash ? hget(key) : 0; return v && ent[v - 1].state == WAITING ? &ent[v - 1] : NULL;
}

static struct { uint64_t samples, batches, early, used, changed, late, unused, old, speed, shared, ns, checked, differ, clocks, restore, frames, behind, starts, small,
    kept, kept_ahead, foreseen, foreseen_missed, keep_ns, k_checked, k_differ; } st;

// ---- kept samples: each model's last sample, its inputs and what it left (rec_t), found by the model's address
enum { RC = 4, MODEL_BYTES = 0x40, BIND_BYTES = 0x40, RECS_MOST = 1 << 17 };
typedef struct {
    uint32_t model, bones, result, error, gen, n; uint64_t pose; int ok;
    uint32_t ctl[RC]; uint8_t m[MODEL_BYTES], b[RC][BIND_BYTES], in[RC][CONTROL_BYTES], out[RC][CONTROL_BYTES];
} rec_t;
static rec_t *recs; static uint32_t nrecs, recs_room;
static struct { uint32_t key, val; } *rh; static uint32_t rmask;
static uint32_t rec_of(uint32_t model, int make) {          // its record + 1, or 0; records are made only on the game's thread
    if (!model) return 0;
    if (!rh) { if (!make) return 0; rmask = 4095, rh = calloc(rmask + 1, sizeof *rh); }
    for (uint32_t h = (model * 2654435761u) & rmask;; h = (h + 1) & rmask) {
        if (rh[h].key == model) return rh[h].val;
        if (rh[h].key) continue;
        if (!make) return 0;
        if (nrecs >= RECS_MOST) { static int said; if (!said++) port_log("skeletons: %u models remembered; no more samples kept for new ones", nrecs); return 0; }
        if (nrecs + 1 > (rmask + 1) / 2) {         // grow the table, then look again
            uint32_t old = rmask + 1; void *was = rh; rmask = 2 * old - 1, rh = calloc(rmask + 1, sizeof *rh);
            for (uint32_t i = 0; i < old; i++) { uint32_t k = ((typeof(rh))was)[i].key; if (!k) continue;
                uint32_t j = (k * 2654435761u) & rmask; while (rh[j].key) j = (j + 1) & rmask; rh[j] = ((typeof(rh))was)[i]; }
            free(was); return rec_of(model, make);
        }
        if (nrecs == recs_room) recs_room = recs_room ? 2 * recs_room : 1024, recs = realloc(recs, recs_room * sizeof *recs);
        memset(&recs[nrecs], 0, sizeof *recs), recs[nrecs].model = model;
        rh[h].key = model; return rh[h].val = ++nrecs;
    }
}
static void forget(uint32_t model) { uint32_t r = rec_of(model, 0); if (r) recs[r - 1].ok = 0; }
static uint64_t pose_sum(uint32_t pose, uint32_t bones, int composite) {   // a checksum of a world pose's lists
    uint64_t h[4] = { 0x9E3779B97F4A7C15u, 0xC2B2AE3D27D4EB4Fu, 0x165667B19E3779F9u, 0x27D4EB2F165667C5u };
    for (int c = 0; c < 1 + !!composite; c++) {
        uint32_t list = MEM32(pose + (c ? POSE_COMPOSITE : POSE_4X4)); if (!list) continue;
        const uint8_t *p = hle_ptr(list); size_t n = (size_t)bones * BONE / 32;
        for (size_t i = 0; i < n; i++, p += 32) for (int j = 0; j < 4; j++) {
            uint64_t w; memcpy(&w, p + 8 * j, 8); h[j] = (h[j] ^ w) * 0x9FB21C651E98DF25u; h[j] ^= h[j] >> 29;
        }
    }
    uint64_t x = h[0]; for (int j = 1; j < 4; j++) x = (x ^ h[j]) * 0xC2B2AE3D27D4EB4Fu, x ^= x >> 31;
    return x;
}
static int has_composite(uint32_t result) { return MEM32(result + POSE_COMPOSITE) != 0; }
static int same(const rec_t *r, uint32_t model, uint32_t bones, uint32_t result, uint32_t error) {     // the inputs of its last sample
    if (!r->ok || r->gen != port_granny_changes || r->model != model || r->bones != bones || r->result != result || r->error != error) return 0;
    if (memcmp(hle_ptr(model), r->m, MODEL_BYTES)) return 0;
    uint32_t s = model + MODEL_BINDINGS, k = 0;
    for (uint32_t b = MEM32(s + BINDING_NEXT); b != s; b = MEM32(b + BINDING_NEXT), k++)
        if (k >= r->n || MEM32(b) != r->ctl[k] || memcmp(hle_ptr(b), r->b[k], BIND_BYTES) || memcmp(hle_ptr(r->ctl[k]), r->in[k], CONTROL_BYTES)) return 0;
    return k == r->n && pose_sum(result, bones, has_composite(result)) == r->pose;
}
static void keep(const rec_t *r) { for (uint32_t k = 0; k < r->n; k++) memcpy(hle_ptr(r->ctl[k]), r->out[k], CONTROL_BYTES); }
static void inputs(rec_t *r, uint32_t model, uint32_t bones, uint32_t result, uint32_t error) {   // right before a sample: what it will read
    r->ok = 0, r->gen = port_granny_changes, r->bones = bones, r->result = result, r->error = error;
    memcpy(r->m, hle_ptr(model), MODEL_BYTES);
    uint32_t s = model + MODEL_BINDINGS, k = 0;
    for (uint32_t b = MEM32(s + BINDING_NEXT); b != s && k <= RC; b = MEM32(b + BINDING_NEXT), k++) if (k < RC)
        r->ctl[k] = MEM32(b), memcpy(r->b[k], hle_ptr(b), BIND_BYTES), memcpy(r->in[k], hle_ptr(MEM32(b)), CONTROL_BYTES);
    r->n = k;                                  // more than RC: never kept
}
static void outputs(rec_t *r) { if (r->n <= RC) for (uint32_t k = 0; k < r->n; k++) memcpy(r->out[k], hle_ptr(r->ctl[k]), CONTROL_BYTES); }
static int foreseen(const rec_t *r, uint32_t model, uint32_t bones, uint32_t result, uint32_t error, uint32_t t) {   // likely to keep it
    if (!r->ok || r->gen != port_granny_changes || r->bones != bones || r->result != result || r->error != error) return 0;
    uint32_t s = model + MODEL_BINDINGS, k = 0;
    for (uint32_t b = MEM32(s + BINDING_NEXT); b != s; b = MEM32(b + BINDING_NEXT), k++)
        if (k >= r->n || MEM32(b) != r->ctl[k] || memcmp(hle_ptr(r->ctl[k]), r->in[k], CONTROL_BYTES) || memcmp(r->in[k] + CONTROL_CLOCK, &t, 4)) return 0;
    return k == r->n;
}

// ---- whether to sample ahead now (SKELETONS on): only while the game falls behind its frame limit
static int behind;                             // sampling ahead
static double old_ns = 15000;                  // what one sample takes in the old order, on the game's thread (measured there)
static double per_frame_samples, per_frame_ns; // the samples a frame makes in the old order or takes from ahead, and its batches' time
static uint32_t acc_frame; static uint64_t acc_samples, acc_ns, sample_t0;
static void per_frame(void) {                  // the last frame's counts into the averages
    if (port_frames == acc_frame) return;
    per_frame_samples += (acc_samples - per_frame_samples) / 16, per_frame_ns += (acc_ns - per_frame_ns) / 16;
    acc_samples = acc_ns = 0, acc_frame = port_frames, st.frames++, st.behind += behind;
    static int often = -1; if (often < 0) often = port_trace("controls");
    if (mode == 1 && st.frames % (often ? 600 : 3600) == 0) port_skeletons_report("so far");
}
static int wanted(void) {
    per_frame();
    double period = port_pace_period, work = port_pace_work; int was = behind;
    if (period <= 0) behind = 1;               // no frame limit: as fast as it can
    else if (!behind) behind = work > 0.95 * period;
    else behind = work + per_frame_samples * old_ns - per_frame_ns > 0.9 * period;
    if (behind && !was) st.starts++;
    if (behind != was && port_trace("pace")) port_log("skeletons: %s sampling ahead at frame %u (a frame takes %.1f ms of %.1f; %.0f samples of %.1f us)",
        behind ? "start" : "stop", port_frames, work / 1e6, period / 1e6, per_frame_samples, old_ns / 1e3);
    return behind;
}
static void finish(void) {                     // the previous batch: its models whose turn never came
    for (uint32_t i = 0; i < nent; i++) if (ent[i].state == WAITING)
        if (st.unused++ < 10) port_log("skeletons: model %08X was sampled ahead, but the walk did not sample it (frame %u)", ent[i].model, port_frames);
    nent = nctl = ntodo = 0; live = 0;
}

static void save(uint8_t *to, const early_t *x) {
    for (uint32_t k = 0; k < x->n; k++) memcpy(to + (size_t)(x->first + k) * CONTROL_BYTES, hle_ptr(ctl[x->first + k]), CONTROL_BYTES);
}
static int as_saved(const uint8_t *from, const early_t *x) {   // the model's ring holds the same controls, each as saved
    uint32_t s = x->model + MODEL_BINDINGS, k = 0;
    for (uint32_t b = MEM32(s + BINDING_NEXT); b != s; b = MEM32(b + BINDING_NEXT), k++)
        if (k >= x->n || MEM32(b) != ctl[x->first + k] || memcmp(hle_ptr(ctl[x->first + k]), from + (size_t)(x->first + k) * CONTROL_BYTES, CONTROL_BYTES)) return 0;
    return k == x->n;
}

static void ahead(void *u, size_t j) {         // a job: one model's clock, then its bones, into our pose
    uint32_t i = todo[j]; early_t *x = &ent[i]; (void)u;
    static int fill = -1; if (fill < 0) fill = getenv("SKELETONS_FILL") && mode == 2;
    save(before, x);
    port_worker_call(SET_CLOCK, 2, (uint32_t[]){ x->model, walk_t });
    rec_t *r = x->rec ? &recs[x->rec - 1] : NULL;          // only in mode 1
    if (r && same(r, x->model, x->bones, x->result, x->error)) { keep(r), x->kept = 1; save(after, x); return; }   // its result pose already holds the bones
    if (r) inputs(r, x->model, x->bones, x->result, x->error);
    if (fill) memset(hle_ptr(MEM32(pose[i].at + POSE_4X4)), 0xA5, x->bones * BONE), memset(hle_ptr(MEM32(pose[i].at + POSE_COMPOSITE)), 0xA5, x->bones * BONE);
    // no copy of the game's pose first: Granny writes every bone and reads none (with SKELETONS_FILL, 4 million samples, none differed)
    port_worker_call(SAMPLE, 6, (uint32_t[]){ x->model, x->bones, 0, port_skeletons_scratch(), pose[i].at, x->error });
    save(after, x);
    if (r) outputs(r), r->pose = pose_sum(pose[i].at, x->bones, has_composite(x->result));   // as copied at its turn; good from then
    if (mode == 2) {                                       // put the controls back: the game samples at the old place
        for (uint32_t k = 0; k < x->n; k++) {
            uint8_t *c = hle_ptr(ctl[x->first + k]); const uint8_t *b = before + (size_t)(x->first + k) * CONTROL_BYTES;
            memcpy(c + CONTROL_CLOCK, b + CONTROL_CLOCK, 12), memcpy(c + CONTROL_LOOP, b + CONTROL_LOOP, 4);
        }
        x->restored = as_saved(before, x);
    }
}

static void undo(const early_t *x) {           // put back the clocks our sample moved, wherever nothing has written them since
    static const uint8_t at[] = { CONTROL_CLOCK, CONTROL_CLOCK + 4, CONTROL_CLOCK + 8, CONTROL_LOOP };
    uint32_t s = x->model + MODEL_BINDINGS, k = 0;
    for (uint32_t b = MEM32(s + BINDING_NEXT); b != s && k < 256; b = MEM32(b + BINDING_NEXT), k++)    // only controls still in its ring
        for (uint32_t i = 0; i < x->n; i++) if (ctl[x->first + i] == MEM32(b)) {
            uint8_t *c = hle_ptr(MEM32(b)); const uint8_t *a = after + (size_t)(x->first + i) * CONTROL_BYTES, *o = before + (size_t)(x->first + i) * CONTROL_BYTES;
            for (int j = 0; j < 4; j++) if (!memcmp(c + at[j], a + at[j], 4)) memcpy(c + at[j], o + at[j], 4);
            break;
        }
}
static early_t *current;                       // the model whose clock the walk set last, if it was sampled ahead
static int is_item(uint32_t it, uint32_t model) { return it && MEM32(it) == SKELETAL && MEM32(it + T_MODEL) == model; }
static int turn(uint32_t model, uint32_t t) {   // at the walk setting a model's clock: where a new batch starts, or -1
    uint32_t b = MEM32(WALK), e = MEM32(WALK_END), n = b && e > b ? (e - b) / 4 : 0; current = NULL;
    if (live && b == walk_b && e == walk_e && t == walk_t && port_frames == walk_frame) {     // the same walk (a nested model may come early)
        early_t *x = find(model); if (x && x->state == WAITING) current = x;
        return -1;
    }
    for (uint32_t i = 0; i < n; i++) if (is_item(MEM32(b + 4 * i), model)) return (int)i;   // a new walk: from its first model sampled
    return -1;                                 // nested in another model
}
static void audit(uint64_t which);
static void early(uint32_t i0, uint32_t t) {   // sample ahead the models the walk will sample after item i0, by Update's own rules
    uint64_t t0 = now(); finish();
    uint32_t b = MEM32(WALK), n = (MEM32(WALK_END) - b) / 4, speed = MEM32(MEM32(b + 4 * i0) + T_SPEED); ntodo = 0;
    walk_b = b, walk_e = MEM32(WALK_END), walk_t = t, walk_frame = port_frames, live = 1;
    float tf, sp; memcpy(&tf, &t, 4), memcpy(&sp, &speed, 4);
    if (isnan(sp)) return;
    uint32_t room = 64; while (room < 8 * n + 64) room *= 2;  // models and their controls
    if (room > hmask + 1) free(hash), hash = calloc(room, sizeof *hash), hmask = room - 1; else memset(hash, 0, (hmask + 1) * sizeof *hash);
    uint32_t most = 0;
    for (uint32_t i = i0 + 1; i < n; i++) {
        uint32_t it = MEM32(b + 4 * i);
        if (!it || MEM32(it) != SKELETAL || !(MEM8(it + T_FLAGS) & 4)) continue;         // the walk updates only what needs it
        uint32_t a0 = MEM32(it + T_ANIMS), a1 = MEM32(it + T_ANIMS_END); float until; memcpy(&until, hle_ptr(it + T_UNTIL), 4);
        if (!a0 || a1 - a0 < 8 || (!MEM32(it + T_ALWAYS) && !(until > tf))) continue;    // Update samples only these
        if (MEM32(it + T_SPEED) != speed) { st.speed++, nent = nctl = ntodo = 0; memset(hash, 0, (hmask + 1) * sizeof *hash); return; }    // this frame runs the old way
        uint32_t model = MEM32(it + T_MODEL), bones = MEM32(it + T_BONES), result = MEM32(it + T_RESULT);
        if (!model || !bones || bones > 4096 || !result || hget(model ^ 1)) { st.shared++; continue; }
        uint32_t s = model + MODEL_BINDINGS, k = 0, ok = 1;
        for (uint32_t c = MEM32(s + BINDING_NEXT); c != s && ok; c = MEM32(c + BINDING_NEXT)) ok = MEM32(c) && !hget(MEM32(c)) && ++k < 256;
        if (!ok) { st.shared++; continue; }    // a control another model sampled ahead has too
        if (nent + 1 + nctl + k > (hmask + 1) / 2) break;  // the table stays at most half full
        if (nent == ent_room) ent_room = ent_room ? 2 * ent_room : 256, ent = realloc(ent, ent_room * sizeof *ent);
        if (nctl + k > ctl_room) {
            while (nctl + k > ctl_room) ctl_room = ctl_room ? 2 * ctl_room : 1024;
            ctl = realloc(ctl, ctl_room * 4), after = realloc(after, (size_t)ctl_room * CONTROL_BYTES), before = realloc(before, (size_t)ctl_room * CONTROL_BYTES);
        }
        early_t *x = &ent[nent]; *x = (early_t){ it, model, bones, result, MEM32(it + T_ERROR), i, nctl, k, WAITING, 0, 0, 0 };
        if (mode == 1 && reuse && still && (x->rec = rec_of(model, 1)) && foreseen(&recs[x->rec - 1], model, bones, result, x->error, t)) x->state = FORESEEN;
        else {
            if (ntodo == todo_room) todo_room = todo_room ? 2 * todo_room : 256, todo = realloc(todo, todo_room * 4);
            todo[ntodo++] = nent;
        }
        for (uint32_t c = MEM32(s + BINDING_NEXT); c != s; c = MEM32(c + BINDING_NEXT)) ctl[nctl++] = MEM32(c), *hput(MEM32(c)) = nent + 1;
        *hput(model ^ 1) = ++nent;
        if (bones > most) most = bones;
    }
    st.foreseen += nent - ntodo;
    if (!ntodo) return;
    if (npose < nent) pose = realloc(pose, nent * sizeof *pose), memset(pose + npose, 0, (nent - npose) * sizeof *pose), npose = nent;
    for (uint32_t j = 0; j < ntodo; j++) grow_pose(&pose[todo[j]], ent[todo[j]].bones);
    static int per = -1; if (per < 0) { const char *e = getenv("SKELETONS_PER_THREAD"); per = e && atoi(e) > 0 ? atoi(e) : 150; }
    int k = port_worker_threads(ntodo), want = (int)((ntodo + (uint32_t)per - 1) / (uint32_t)per);
    if (want < k) k = want;
    static long audit_at = -1; if (audit_at < 0) audit_at = getenv("SKELETONS_AUDIT") ? atol(getenv("SKELETONS_AUDIT")) : 0;
    static uint64_t tries; int audited = audit_at && ++tries == (uint64_t)audit_at;
    if (mode == 1 && k < 2 && !audited) { st.small++, nent = nctl = ntodo = 0; memset(hash, 0, (hmask + 1) * sizeof *hash); return; }   // one thread: no gain
    grow_scratch(port_worker_slot_count(), most);         // every slot a batch may borrow
    uint32_t running = MEM32(TIMER_NOW);       // Granny's running timer: threads leave it pointing at one of theirs
    if (audited) audit(tries); else port_parallel_on(ntodo, k, ahead, NULL);
    MEM32(TIMER_NOW) = running;
    uint64_t took = now() - t0; st.batches++, st.early += ntodo, st.ns += took, acc_ns += took;
}
static void set_clock(void) {                  // (model, clock): the walk's Update sets a model's clock right before sampling it
    uint32_t model = A32(0), t = A32(1); int i0 = mode == 1 || mode == 2 ? turn(model, t) : -1;
    if (port_frames != clock_frame) still = t == clock_now, clock_now = t, clock_frame = port_frames;    // the first clock set each frame
    if (mode == 1 && current && !as_saved(after, current)) {          // changed since its sample ahead: the game does it all, as before
        if (st.changed++ < 10) port_log("skeletons: model %08X changed between its sample ahead and its turn; its clocks put back, and sampled in the old order (frame %u)", current->model, port_frames);
        undo(current), current->state = CHANGED, current = NULL;
    }
    recomp_lookup(SET_CLOCK)();
    if (i0 >= 0) { if (mode == 2 || wanted()) early((uint32_t)i0, t); else finish(); }
}

// ---- TRACE=controls: Granny's control functions as the game calls them (all from its animation class, 0x612600..0x613030)
static const struct { uint32_t iat, to; const char *name; int model; } WATCHED[] = {
    { 0xF3C2B4, 0x50057CB0, "GetControlClampedLocalClock", 0 }, { 0xF3C2B8, 0x50057CC0, "GetControlLocalDuration", 0 },
    { 0xF3C2BC, 0x50057BB0, "GetControlLoopCount", 0 }, { 0xF3C2C0, 0x50057C00, "GetControlLoopIndex", 0 },
    { 0xF3C2C4, 0x50057D90, "GetControlRawLocalClock", 0 }, { 0xF3C278, 0x50057B60, "ControlIsComplete", 0 },
    { 0xF3C274, 0x50057AB0, "CompleteControlAt", 0 }, { 0xF3C284, 0x50057DC0, "EaseControlIn", 0 }, { 0xF3C288, 0x50057DE0, "EaseControlOut", 0 },
    { 0xF3C298, 0x50057A90, "FreeControl", 0 }, { 0xF3C308, 0x50057AF0, "SetControlCompletionCheckFlag", 0 },
    { 0xF3C30C, 0x50057BC0, "SetControlLoopCount", 0 }, { 0xF3C310, 0x50057DA0, "SetControlRawLocalClock", 0 },
    { 0xF3C314, 0x50057C40, "SetControlSpeed", 0 }, { 0xF3C2AC, 0x50056570, "FreeModelInstance", 1 } };
enum { NWATCHED = sizeof WATCHED / sizeof *WATCHED };
static uint64_t w_calls[NWATCHED], w_early[NWATCHED];
static void watch(int i) {                     // the first argument: a control, or for FreeModelInstance a model
    uint32_t a = A32(0); early_t *x = waiting(WATCHED[i].model ? a ^ 1 : a); w_calls[i]++;
    if (WATCHED[i].model) forget(a);
    if (x && w_early[i]++ < 5) port_log("skeletons: %s on %s %08X of model %08X, which was sampled ahead and waits for its turn (frame %u)",
        WATCHED[i].name, WATCHED[i].model ? "the model" : "control", a, x->model, port_frames);
    recomp_lookup(WATCHED[i].to)();
}
#define W(i) static void w##i(void) { watch(i); }
W(0) W(1) W(2) W(3) W(4) W(5) W(6) W(7) W(8) W(9) W(10) W(11) W(12) W(13) W(14)
#define S(i) { "Granny::watch" #i, w##i },
static void free_model(void) { forget(A32(0)); recomp_lookup(FREE_MODEL)(); }
const win32hle_shim port_skeleton_shims[] = { { "Granny::SetModelClock", set_clock },
    S(0) S(1) S(2) S(3) S(4) S(5) S(6) S(7) S(8) S(9) S(10) S(11) S(12) S(13) S(14) { "Granny::FreeModelInstance", free_model }, { 0, 0 } };
static void install_watch(void) {
    for (int i = 0; i < NWATCHED; i++)
        if (MEM32(WATCHED[i].iat) != WATCHED[i].to) port_log("skeletons: the game's import of %s is not where we know it; not watched", WATCHED[i].name);
        else MEM32(WATCHED[i].iat) = hle_resolve(port_skeleton_shims[1 + i].name);
}

// ---- SKELETONS_AUDIT=<n>: what one batch writes, byte by byte
typedef struct { uint32_t lo, hi; uint8_t *copy; } region_t;
static region_t *regions; static int nregions;
static uint32_t floor_of(uint32_t va) {         // the writable range holding va, or 0
    for (int i = 0; i < nregions; i++) if (va >= regions[i].lo && va < regions[i].hi) return regions[i].lo;
    return 0;
}
static uint32_t block_of(uint32_t va, uint32_t *size) {    // the guest heap block holding va (where its data starts), or 0
    uint32_t floor = floor_of(va); if (!floor) return 0;
    for (uint32_t h = va & ~15u; h >= floor + 16 && va - h < (1u << 20); h -= 16)
        if (MEM32(h - 12) == 0x48454150u && va < h + MEM32(h - 16)) { *size = MEM32(h - 16); return h; }   // 'HEAP' (guest_mem.c)
    return 0;
}
typedef struct { uint32_t lo, hi; const char *what; int expected; } known_t;
static known_t *known; static int nknown, known_room;
static void know(uint32_t lo, uint32_t hi, const char *what, int expected) {
    if (nknown == known_room) known_room = known_room ? 2 * known_room : 1024, known = realloc(known, known_room * sizeof *known);
    known[nknown++] = (known_t){ lo, hi, what, expected };
}
static void know_block(uint32_t va, const char *what, int expected) { uint32_t n, b = block_of(va, &n); if (b) know(b, b + n, what, expected); }
static void audit(uint64_t which) {
    uint64_t t0 = now(); size_t copied = 0;
    mach_vm_address_t base = (mach_vm_address_t)(uintptr_t)g_mem_base, a = base, end = base + (1ull << 32);
    regions = calloc(8192, sizeof *regions), nregions = 0;
    while (a < end && nregions < 8192) {                   // every writable range of guest memory, and a copy of it
        mach_vm_address_t at = a; mach_vm_size_t size = 0; vm_region_basic_info_data_64_t info; mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t obj;
        if (mach_vm_region(mach_task_self(), &at, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &cnt, &obj) != KERN_SUCCESS || at >= end) break;
        mach_vm_address_t hi = at + size < end ? at + size : end;
        if ((info.protection & (VM_PROT_READ | VM_PROT_WRITE)) == (VM_PROT_READ | VM_PROT_WRITE)) {
            uint8_t *c = malloc(hi - at); if (!c) { port_log("skeletons audit: no memory for a copy of %llu MB", (unsigned long long)(hi - at) >> 20); break; }
            memcpy(c, (void *)(uintptr_t)at, hi - at); regions[nregions++] = (region_t){ (uint32_t)(at - base), (uint32_t)(hi - base), c }; copied += hi - at;
        }
        a = hi;
    }
    port_parallel_on(ntodo, 1, ahead, NULL);               // on this thread alone
    nknown = 0;                                            // what the batch may write
    for (int i = 0; i < port_worker_slot_count(); i++) { uint32_t lo, hi, tib; port_worker_slot_info(i, &lo, &hi, &tib); know(lo, hi, "a slot's stack", 1), know(tib, tib + 0x1000, "a slot's thread block", 1); }
    know(0x500838B0, 0x500838E0 + 512 * 0x2C, "Granny's timers", 1), know(TIMER_NOW, TIMER_NOW + 4, "Granny's running timer", 1);
    for (uint32_t j = 0; j < ntodo; j++) { uint32_t i = todo[j];
        know_block(pose[i].at, "our poses", 1), know_block(MEM32(pose[i].at + POSE_4X4), "our poses", 1), know_block(MEM32(pose[i].at + POSE_COMPOSITE), "our poses", 1);
        know_block(ent[i].model, "a model instance", 0);
        uint32_t r = ent[i].model + MODEL_BINDINGS, k = 0;
        for (uint32_t b = MEM32(r + BINDING_NEXT); b != r && k < 256; b = MEM32(b + BINDING_NEXT), k++) know_block(b, "a binding", 0);
    }
    for (uint32_t i = 0; i < nctl; i++) know(ctl[i], ctl[i] + CONTROL_BYTES, "controls", 1), know(ctl[i] + CONTROL_BYTES, ctl[i] + 0x84, "controls' own data and links", 0);
    for (int i = 0; i < port_worker_slot_count() && i < SLOTS; i++) if (scratch[i]) {
        know_block(scratch[i], "scratch poses", 1);
        for (int f = 1; f < 4; f++) if (floor_of(MEM32(scratch[i] + 4 * f))) know_block(MEM32(scratch[i] + 4 * f), "scratch poses", 1);
    }
    uint64_t bytes = 0, unexpected = 0; int logged = 0; static uint64_t by[64]; static const char *names[64]; int nnames = 0;
    for (int i = 0; i < nregions; i++) {
        const uint8_t *was = regions[i].copy, *is = hle_ptr(regions[i].lo); uint32_t n = regions[i].hi - regions[i].lo;
        for (uint32_t o = 0; o < n; ) {
            if (!memcmp(was + o, is + o, n - o < 64 ? n - o : 64)) { o += 64; continue; }
            while (o < n && was[o] == is[o]) o++;
            uint32_t from = o, gap = 0;
            while (o < n && gap < 32) { if (was[o] != is[o]) gap = 0; else gap++; o++; }
            uint32_t to = o - gap, va = regions[i].lo + from; bytes += to - from;
            const known_t *k = NULL; for (int j = 0; j < nknown; j++) if (va >= known[j].lo && va < known[j].hi) { k = &known[j]; if (k->expected) break; }
            const char *what = k ? k->what : "nothing of ours"; int j = 0; while (j < nnames && names[j] != what) j++;
            if (j == nnames && nnames < 64) names[nnames++] = what;
            if (j < 64) by[j] += to - from;
            if (k && k->expected) continue;
            unexpected += to - from;
            if (logged++ < 80) {
                uint32_t bn = 0, b = block_of(va, &bn); char hex[100]; int h = 0;
                for (uint32_t q = from; q < to && q < from + 16; q++) h += snprintf(hex + h, sizeof hex - h, "%02X>%02X ", was[q], is[q]);
                port_log("skeletons audit: %u bytes at %08X (%s; heap block %08X of %u bytes, at +%u): %s", to - from, va, what, b, bn, b ? va - b : 0, hex);
            }
        }
    }
    char b[1024]; int o = 0; for (int j = 0; j < nnames; j++) o += snprintf(b + o, sizeof b - o, "%s%s %llu", j ? ", " : "", names[j], by[j]);
    port_log("skeletons audit of batch %llu (%u models, %u controls, one thread): %llu MB of guest memory compared in %.2f s; %llu bytes changed (%s); %llu bytes nothing expects",
        which, nent, nctl, (unsigned long long)copied >> 20, (now() - t0) / 1e9, bytes, b, unexpected);
    for (int i = 0; i < nregions; i++) free(regions[i].copy);
    free(regions), regions = NULL, nregions = 0;
}

// ---- at each sample the game makes (animtables.c's hook): (model, bones, offset, scratch, result, allowed error)
static uint32_t pending, checking;              // the record (+ 1) of the sample the game is making; in check mode, one that would be kept
static uint8_t *chk_pose; static size_t chk_room;   // what keeping it would have left in its result pose
int port_skeletons_sample(const uint32_t a[6]) {          // 1: done here, from the sample made ahead or kept from the last
    if (mode != 1 && mode != 2) return 0;
    early_t *x = find(a[0]); st.samples++; per_frame(); pending = checking = 0;
    if (x && x == current && x->state == WAITING) {
        current = NULL;
        if (mode == 2) x->state = CHECKED;                 // compared after the game's own sample
        else if (a[1] != x->bones || a[2] || a[4] != x->result || a[5] != x->error || !as_saved(after, x)) {
            if (st.late++ < 10) port_log("skeletons: model %08X changed between its clock and its sample; sampled again (frame %u)", x->model, port_frames);
            x->state = CHANGED;
            if (x->rec) recs[x->rec - 1].ok = 0;
        } else {
            if (!x->kept) copy_pose(x->result, pose[x - ent].at, x->bones), acc_samples++; else st.kept_ahead++;
            if (x->rec && !x->kept) recs[x->rec - 1].ok = recs[x->rec - 1].n <= RC;
            x->state = USED; st.used++;
            return 1;
        }
    }
    uint32_t ri = reuse && still && !a[2] && a[1] && a[4] ? rec_of(a[0], 1) : 0;
    if (ri) {
        rec_t *r = &recs[ri - 1]; uint64_t t0 = now(); int same_now = same(r, a[0], a[1], a[4], a[5]);
        if (x && x->state == FORESEEN && !same_now) st.foreseen_missed++;
        if (same_now && mode == 1) { keep(r); st.kept++, st.keep_ns += now() - t0; return 1; }
        if (same_now) {                                    // check mode: keep a copy of what keeping it would leave
            size_t n = (size_t)a[1] * BONE; if (2 * n > chk_room) chk_room = 2 * n, chk_pose = realloc(chk_pose, chk_room);
            memcpy(chk_pose, hle_ptr(MEM32(a[4] + POSE_4X4)), n); if (has_composite(a[4])) memcpy(chk_pose + n, hle_ptr(MEM32(a[4] + POSE_COMPOSITE)), n);
            checking = ri;
        }
        if (!checking) inputs(r, a[0], a[1], a[4], a[5]);
        pending = ri; st.keep_ns += now() - t0;
    }
    if (!x || x->state != CHECKED) st.old++;
    if (mode == 1 && !behind) acc_samples++, sample_t0 = now();       // the old order: what a sample costs on the game's thread
    return 0;
}

// ---- SKELETONS=resample (step 3's check)
static pose_t rw[SLOTS]; static int ran[SLOTS];
typedef struct { uint32_t model, bones, offset, error; } sample_t;
static void again(void *u, size_t i) {
    sample_t *s = u; int k = port_worker_slot(); (void)i;
    port_worker_call(SAMPLE, 6, (uint32_t[]){ s->model, s->bones, s->offset, scratch[k], rw[k].at, s->error });
    ran[k] = 1;
}
static uint64_t r_checked, r_copies, r_differ, r_probes; static size_t r_deepest; static int r_threads;
static void resample(const uint32_t a[6]) {
    sample_t s = { a[0], a[1], a[2], a[5] }; uint32_t bones = a[1];
    int threads = port_worker_threads(SLOTS), slots = port_worker_slot_count(); grow_scratch(slots, bones);
    for (int k = 0; k < slots; k++) grow_pose(&rw[k], bones), copy_pose(rw[k].at, a[4], bones), ran[k] = 0;    // as the game's sample found it
    if (r_probes < 50 || r_checked % 1000 == 0) { size_t z = port_stack_used(again, &s, 0); if (z > r_deepest) r_deepest = z; r_probes++; }
    port_parallel_on((size_t)threads, threads, again, &s);
    int took = 0;
    for (int k = 0; k < slots; k++) {
        if (!ran[k]) continue;
        took++, r_copies++; uint32_t bone; int comp;
        if (pose_differs(rw[k].at, a[4], bones, &bone, &comp) && r_differ++ < 10)
            port_log("skeletons resample: model %08X (%u bones) sampled on slot %d differs from the game's in its %s matrix of bone %u, frame %u",
                s.model, bones, k, comp ? "composite" : "world", bone, port_frames);
    }
    if (took > r_threads) r_threads = took;
    if (++r_checked % 5000 == 0) port_skeletons_report("so far");
}

void port_skeletons_sampled(const uint32_t a[6]) {         // after the game's own sample
    if (mode == 3 && a[0] && a[1] && a[4]) { resample(a); return; }
    if (sample_t0) old_ns += ((double)(now() - sample_t0) - old_ns) / 256, sample_t0 = 0;
    if (pending && recs[pending - 1].model == a[0]) {
        rec_t *r = &recs[pending - 1]; uint64_t t0 = now();
        if (checking == pending) {                               // what the game's sample left, against what keeping the last would have left
            size_t n = (size_t)a[1] * BONE; int bad = memcmp(chk_pose, hle_ptr(MEM32(a[4] + POSE_4X4)), n) || (has_composite(a[4]) && memcmp(chk_pose + n, hle_ptr(MEM32(a[4] + POSE_COMPOSITE)), n));
            int ctl_bad = 0; for (uint32_t k = 0; k < r->n; k++) ctl_bad |= memcmp(hle_ptr(r->ctl[k]), r->out[k], CONTROL_BYTES) != 0;
            st.k_checked++;
            if ((bad || ctl_bad) && st.k_differ++ < 10) port_log("skeletons check: model %08X (%u bones), frame %u: keeping its last sample would differ in its%s%s",
                a[0], a[1], port_frames, bad ? " bones" : "", ctl_bad ? " controls" : "");
        }
        outputs(r), r->pose = pose_sum(a[4], a[1], has_composite(a[4])), r->ok = r->n <= RC;
        st.keep_ns += now() - t0;
    }
    pending = checking = 0;
    if (mode != 2) return;
    early_t *x = find(a[0]);
    if (!x || x->state != CHECKED) return;
    x->state = USED; st.checked++;
    uint32_t bone = 0; int comp = 0, bad = pose_differs(pose[x - ent].at, x->result, x->bones, &bone, &comp), clocks = !as_saved(after, x);
    if (bad) st.differ++;
    if (clocks) st.clocks++;
    if (!x->restored) st.restore++;
    if ((bad || clocks || !x->restored) && st.differ + st.clocks + st.restore <= 10)
        port_log("skeletons check: model %08X (%u bones), frame %u:%s%s%s", x->model, x->bones, port_frames,
            bad ? comp ? " its composite matrices differ" : " its world matrices differ" : "", clocks ? " its controls differ" : "", x->restored ? "" : " its controls were not put back as they were");
    if (st.checked % 20000 == 0) port_skeletons_report("so far");
}

void port_skeletons_report(const char *when) {
    uint32_t timers = MEM32(TIMERS_MADE);
    port_log("Granny's timers %s: %u in all, %d registered since the start", when, timers, (int)(timers - timers_at_start));
    if (r_checked) port_log("skeletons resample %s: %llu samples, each sampled again %llu times in all on up to %d threads: %llu differ | a sample needs at most %zu KB of host stack (%llu measured)",
        when, r_checked, r_copies, r_threads, r_differ, r_deepest >> 10, r_probes);
    if (mode == 1) port_log("skeletons %s: sampled ahead in %.0f%% of %llu frames, started %llu times; a sample takes %.1f us in the old order; %llu batches too small", when,
        st.frames ? 100.0 * st.behind / st.frames : 0, st.frames, st.starts, old_ns / 1e3, st.small);
    if (st.batches) port_log("skeletons %s: %llu samples, %llu in the old order | %llu batches, %llu models sampled ahead (%.0f a batch, %.2f ms a batch): %llu used, %llu changed in between, %llu not sampled by the walk | left out: %llu for the game speed, %llu sharing controls",
        when, st.samples, st.old, st.batches, st.early, (double)st.early / st.batches, st.ns / 1e6 / st.batches, st.used, st.changed + st.late, st.unused, st.speed, st.shared);
    if (port_trace("controls")) {
        char b[2048]; int o = 0; uint64_t calls = 0, early = 0;
        for (int i = 0; i < NWATCHED; i++) { calls += w_calls[i], early += w_early[i]; if (w_calls[i] && o < 1900) o += snprintf(b + o, sizeof b - o, " %s %llu/%llu", WATCHED[i].name, w_early[i], w_calls[i]); }
        port_log("skeletons controls %s: %llu calls on a model waiting for its turn, of %llu (waiting/all:%s)", when, early, calls, b);
    }
    if (mode == 2) port_log("skeletons check %s: %llu compared: %llu bones differ, %llu controls differ, %llu controls not put back", when, st.checked, st.differ, st.clocks, st.restore);
    if (reuse && mode == 1 && st.frames) port_log("skeletons kept %s: %llu of %llu samples kept from the last (%llu at their turn, %llu in a batch), %llu left out of batches as likely kept (%llu then not), %u models remembered; tests %.3f ms a frame",
        when, st.kept + st.kept_ahead, st.samples, st.kept, st.kept_ahead, st.foreseen, st.foreseen_missed, nrecs, st.keep_ns / 1e6 / st.frames);
    if (reuse && mode == 2) port_log("skeletons check %s: %llu samples that would be kept compared with the game's: %llu differ", when, st.k_checked, st.k_differ);
}
