# Plan A: translated code on several threads, then skeletons on all cores

Written 12 December 2026, for your agreement before any building starts. It covers stages 2 and 3 (skeleton part) of [cores-and-gpu-plan.md](cores-and-gpu-plan.md). Each step ends with measurements, the docs and a commit.

## What it gets you, honestly

In Roma et Nero, Granny's sampling of skeletons is 23% of a paused frame, about 16 ms of the 70 ms. Only the sampling can go to other cores. The rest of each skeleton's update stays in order on the main thread: animation controls, sounds, and marking what has changed.

| Roma et Nero | Today | After plan A (estimate) |
|---|---|---|
| Paused | 14 frames a second | 17 to 18 |
| Normal speed | 8 | about 9 |
| Fast | 5 | about 5.5 |

Caralis, with about 200 skeletons, gains a few percent.

On its own this is a modest gain. Its larger value is step 1: once translated code can run on several threads, plan B can follow. Plan B runs the simulation and the drawing side by side and is the bigger gain in big cities. After step 1 is measured, B could also come before steps 2 to 4.

## How the work is split

Today each frame walks a queue of animated models in a fixed order. For each model it:

1. sets the game speed on its animations if the speed changed;
2. advances its clock;
3. has Granny work out the bones (the sampling);
4. updates animations and sounds, and marks what changed;
5. updates the model's children, including skeletons nested in it.

The new order:

- **Before the walk:** the main thread lists every model the walk will sample, in the walk's own order and with the same rules for nested models. It does steps 1 and 2 for each, in that order.
- **Then:** worker threads sample all of them at once. Each model is written only to its own bones, so the order in which workers finish changes nothing.
- **Then the walk runs as today,** except that Granny's sampling is not done a second time for the models already done.

