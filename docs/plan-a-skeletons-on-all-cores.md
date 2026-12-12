# Plan A: translated code on several threads, then skeletons on all cores

Written 12 December 2026, for your agreement before any building starts. It covers stages 2 and 3 (skeleton part) of [cores-and-gpu-plan.md](cores-and-gpu-plan.md). Each step ends with measurements, the docs and a commit.

## What it gets you, honestly

In Roma et Nero, Granny's sampling of skeletons is 23% of a paused frame, about 16 ms of the 70 ms. Only the sampling can go to other cores. The rest of each skeleton's update stays in order on the main thread: animation controls, sounds, and marking what has changed.

*Corrected 12 December 2026: the runs below called "normal speed" clicked (1124, 777), which is the game's **Slow** speed; Normal is (1156, 777) and Fast (1188, 777), as the game's own tooltips show. Those rows are relabelled Slow. Roma et Nero at real Normal speed runs at about 4.4 frames a second (see the [cores and graphics plan](cores-and-gpu-plan.md)).*

| Roma et Nero | Today | After plan A (estimate) |
|---|---|---|
| Paused | 14 frames a second | 17 to 18 |
| Slow speed | 8 | about 9 |
| Normal, the save's own speed (called fast until 12 December) | 5 | about 5.5 |

Caralis, with about 200 skeletons, gains a few percent.

*Measured in step 5: paused 13.3 to 15.6 frames a second, Slow speed 7.4 to 8.5, and Caralis unchanged. See "Steps 4 and 5: done".*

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
- **Measure:** Caralis without a frame limit, and Roma et Nero paused and at Slow speed, against today's build.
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
- `SKELETONS=1` turns it off. *Changed when built: `SKELETONS=0` turns it off, as `ANIMTABLES=0` does.*
- `SKELETONS=check` keeps the old order and calls Granny at the old place, then compares the result with the workers' result for every skeleton, every frame, bit for bit. The comparison covers the bones and the animation clocks. A difference is logged and switches the parallel path off. *As built: check mode always keeps the game's own sample, so a difference is logged and counted, and there is nothing to switch off.*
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
| Roma et Nero Slow speed | 7.7 / 8.1 | 7.8 / 7.9 |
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

**`SKELETONS=resample`** (called `SKELETONS=check` until step 4 took that name). After each sample the game makes, the same model is sampled again on every worker slot at once, each into a pose of its own. Each result is compared with the game's, bit for bit. The game's sample has already moved the animations' clocks on, so sampling again only reads them. Every 5,000 samples the log says how many differed, and how much host stack one sample needed.

