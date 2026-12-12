# Plan: using all the cores and the graphics chip

Proposed 11 December 2026. Nothing here has started. Each stage starts only when its own plan is agreed. This is steps 4 and 5 of "What is left" in [playable-results.md](playable-results.md).

## What the measurements and the code say

In Caralis at 60 frames a second, one core does nearly all the work. The graphics chip is 15 to 30% busy, and the other 15 cores of this Mac are almost idle. The main thread's time goes to:

| Part | Share | What it is |
|---|---|---|
| Working out what to draw | 33% | A walk over the scene: visibility tests, level of detail, building a sorted list of things to draw. Spread over about 160 small functions. Models are walked bone by bone, buildings included |
| Drawing that list | 32% | 14 points in D3DX effects (mostly `CommitChanges` and `BeginPass` for every item), about 8 in setting effect values, 6 in Direct3D calls |
| People and their decisions | 13% | The city simulation |
| Skeletons | 12% | Granny works out bone positions; 7 points are one Granny call per model |
| Bounds and sorting | 7% | Updating bounding boxes of moved things, sorting the list |
| Animation detail tables | 4% | Granny computes a table the first time an animation plays on a model; this is also most of loading |

Facts that shape the plan:

- **The graphics chip already does the skinning.** The processor only works out bone positions. Moving those to the graphics chip would mean rewriting Granny's closed format in Metal, and the game needs them back on the processor (aiming, falling, carried goods). So skeletons go to more cores, not to the graphics chip.
- **Loading is mostly computing animation detail tables, not reading files.** The tables depend only on the game's data, so they can be computed once and kept on disk.
- **The engine hands over a sorted list of things to draw.** It lies in memory that our own code can read, so a new walk or a new renderer can be checked item by item against the original.
- **Translated code can only run one thread at a time.** Its registers and floating-point state are single global variables. Each part has to become our own code first, or the translated code has to learn to run on several threads.
- **The game has a loading thread that it never uses** (`TDataLoadingThread`). It is a hint that the engine was meant to load in the background.

## Rules, agreed with you

- Split each big job into many small pieces that any core can take. Don't give each part of the game its own core.
- The result is the same on any number of cores: each piece writes to its own place, and the pieces are joined in a fixed order. Saves stay compatible and tests keep comparing.
- Adapt to the Mac it runs on, never to a fixed number of cores. The system chooses how many cores to use, and uses fewer when other apps are busy. Cut work into several times more pieces than there are cores, so fast cores take more.
- Keep small jobs on one core, because waking cores costs energy.
- Use fewer cores in Low Power Mode or when the Mac is hot; loading may use all of them because it is short. Maybe an option "Cores: automatic / fewer on battery" in the Settings window.
- Measure energy at the same frame rate, not only frames. More cores must not mean more watts overall.

## Stages

Times are rough guesses of working time, not promises.

| Stage | What you will notice | What changes | Risk | Time |
|---|---|---|---|---|
| 1. Measure, and keep the animation tables | Cities load faster from the second time; fewer short stalls when new animations appear | Counters per frame, a loading profile; then the detail tables are saved to disk and read back | Low: tables must come back identical; deleting the file undoes it | 1 day |
| 2. Translated code on several threads | Nothing yet | Registers and floating-point state per thread, everything retranslated; a pool of workers for self-contained translated work | Medium: could cost speed on one thread, and errors would be hard to find. Kept behind a build switch | 3 to 5 days |
| 3. Loading and skeletons on all cores | Faster loading the first time; bigger cities stay smooth | Files unpacked in parallel; bone positions of all models worked out in parallel, the rest of each model's update in the old order | Medium | 2 to 3 days |
| 4. Our own walk of the scene, then split | Less power at 60, smooth big cities | The 33% rewritten as our own code, producing the same list (compared every frame); then split by map region | High: about 160 functions; the list must match item for item | 1 to 2 weeks |
| 5. Our own renderer: decide then | Less power, more room on the graphics chip | Draws the list with Metal directly: real instancing, one block of values per frame instead of one per item | High; the decision is yours, after stage 4 is measured | Several weeks |
| 6. Direct3D calls on their own thread | Little; about 6% | Our Direct3D layer queues calls for a second thread, like Wine does | Medium for a small gain | 2 to 3 days |
| 7. People on another core | At most about 15% more frames in Caralis | The simulation runs for the next frame while this one is drawn; drawing needs its own copy of people's poses | High; last, or never | 1 week or more |