A model that shares its animations with another model (the game's copy function allows that) is done by one worker, in order. A frame in which the game speed changes runs entirely the old way.

## Steps

### 1. Per-thread state for translated code, measured first (1 to 2 days)

Several things are now held once for the whole program and become per-thread:

- the registers (`g_machine`);
- the floating-point stack and its rounding setting;
- the SSE registers and their control register;
- the per-call bookkeeping: the alias entry, the loop counter and the lookup cache;
- on our side, the three values that hand an import call to its shim.

The change is made in `port/patch_runtime.py`, behind a switch, so the current build stays available.

- **Build:** everything is recompiled into separate folders, and the old program stays untouched.
- **Measure:** Caralis without a frame limit, and Roma et Nero paused and at normal speed, against today's build.
- **Check:** `tools/difftest_fast.py` and `tools/ehdiff.sh`, pictures, and ten minutes of Caralis.
- **Go or stop:** at most 3% slower on one thread. If it is more, I try a faster way to reach per-thread data, which reads it through the thread register in two instructions. If that fails too, I report back with numbers before going on.

### 2. A pool of worker threads (1 to 2 days)

- **Our own threads, not GCD's.** Translated code needs large stacks, and GCD's threads have 512 KB. Each worker also needs its own guest stack and thread block, set up once. *Changed on 12 December: GCD after all (`dispatch_apply`), as the side session proposed. Each batch borrows a guest stack and thread block, and a job's host stack use is measured before it runs on GCD's threads. See "Step 2: done".*
- **How many:** one per performance core, minus the main thread. Fewer in Low Power Mode or when the Mac runs hot, checked at every batch.
- **How work is handed out:** in many small pieces, through a shared counter. This works on any Mac, without a fixed number of cores.
- **While the workers run:** the main thread waits and keeps the machine lock. Sound and timer threads then wait, as they do today while the main thread runs.
- **Imports on a worker:** a worker may only call imports that are safe on any thread (memory, clocks). Any other import stops with a clear message instead of racing.

### 3. Make Granny safe to call at once (half a day)

- **Granny's built-in timers.** Granny times its own functions through a global "current block" pointer and shared counters. The game never reads them; there is no import that could. They are switched off in Granny's translated code, which makes no other difference. *Changed when built: they are registered ahead of time instead. See "Step 3: done".*
- **One-time setup.** Granny's one-time setup (its choice of SIMD routines) already runs in the first frames, which stay on one thread.
- **Scratch poses.** Each worker gets its own scratch pose, created with the same Granny call the game uses. The game's single shared one (at 0xD1A014) is not used by workers.

### 4. Skeletons on all cores (2 days)

- Hooks only through the game's own tables, as with the trackpad and the animation cache. No changes to the game's code.
- `SKELETONS=1` turns it off.
- `SKELETONS=check` keeps the old order and calls Granny at the old place, then compares the result with the workers' result for every skeleton, every frame, bit for bit. The comparison covers the bones and the animation clocks. A difference is logged and switches the parallel path off.
- Checked in Caralis, Nicomedia and Roma et Nero, several minutes each, before it is on by default.

### 5. Measure, docs, commit (half a day)

Processor, energy and graphics time in Caralis at 60 and on battery at 30, and Roma et Nero at the three speeds. Then the docs, and a commit.

## Step 1: done, 12 December 2026

Translated code can now run on several threads at once, in a separate build. Nothing runs on more than one thread yet, so the game plays exactly as before.

**What changed.** `-DRECOMP_THREADS` (in `port/patch_runtime.py`) moves everything translated code keeps between instructions into one block per thread:

- the registers;
- the x87 stack and its control word;
- the SSE and MMX registers;
- the alias entry;
- the loop counter;
- the lookup cache.

A thread's block is set up the first time it enters translated code. Two values that pass an import call to its shim are per thread too. Guest memory stays shared, as it is on Windows.

**Cost.** Clang finds the block once per function, so a translated function pays one short call at entry, and the code is 0.2% larger. That is too little to measure:

| | Today's build | Per-thread build |
|---|---|---|
| Roma et Nero paused | 13.7 / 13.9 frames a second | 14.2 / 13.9 |
| Roma et Nero normal speed | 7.7 / 8.1 | 7.8 / 7.9 |
| Caralis, no frame limit | 64.2 / 64.4 | 64.0 / 64.3 |

The two builds were run alternately, twice each. Processor power in Caralis was 6.56 W against 6.63 W, which is within the noise. The faster fallback (reading the block through the thread register) isn't needed.

**Build and run:**

1. `port/lift_cc.sh work/lift/gen2 work/lift/mt -Ithird_party/pcrecomp/runtime/win32hle -DRECOMP_THREADS`
2. For each DLL, `port/lift_cc.sh work/lift/dll/<name> work/lift/dll/<name>/mt -DRECOMP_THREADS`
3. `make -f port/Makefile THREADS=1`, which builds `work/port/caesar4-mt`
4. Run it with `BIN=work/port/caesar4-mt port/run.sh`

**Checks:**

- **Today's build is unchanged.** With the new header, all 384 translated objects (game and DLLs) compile byte for byte the same as the ones in use. For the same reason the translation tests (`tools/difftest_fast.py`, `tools/ehdiff.sh`) would give the same answers, so they weren't run again.
- **Pictures.** At frames 1200, 1500 and 1800 of Caralis, the per-thread build differs from today's in 0.08–0.22% of pixels. Two runs of today's build differ in 0.04–0.18%, so the difference is the usual noise of a real-time game.
- **Loading.** Roma et Nero and Caralis load and play.
- **Long play.** Caralis for ten minutes at the fastest speed: 37,560 frames at 60 a second, with no faults. The city ran on to 154 BC with 2,670 people, and the last picture looks normal.

**Not checked:**

- Two threads running translated code at the same time. That is step 2.
- Sound heard by a person. The test runs had the volume at zero, though the sound threads ran.

**Also changed.** The link step no longer copies mtld3d's library over `work/port/libd3d9.dylib` every time. It replaces it only when mtld3d has changed, and by a new file, so a game that is already running keeps its copy.

## Step 2: done, 12 December 2026

The THREADS=1 build can run translated code on all cores. Nothing in the game uses it yet: that comes in step 4. Today's build has the same code, but there it runs every job on the calling thread, one after another.

**How it works** (`port/workers.c`):

- `port_parallel(n, job, ctx)` runs `job(ctx, i)` for every `i` below `n` and returns when all are done.
- **Threads.** It uses GCD's `dispatch_apply` with the queue GCD picks for the caller (`DISPATCH_APPLY_AUTO`), as the side session proposed. The game's thread takes part too. No threads of our own wait between frames.
- **How many.** The number of batches caps how many threads take part: one per performance core (12 on this Mac), 4 in Low Power Mode or when the Mac runs hot. `WORKERS=<n>` sets it.
- **Sharing the work.** Each batch takes pieces through a shared counter, eight pieces a thread, so a slower core simply takes fewer.
- **What a batch borrows.** A guest stack (1 MB) and a thread block, from a set made once. It keeps its thread's registers and floating-point state as they were, so the game's thread can take part from the middle of translated code.
- `port_worker_call(va, n, args)` calls a translated function inside a job, without the machine lock. The thread that called `port_parallel` holds the lock, so sound and timer threads wait as they do whenever the game's thread runs.
- **Windows functions.** A job may call only those that are safe on any thread: the heap (it has its own lock), clocks, last error and interlocked operations. Any other stops the game with its name, instead of racing. A job never hands the machine to another thread.
- `port_stack_used(job, ctx, i)` measures how much host stack a job needs, on a thread with a painted stack.

**Checks:**

| Check | Result |
|---|---|
| `WORKERS=test`: six translated D3DX maths functions (multiply, inverse, slerp, rotation, normalize, affine transformation) on 20,000 cases, once one call at a time, then 20 times in parallel | 0 differences, bit for bit; 12 threads took part; 7.5 ms one at a time, 0.6 ms in parallel |
| `WORKERS=guard`: a job calls `Sleep` the way translated code calls imports | The game stops: "a job on another core called Sleep, which is only safe on the game's own threads" |
| Cost of `port_parallel` itself, 1,750 empty jobs | About 2 µs |
| Host stack | A maths job needs 4 KB; GCD's threads have 512 KB. Granny's sampling is measured in step 4 before it runs there. |
| Today's build: the same test, jobs one after another | 0 differences |
| Both builds: Caralis at the fastest speed | Loads and plays, no faults |

**Not checked yet:** Low Power Mode and heat. They are read through `NSProcessInfo` at every batch but weren't simulated.

## Step 3: done, 12 December 2026

Granny's sampling is safe to run on several threads at once. The game doesn't do that yet; that is step 4.

**Granny's timers.** Granny times 110 of its own functions. Each registers its timer the first time it runs: it sets a flag, takes the next record of a table and keeps its address. Two threads doing that at once could use a record that is still zero, and so write near address zero.

`port_skeletons_init` registers all 110 at the start, through Granny's own function. `port/granny_timers.py` finds them in Granny's translated code and checks each has the expected instructions; the build writes the list to `work/port/gen/granny_timers.inc`.

After that, threads share only Granny's statistics: the "current timer" pointer and the counters. Every value that pointer ever holds is a registered record, so every write stays inside Granny's timer table, and the game never reads it.

Switching the timers off instead would have meant changing 110 places in Granny's code. It would save the clock reads, about 1% of a big-city frame, which isn't worth that change now.

**The scratch pose.** Each worker slot gets its own (`port_skeletons_scratch`), made with `GrannyNewLocalPose` as the game makes its one shared pose, and grown the same way.

**Granny's choice of SIMD routines.** It is made once on loading. Two threads making it at once would write the same four values.

**`SKELETONS=check`.** After each sample the game makes, the same model is sampled again on every worker slot at once, each into a pose of its own. Each result is compared with the game's, bit for bit. The game's sample has already moved the animations' clocks on, so sampling again only reads them. Every 5,000 samples the log says how many differed, and how much host stack one sample needed.

| City | Samples | Sampled again | Threads | Differ | Host stack a sample needs |
|---|---|---|---|---|---|
| Caralis, fastest speed | 95,000 | 378,000 | up to 12 | 0 | at most 4 KB (GCD's threads have 512 KB) |
| Roma et Nero, normal speed | 930,000 | 5.3 million | up to 12 | 0 | at most 4 KB |

In both runs, no timer was registered after the start. Today's build runs the same check one copy at a time: 95,000 samples in Caralis, 0 differ.

**Not covered.** Two different models sampled at once. The check samples one model on many threads, so it tests Granny's shared state, the scratch poses and the stacks, but not whether one model's sampling disturbs another's. Step 4's check compares the whole frame.

## Risks

- **Per-thread data may cost more than 3% on one thread.** Step 1 measures this before anything else is built on it.
- **The game may read one model's bones while updating another in the same walk.** Nothing found does, but not every virtual call could be followed. Check mode catches it, every frame.
- **The game's own atomic instructions are translated as plain ones.** Granny has none, and only Granny runs on workers in this plan. Plan B will have to deal with this.
- **Energy.** Spreading the same work over cores doesn't reduce it. Measured in step 5. Fewer cores are used on low power.

## Not in this plan

- The walk of the scene (stage 4).
- The simulation side by side with drawing (plan B).
- Unpacking files on loading in parallel (stage 3's loading part, after the play work).
- The mtld3d production build (at most a few percent).