| City | Samples | Sampled again | Threads | Differ | Host stack a sample needs |
|---|---|---|---|---|---|
| Caralis, fastest speed | 95,000 | 378,000 | up to 12 | 0 | at most 4 KB (GCD's threads have 512 KB) |
| Roma et Nero, Slow speed | 930,000 | 5.3 million | up to 12 | 0 | at most 4 KB |

In both runs, no timer was registered after the start. Today's build runs the same check one copy at a time: 95,000 samples in Caralis, 0 differ.

**Not covered.** Two different models sampled at once. The check samples one model on many threads, so it tests Granny's shared state, the scratch poses and the stacks, but not whether one model's sampling disturbs another's. Step 4's check compares the whole frame.

## Steps 4 and 5: done, 12 December 2026

Granny samples the skeletons of each walk on the worker threads, ahead of the walk, while the game falls behind its frame limit. All of it is in `port/skeletons.c`, hooked through the game's import table. Nothing in the game's code is changed.

**How it works.** Each frame the game walks a list of animated models. For each one that needs it, the update sets the model's clock, has Granny sample it, then goes on with animations, sounds and children. The port hooks the clock call:

1. When the walk sets the clock of its first sampled model, the port lists the rest of the walk with the update's own rules. A model is listed if it is flagged as needing an update, has animations, and is either always sampled or still before its stop time.
2. Each listed model gets a job on a worker. The job sets its clock as the walk would and samples it into a pose of ours. Granny writes every bone and reads none, so the pose needn't start as a copy of the game's (the pattern check below).
3. At the model's own turn, the walk sets its clock again. Nothing moves, because the time is the same. Then the sample hook copies our pose into the game's instead of sampling.

Not listed, so sampled in the old order:
- models nested in other models, which come through the children's update;
- a model that shares an animation control with one already listed;
- a frame in which any listed model's game speed differs from the first one's: that frame's batch is dropped.

Granny's "current timer" pointer is saved and put back around a batch. The workers round as the game's thread does.

**Safety at each turn.**
- When the walk reaches a model, the port checks its animation controls before the game sets its clock. They must be byte for byte as our sample left them, and the model must hold the same controls in the same order.
- If anything differs, the clock values our sample moved are put back wherever nothing else has written them since. The model is then sampled in the old order.
- The same check runs again at the sample. A model the walk never reaches is counted and logged.

**When it runs.** Only when it helps:
- **Starting.** It starts when a frame's work takes more than 95% of the frame limit's period. It stops when the frame would fit in 90% without it; that estimate uses the time one sample takes in the old order, measured as it runs.
- **Thread count.** A batch gets one thread per 150 models (`SKELETONS_PER_THREAD`), up to the worker cap. A batch that would get one thread runs the old way.
- **Default.** It is the default in the THREADS=1 build. `SKELETONS=0` turns it off.

**Checks.**

| City | Check | Result |
|---|---|---|
| Caralis, 75 s | `SKELETONS=check`: samples ahead, then the game samples in the old order and bones and clocks are compared bit for bit | 280,000 compared, 0 differ |
| Roma et Nero, Slow speed | the same | 5.9 million compared, 0 differ |
| Nicomedia, 15,550 people | the same | 2.28 million compared, 0 differ |
| Caralis and Roma et Nero | `TRACE=controls`: calls to Granny's 14 control functions and FreeModelInstance on a model sampled ahead and still waiting for its turn | 0 (of 6,736 and 100,268 calls by the city being ready; none logged in the whole run) |
| Caralis and Roma et Nero | `SKELETONS_AUDIT`: all writable guest memory (0.9 and 1.9 GB) compared before and after one batch on one thread | All writes in our poses, the scratch poses, the controls, the stack and Granny's timers. 3 bytes in Granny's root timer record, its statistics, which the game never reads |
| Caralis and Roma et Nero | `SKELETONS=check` with `SKELETONS_FILL=1`: our pose filled with a pattern before sampling | 500,000 and 3.5 million compared, 0 differ |
| Caralis | `SKELETONS=check` on the final code | 420,000 compared, 0 differ; today's one-thread build: 380,000, 0 differ |

In check mode the controls are put back after the workers' sample, and every model had them back exactly: 0 not put back.

**Measurements.**

Each figure is the average of two runs, alternating, on the THREADS=1 build, with the settings copied from today's game (`work/port/user-test`). Power is the game's own, as `tools/measure.py` reads it. "30" is the limit the port uses on battery, set with `fps 30`.

| Roma et Nero | Old order | Ahead, 4 threads | 8 threads | All cores (12) |
|---|---|---|---|---|
| Paused: frames a second | 13.3 | 15.3 | 15.5 | 15.6 |
| Paused: power, CPU | 6.0 W, 108% | 6.8 W, 133% | 7.0 W, 144% | 7.0 W, 151% |
| Paused: energy a frame | 0.45 J | 0.45 J | 0.45 J | 0.45 J |
| Slow speed: frames a second | 7.4 | 8.4 | 8.4 | 8.5 |
| Slow speed: power, CPU | 5.7 W, 109% | 6.3 W, 123% | 6.3 W, 128% | 6.2 W, 131% |
| Slow speed: energy a frame | 0.77 J | 0.75 J | 0.75 J | 0.73 J |

| Caralis | Old order | Ahead (default) |
|---|---|---|
| Limit 60 | 48.8 frames a second, 6.06 W, 114% | 49.3, 6.14 W, 113% |
| Limit 30 | 30.0, 3.98 W, 70% | 30.0, 4.00 W, 70% |

- **Roma et Nero gets 17% more frames paused and 15% more at Slow speed**, the estimate's range. The energy for each frame stays the same, so power rises with the frame rate.
- **Four threads give nearly all of it.** A batch of 5,600 models takes 13 ms on 4 threads and 9 ms on 12, out of a 64 ms frame, and the rest of the frame stays on the game's thread. Low Power Mode already caps the workers at 4. These runs still copied the game's pose first; without the copy a batch on 12 threads takes 8.8 ms instead of 9.0.
- **Caralis doesn't change**, at 60 or at 30. Its batches are small: about 100 models, which run the old way, or about 340 on 3 threads. With these settings Caralis doesn't reach 60. An earlier run with the settings of the time did, 59.7 against 59.6, with the same power.
- Not measured: Normal and Fast speed, and a real battery. The 30 limit stands in for the battery.

## Kept samples: done, 12 December 2026

While the game is paused nothing moves, yet the game sampled every skeleton every frame: in Roma et Nero about 2,300 samples a frame, on all cores. Now a model whose sample would have exactly the inputs of its last one keeps that sample's bones.

**How it works.** This is in `port/skeletons.c`.

- A sample's inputs are:
  - its arguments;
  - the model instance;
  - the bindings in its ring;
  - its controls' first 0x6C bytes;
  - Granny's data: skeletons, animations and their detail tables.

  Its outputs are the pose and those control bytes, as step 4's audit showed.
- For each model the port remembers three things from its last sample:
  - the inputs;
  - the control bytes the sample left;
  - a checksum of the pose.
- **Kept when everything matches.** At the next sample, three conditions must hold:
  - all inputs match byte for byte;
  - no animation table or Granny file changed in between (`port_granny_changes`, counted in `port/animtables.c`);
  - the pose still has its checksum.

  Then the controls get the bytes the last sample left, and the pose stays as it is.
- A freed model is forgotten, through a hook on FreeModelInstance.
- **Only while the game is paused.** All of this happens only while the walk's clock stands where it was the frame before. When the clock moves, no animated model can keep its sample. So nothing is noted or tested, and a frame at any speed costs what it did before.
- **A paused city wakes no workers.** A model likely to keep its sample is left out of the batch: its controls are as at its last sample, and its clock already stands where the walk sets it. The full test at its turn decides.
- **The game's scratch pose (0xD1A014) may stay as it was.** Only the game's own Update reads it, and only to hand it to the sample.
- `SKELETONS_REUSE=0` turns it off.

**Checks:**

| Check | Result |
|---|---|
| `SKELETONS=check`, Roma et Nero, paused then Slow then Normal: every sample that would be kept is still made by the game, then compared | 1.7 and 1.3 million in two runs: 0 differ, in bones or in control bytes |
| The same in Caralis, paused from frame 2600 | 288,000: 0 differ |
| Kept for real in Roma et Nero, with `TRACE=controls` | 1.86 million kept. Of the models left out of a batch, 0 then failed the full test. 0 Granny control calls on models waiting for their turn |
| The paused picture | As before |

**Measured.** Roma et Nero was run 4 times each way, in alternating order. Caralis was run twice each way.

| | Off | On |
|---|---|---|
| Roma et Nero paused | 15.5 frames a second, 6.9 W, 150% | 16.2, 5.4 W, 110% |
| Roma et Nero, Slow speed | 8.2 to 8.4 | 7.7 to 8.3 |
| Roma et Nero, Normal speed | 4.1 to 4.5 | 4.2 to 4.4 |
| Caralis, limit 60 | 47.6 to 47.9, 5.7 to 5.9 W | 47.3 to 47.7, 5.7 to 5.8 W |
| Caralis, limit 30 | 30.0, 3.8 to 4.0 W | 30.0, 3.9 W |

- **Paused, Roma et Nero uses a fifth less power and gets 5% more frames.** Each frame takes 0.33 J instead of 0.45.
- **Frames rose less than the 14% estimated** from step 5's 8.8 ms batch. In these runs a paused frame's batches were about 1,100 models and 2 ms, and the tests take about 1 ms a frame on the game's thread.
- **At Slow and Normal speed nothing changes.** Those frames run the same code with it on as with it off; the spread is the noise of a running simulation, and the energy a frame is the same.
- **Memory:** about 32,000 models remembered in Roma et Nero, about 40 MB.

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