Changes against the order you agreed with the other session:

- Stage 1 comes first. It removes work instead of spreading it, needs no threads, and gives the measurements the later stages need.
- The Direct3D thread moves from third to sixth place. mtld3d already does its encoding on threads of its own, and our layer is only about 6%.

Each stage is measured the same way before and after: processor time, energy and graphics time in Caralis at 60, still and moving, plus loading time. Pictures and saves have to stay the same.

## Not planned

- **Bone positions on the graphics chip.** See above. Weighed again on 12 December 2026, after plan A, with Roma et Nero on all cores:
  - **What is left to gain.** Sampling now holds the game's thread for 8.8 ms of a 64 ms paused frame (14%) and of a 118 ms frame at Slow speed (7%). Even with free sampling on the graphics chip, Roma et Nero would go from 15.6 to at most 18 frames a second paused, and from 8.5 to at most 9.2 at Slow speed (at real Normal speed, about 4.4 frames a second, even less). In Caralis sampling is about 1.2 ms a frame, so at most about 7% of one core.
  - **Room on the chip.** It is 8 to 13% busy in Roma et Nero, so there is room.
  - **Cost.** Granny's sampling would have to be written again in Metal from the translated code: its curve formats, blending of several animations, loops and quaternions. That is weeks of work. The game reads the poses back in the same frame, so the game's thread would wait for the chip every frame. Results would no longer match bit for bit, so check mode could only compare within a tolerance.
  - **Better uses of the time.** Not sampling again models whose animation clocks haven't moved, if they stand still while the game is paused, would give the same paused gain in days, checked bit for bit. (Done the same day: see "Kept samples" in [plan A](plan-a-skeletons-on-all-cores.md). In the measured runs the paused batches were smaller than assumed here, so it gave 5% more frames and a fifth less power.) At Slow, Normal and Fast speed the simulation is the larger part, which only plan B (simulation and drawing side by side) shortens.
- **A 64-bit version of the game's code.** The port already runs as 64-bit arm64 code. Guest memory costs one instruction per access, and 32-bit pointers keep data small. The real costs are imitating the old processor, which stages 4 and 5 address.

## Stage 1: done, 12 December 2026

**Priority after stage 1 (your call, 12 December):** processor and graphics use during play come first, loading second. So the loading part of stage 3 (unpacking files in parallel) waits until the play work is done. Proposed next: build mtld3d with its production settings, profile a big city in play, cut the work done for every frame (draws, effect overhead, the walk of the scene), then spread what is left over the cores.

### Measured

With `TRACE=counts` (hooks in `port/animtables.c`, draws counted in our Direct3D layer), Caralis at 60 frames a second:

| What | Result |
|---|---|
| Loading Caralis without the cache | 11.9 s from the click to the city being ready (3 runs: 11.85 to 11.97) |
| Animation tables during loading | 70 tables, 4.6 s: 39% of loading |
| Animation tables during play | 21 or 22 more in the first 40 seconds, about 44 ms each: each one is a stutter of about 3 frames |
| The rest of loading, from a profile | unpacking compressed Granny files about 24%, converting meshes about 22%, the rest about 30% |
| Draws a frame | about 2,080 |
| Skeletons a frame | 170 to 280 |

The profile of loading is `work/port/measure/load1.sample`. The profiler slowed that run, so its shares are approximate.

### The cache

`port/animtables.c` keeps every table Granny works out in `work/port/cache/animation-tables.bin` and gives it back the next time.

- **What a table depends on.** The animation, the model, the mesh and its bones, and the table as it stood before (Granny builds each table up over all the models that use the animation). Objects are known by the Granny file they came from (its checksum and size) and their place in that file's lists. Names alone aren't enough: many models are called "grannyrootbone" with a mesh "Object01".
- **Where objects live.** All the game's Granny files are older than its granny2.dll, so Granny converts their contents into new memory when the game asks for them. The cache notes each object there (GetFileInfo) and forgets them when the file is freed. Anything it can't place, Granny works out as before.
- **The file.** It is appended to, one record per table, each with its own check; a torn last record is dropped. 95 tables for Caralis take 13 KB. Deleting the file undoes everything.
- **Switches.** `ANIMTABLES=0` turns the cache off. `ANIMTABLES=check` works every table out anyway and compares it with the kept one.

