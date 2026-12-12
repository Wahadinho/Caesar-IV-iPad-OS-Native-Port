// Granny's skeletons on several threads (docs/plan-a-skeletons-on-all-cores.md, steps 3 and 4). Step 3 makes sampling safe there:
// - Granny's timers. Each timed function registers its timer the first time it runs, and two threads doing that at once could use
//   a record that is still zero. port_skeletons_init registers all of them at the start, Granny's own way (the list is
//   work/port/gen/granny_timers.inc, from port/granny_timers.py). After that, threads share only Granny's statistics counters,
//   which the game never reads, and every such write lands in Granny's timer table.
// - The scratch pose. The game gives the same scratch pose to every sample (0xD1A014). Each worker slot gets its own
//   (port_skeletons_scratch), made with GrannyNewLocalPose as the game's is, and grown as the game's grows.
// - Granny's choice of SIMD routines is made once, on loading; two threads making it at once would write the same values.
// SKELETONS=check: after each sample the game makes, the same model is sampled again on every worker slot at once, into poses of
// their own, and each result is compared with the game's, bit for bit. The game's sample has already moved the animations' clocks
// on, so sampling again only reads them. Every 5000 samples, and when the city is ready, the log says how many differed and how
// much host stack a sample needed at most (GCD's threads have 512 KB).
#include "port.h"
#include "granny_timers.inc"
extern uint32_t port_frames;

enum { REGISTER = 0x500423E0, TIMERS_MADE = 0x500890E0,                  // Granny's own: a timer record for a name, and how many there are
    SAMPLE = 0x50056650, NEW_LOCAL = 0x500593C0, FREE_LOCAL = 0x500593D0,  // SampleModelAnimationsAcceleratedLOD, New/FreeLocalPose
    NEW_WORLD = 0x5005B530, FREE_WORLD = 0x5005B540, WORLD_4X4 = 0x50059C90, WORLD_COMPOSITE = 0x5005B5C0,     // and the world pose's
    SLOTS = 32, BONE = 64 };                   // as many as workers.c has; a bone's matrix

static uint32_t timers_at_start;
void port_skeletons_init(void) {
    int made = 0;
    for (size_t i = 0; i < sizeof GRANNY_TIMERS / sizeof *GRANNY_TIMERS; i++) {
        uint32_t flags = GRANNY_TIMERS[i].flags, bit = GRANNY_TIMERS[i].bit, name = GRANNY_TIMERS[i].name;
        if (MEM8(flags) & bit) continue;       // its function ran already
        MEM32(flags) |= bit; MEM32(GRANNY_TIMERS[i].record) = hle_call_guest(REGISTER, 1, &name); made++;
    }
    timers_at_start = MEM32(TIMERS_MADE);
    port_log("Granny's timers: %d of %zu registered now, %u in all", made, sizeof GRANNY_TIMERS / sizeof *GRANNY_TIMERS, timers_at_start);
}

// ---- each slot's own poses, made and grown on the game's thread before a batch
static uint32_t scratch[SLOTS], scratch_bones[SLOTS], world[SLOTS], world_bones[SLOTS], world4[SLOTS], worldc[SLOTS];
static void grow(int slots, uint32_t bones, int with_world) {
    for (int s = 0; s < slots && s < SLOTS; s++) {
        if (scratch_bones[s] < bones) {
            if (scratch[s]) hle_call_guest(FREE_LOCAL, 1, &scratch[s]);
            scratch[s] = hle_call_guest(NEW_LOCAL, 1, &bones), scratch_bones[s] = bones;
        }
        if (with_world && world_bones[s] < bones) {
            if (world[s]) hle_call_guest(FREE_WORLD, 1, &world[s]);
            world[s] = hle_call_guest(NEW_WORLD, 1, &bones), world_bones[s] = bones;
            world4[s] = hle_call_guest(WORLD_4X4, 1, &world[s]), worldc[s] = hle_call_guest(WORLD_COMPOSITE, 1, &world[s]);
        }
    }
}
uint32_t port_skeletons_scratch(void) { return scratch[port_worker_slot()]; }

// ---- SKELETONS=check
typedef struct { uint32_t model, bones, offset, error; } sample_t;
static int ran[SLOTS];
static void again(void *u, size_t i) {
    sample_t *s = u; int k = port_worker_slot(); (void)i;
    port_worker_call(SAMPLE, 6, (uint32_t[]){ s->model, s->bones, s->offset, scratch[k], world[k], s->error });
    ran[k] = 1;
}
static uint64_t checked, copies, differ, probes; static size_t deepest; static int threads;
void port_skeletons_report(const char *when) {
    uint32_t timers = MEM32(TIMERS_MADE);
    port_log("Granny's timers %s: %u in all, %d registered since the start", when, timers, (int)(timers - timers_at_start));
    if (checked) port_log("skeletons check %s: %llu samples, each sampled again %llu times in all on up to %d threads: %llu differ | a sample needs at most %zu KB of host stack (%llu measured)",
        when, checked, copies, threads, differ, deepest >> 10, probes);
}
void port_skeletons_sampled(const uint32_t a[6]) {
    static int mode = -1; if (mode < 0) { const char *e = getenv("SKELETONS"); mode = e && !strcmp(e, "check"); }
    if (!mode || !a[0] || !a[1] || !a[4]) return;
    sample_t s = { a[0], a[1], a[2], a[5] }; uint32_t result = a[4], bones = a[1];
    int slots = port_worker_slots(SLOTS); grow(slots, bones, 1);
    uint32_t r4 = hle_call_guest(WORLD_4X4, 1, &result), rc = hle_call_guest(WORLD_COMPOSITE, 1, &result);
    for (int k = 0; k < slots; k++) {          // each copy starts from what the game's pose holds, as the game's sample did
        ran[k] = 0; memcpy(hle_ptr(world4[k]), hle_ptr(r4), bones * BONE);
        if (rc && worldc[k]) memcpy(hle_ptr(worldc[k]), hle_ptr(rc), bones * BONE);
    }
    if (probes < 50 || checked % 1000 == 0) { size_t z = port_stack_used(again, &s, 0); if (z > deepest) deepest = z; probes++; }
    port_parallel((size_t)slots, again, &s);
    int took = 0;
    for (int k = 0; k < slots; k++) {
        if (!ran[k]) continue;
        took++, copies++;
        int bad4 = memcmp(hle_ptr(world4[k]), hle_ptr(r4), bones * BONE) != 0, badc = rc && worldc[k] && memcmp(hle_ptr(worldc[k]), hle_ptr(rc), bones * BONE);
        if (bad4 || badc) {
            if (differ++ < 10) {
                uint32_t b = 0; const uint8_t *x = hle_ptr(bad4 ? world4[k] : worldc[k]), *y = hle_ptr(bad4 ? r4 : rc);
                while (b < bones && !memcmp(x + b * BONE, y + b * BONE, BONE)) b++;
                port_log("skeletons check: model %08X (%u bones) sampled on slot %d differs from the game's in its %s matrix of bone %u, frame %u",
                    s.model, bones, k, bad4 ? "world" : "composite", b, port_frames);
            }
        }
    }
    if (took > threads) threads = took;
    if (++checked % 5000 == 0) port_skeletons_report("so far");
}