| Caralis | Cache off | Cache on |
|---|---|---|
| Loading | 11.9 s | 7.2 s (3 runs: 7.10 to 7.27) |
| Tables worked out during loading | 70 | 0 |
| Tables worked out in the first 40 s of play | 21 or 22 | 0 to 2 (new ones, then kept) |

### Checks

- **Identical tables.** Two runs with `ANIMTABLES=check`: 83 and 92 tables worked out by Granny, all identical to the kept ones, number for number.
- **Every object placed.** No table in those runs involved an object the cache couldn't place.
- **Pictures.** Two runs with the cache off already differ in about 0.6% of the pixels, because the game runs on real time and walkers end up in slightly different places. Cache on against off differed in about 1%, and the pictures show the same city, money, population and date. So pictures can't prove "identical" here; the table check does.

### Not checked

- Other cities than Caralis. Any city can be checked with `ANIMTABLES=check`.
- Saved games. Like the pictures, they aren't the same between two runs, for the same reason.

## Big city profile, 12 December 2026

The next stages are planned in detail in [plan A](plan-a-skeletons-on-all-cores.md): stage 2, then the skeleton part of stage 3.


Three completed cities from HeavenGames (Caesar IV downloads, "Completed Cities") were added as saves in `work/port/user/game/Data/Saved Games/`. The port's own saves go there, and `original/` is never written. The cities are Roma et Nero (60,240 people), Roma – Trade Empire (35,000) and Nicomedia (15,550). The downloads are kept in `work/cities/`.

Roma et Nero, 1280x800 window, frame limit 60, measured with `tools/measure.py`:

| Roma et Nero | Frames a second | Per frame | Processor |
|---|---|---|---|
| Paused (drawing only) | 14 | about 70 ms | 108% |
| Slow speed (called normal until 12 December) | 8 | about 125 ms | 109% |
| Normal speed, the speed it was saved at (called fast until 12 December) | 5 | about 200 ms | 106% |

One core does almost everything, and people visibly jump instead of walking. About 6,000 draws and 1,750 skeletons a frame, against about 2,080 and 200 in Caralis. Loading takes 35 to 42 s.

Where the time goes:

- **At Normal speed:** the simulation is 69% of the game's thread (people, buildings, route-finding: "Pathing/Distributed/RepathInterval", hash tables), drawing 24%, presenting 6%. The simulation's time is spread over many functions, none above 3%; the hottest walk linked lists in the game's own hash tables.
- **Paused, drawing only:** skeletons 35% (Granny's sampling 23%), the walk of the scene 30%, updating bounds 11%, Microsoft's effect library (D3DX) 11%, our Direct3D layer and mtld3d about 4%. Skeletons are worked out every frame even while the game is paused.

Tried and not adopted: link-time optimisation of the translated game (ThinLTO, built in `work/lift/lto`, run with `BIN=work/port/caesar4-lto`). Roma et Nero stayed at 14, 8 and 5 frames a second, and Caralis without a frame limit went from 62 to 63–67. Calls between translated functions are not the cost; the work is the game's own.

What this means for the stages:

- Making the translated code faster in general won't make a big city smooth. Only spreading the work over cores, or replacing parts with our own code, can.
- Skeletons on all cores (stage 3, after stage 2) would take about a third off drawing in every city.
- Our own walk of the scene (stage 4) would take on the next 40%.
- Simulation and drawing side by side on two cores (stage 7) is the only stage that shortens the simulation's part of a frame; at Normal speed in Roma et Nero that is the larger part.
- The mtld3d production build can save at most a few percent, because our Direct3D layer and mtld3d are about 4% here.

A staged plan towards 60 frames a second in Roma et Nero at Normal speed, proposed and not agreed: [plan-60fps-big-city.md](plan-60fps-big-city.md). Its main finding is that the simulation thinks a fixed amount per frame, so no faster drawing takes Normal speed past about 9 frames a second.

## Open questions

- How many effect passes a frame has, and how often the instanced path is used.
- Whether any scene node can be reached twice, which would make splitting the walk harder.
- Whether mtld3d can hand out its Metal buffers and textures. If not, our own renderer would need its own copies, or would have to draw through mtld3d with fewer calls.
- ~~How much speed per-thread registers cost.~~ Answered 12 December: too little to measure. See step 1 of [plan A](plan-a-skeletons-on-all-cores.md).
