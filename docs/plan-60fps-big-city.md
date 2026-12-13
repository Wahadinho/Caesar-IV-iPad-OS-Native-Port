# Plan: Roma et Nero at normal speed, towards 60 frames a second

Proposed 12 December 2026, written by a Fable session at your request. Nothing here is agreed; each stage needs your go-ahead. Its runs overlapped with other test games, so its measured numbers may be off by up to about 20%.

Sources of numbers: **(M)** measured by me today, **(D)** from the project docs, **(C)** read from the translated code or the game's data, **(E)** estimated.

## Verdict

**60 frames a second at normal speed in Roma et Nero is not reachable in one or two stages.** It needs every stage below, including the two riskiest ones. That is two to three months of work. At the end it would cost about twice today's processor power (E).

**What is reachable with moderate risk:** about 20 to 25 frames a second at normal speed, at about today's power (6 to 8 W), and about 45 when paused. That is five to six weeks (stages 1 to 5).

**Three findings change the picture:**

1. **The "normal speed" in the docs is the game's Slow speed.** The click at (1124, 777) hits the Slow button. Normal is at (1156, 777), Fast at (1188, 777). Checked with the game's own tooltips in screenshots (M). At real Normal speed the city runs at about **4.4 frames a second** (4.2 to 4.8), not 8.5 (M). The save was stored at Normal, so the docs' "fast, 5 frames" row is really Normal.
2. **The simulation does a fixed amount of thinking per frame, not per second.** So its cost per frame does not fall when frames get faster. At Normal speed it is about 110 ms a frame plus 0.2 ms for every ms of game time (M). At 60 frames a second it would still be about 115 ms a frame.
3. **The original game has the same limit on any machine.** It is built so. A processor as fast as our translated code gives the original at most about 6 frames a second in this city at Normal speed, with drawing for free (E, from point 2).

## 1. How the simulation's cost depends on frames

### What the code says (C)

- The frame loop is `sub_005C2F20` → `sub_005C2E00` → `sub_005C2470`. Each turn runs the update lists once and then draws once. There is no fixed-tick loop and no catch-up loop at this level. (The engine has a gate that could skip drawing, at +0x218. It is always open.)
- Game time is real frame time times the speed, capped at **1 second of game time per frame** (`sub_005CE300`). The settings file has Slow 25, Normal 100, Fast 300.
- The simulation entry is `sub_008A9800` → `sub_008A91D0`. All of its cost is in one place: the **pulser** (`sub_00563D60`, class `TMill::Common::TPulser`). In every profile, 99% of the simulation's samples are inside it (M).
- The pulser is a wheel of buckets. **Each frame it runs one bucket.** Every unit in the bucket "thinks" (`sub_007AA150`), then says in how many **frames** it wants to think again (`sub_00563C30` puts it back).
- Those waits are constants in `Data/NewConstants.txt`, counted in frames:

  | Constant | Frames |
  |---|---|
  | `AIPulse/FigureMaxPulseLength` | 10 |
  | `AIPulse/BuildingMaxPulseLength` | 25 |
  | `AIPulse/OffScreenMovingPulseLength` | 5 |
  | `AIPulse/RubbleMaxPulseLength` | 50 |
  | `AIPulse/MaxPulseLength` (size of the wheel) | 100 |

- So a person thinks every 10 frames, whatever the frame rate. At 4.4 frames a second that is every 2.3 seconds. At 60 it would be 6 times a second.
- Inside a think there are catch-up loops over missed game time (for example in `sub_007AC0E0`). That is the part that grows with game time.
- People off screen think twice as often as people on screen (5 frames against 10). People on screen are moved by the drawing side each frame.

### What I measured (M)

Main-thread processor time per frame, from the port's own frame log (`TRACE=frames`), minus the paused frame. `sample` gave the shares. Other test games ran at the same time and may have disturbed these runs by up to about 20%. The city also "warms up" after loading: the same setting cost more a few minutes later.

| Speed | Frame interval | Simulation per frame | Run |
|---|---|---|---|
| Slow | 129 ms (no limit) | 62 ms | 4 |
| Slow | 162 ms (no limit) | 81 ms | 3 |
| Slow | 250 ms (limit 4) | 81 ms | 3 |
| Slow | 400 ms (limit 2.5) | 87 ms | 3 |
| Slow | 667 ms (limit 1.5) | 93 ms | 3 |
| **Normal** | 224 ms (no limit) | **157 ms** (70.8% of the thread) | 4 |
| **Normal** | 239 ms (no limit) | **162 ms** | 5 |
| **Normal** | 400 ms (limit 2.5) | 195 ms | 5 |
| **Normal** | 667 ms (limit 1.5) | about 255 ms | 5 |
| Fast | 363 to 422 ms (no limit) | 296 to 355 ms, still rising | 4 |
| Slow, after 3 minutes at Normal | 191 ms (no limit) | 115 ms | 5 |

Runs 3 and 5 used `SKELETONS=0`, so that the frame limit could not switch the sampling mode. Run 4 used the default.

### What follows

- At Normal speed the three points fit **simulation per frame ≈ 112 ms + 0.21 × frame interval** (M, fitted).
- The fixed part is the thinking of one bucket. It was 60 to 115 ms, growing in the minutes after loading.
- The moving part is the catch-up over game time. It is the only part that shrinks when frames get shorter.
- **Simulation work per real second at Normal speed today: about 0.7 of a core** (70% of the thread at 4.4 frames) (M). Of that, about 0.5 is the fixed thinking (4.4 buckets a second) and about 0.2 follows game time.
- **At Fast speed the game already falls behind.** Frames take about 400 ms. Three times that is over the 1-second cap, so game time runs at about 2.5 times, not 3 (C + M).
- **A frame at Normal speed today:** about 157 ms of simulation plus about 65 ms of drawing, so 4.4 frames a second (M).

**This decides the question.** As the game is built, each extra frame costs another 110 ms of thinking. No amount of faster drawing can pass 1/0.11 = 9 frames a second at Normal speed. The thinking has to follow the clock instead of the frames first (stage 2). After that, the simulation needs 0.5 to 0.7 of a core at today's thinking rate, however many frames are drawn.

## 2. Drawing

### Where a paused frame goes today (M)

62 to 67 ms of main-thread time per frame with the current build (runs 2 and 4). Shares from my `sample` of a paused frame:

| Part | Function | Share | ms |
|---|---|---|---|
| Walk of the scene | `sub_0065DEC0` | 34% | 21.5 |
| Skeleton walk (the game's own per-model update, plus Granny's share on this thread) | `sub_00666A60` | 20% | 12.3 |
| Bounds and the rest of preparing | `sub_005D0000` and others | 17% | 10.6 |
| Sending the list to be drawn (the game's code, D3DX effects, our Direct3D layer, mtld3d) | `sub_005BA080` | 21% | 13.3 |
| Presenting, interface, messages | | 8% | 4.8 |

By library: the game's own code 71%, D3DX 9%, `_tlv_get_addr` 6.4%, Granny 5.5%, our shims 1.7%, mtld3d 1.7%.

`_tlv_get_addr` is the per-thread lookup that plan A added. Plan A measured its cost as "too little to measure". The profile disagrees: 6% of the thread, in every phase. Worth a second look (stage 1).

### What it must become

- **If the simulation shares the thread** (at half the thread): drawing must fit in about 8 ms. That is an eighth of today.
- **If the simulation has its own core:** drawing must fit in about 15 ms. That is a quarter of today.

### What can be done with each part

| Part | Skip or reuse | Other cores | Our own code |
|---|---|---|---|
| Walk of the scene, 21.5 ms | Buildings don't move. Keep their results and walk only what changed | After it is our own code, split by map region | Yes, stage 5. This is the old stage 4 |
| Skeleton walk, 12.3 ms | Paused: kept samples. Running: update each model every second or third frame when frames are fast; far or tiny models less often | Sampling already is | Partly, stage 3 |
| Bounds, about 9 ms | Only for things that moved | Later | With stage 5 |
| Sending the list, 13.3 ms | No | Only our Direct3D layer and mtld3d (about 3%) could move as they are. The rest reads poses that the next frame changes | Yes: our own loop over the same list (stage 4), later real instancing in Metal (stage 7). The screenshot shows hundreds of identical houses |
| Whole frame | Paused with a still camera: nothing changes. Draw far fewer frames | | Stage 3 |

Zooming in fully cut the paused frame from 80 to 67 ms, 16% (M, run 3, old-order sampling). It did not change the simulation.

## 3. Stages

All figures are for Roma et Nero at real Normal speed, 1280×800. Frames and watts are estimates (E) unless marked. Watts are processor power as `tools/measure.py` reads it. **Graphics power is not in them and was not measured.** One busy performance core is about 5 to 5.5 W (D: 5.7 to 6.0 W at 108% in plan A's tables).

From stage 2 on, "frames" depends on how much of the thread the simulation gets. I give it at half the thread, which is about 60% of today's thinking rate.

| Stage | Normal speed | Paused | Power | Risk | Time |
|---|---|---|---|---|---|
| Today (M, D) | 4.4 | 15.6 | 6 to 7 W | | |
| 1. Measure right, cheap runtime gains | about 4.9 | 17 | 6 to 7 W | Low | 2 to 3 days |
| 2. Thinking follows the clock; frames first while the map moves | 8 to 9 (5 at today's thinking rate); about 14 while the map moves | 17 | 6 to 7 W | Medium | 4 to 6 days |
| 3. Less animation work; rest when nothing moves | about 10 | 19; under 2 W with a still camera | 6 to 7 W | Low to medium | 3 to 4 days |
| 4. Our own sending of the draw list | about 12 | 23 | 6 to 7 W | Medium | 1 to 2 weeks |
| 5. Our own walk of the scene and bounds | 20 to 25 | about 45 | 6 to 8 W | High | 2 to 3 weeks |
| 6. Simulation on its own core | about 45 | 45 | 10 to 12 W | Highest | 2 to 3 weeks |
| 7. Our own Metal renderer, walk split over cores | 60 | 60 | 11 to 14 W at 60; about 7 W at a limit of 30 | High | several weeks |

### Stage 1. Measure right, and cheap gains in the runtime

- **Fix the labels.** The test input's "normal" click is Slow. Redo the docs' tables with the three real speeds. Add counters: units thought per frame, by kind, and ms per bucket.
- **Route-finding's share** (proposed by another session, 12 December). Measure what part of the thinking is route-finding, in Roma et Nero at Normal speed and in Caralis: searches a frame, iterations a search, and how many frames a person waits for a route. The game already spreads its searches over several ticks while the person waits (`Pathing/Distributed/IterationsPerTick` 100, `UserPathIterationsPerTick` 10,000, `RepathInterval` 1000). A search reads the map and gives one result, so if the share is large, searches could run on other cores while the main thread draws, with their routes handed over at the next simulation step. Clustering houses with their people and workplaces was considered and rejected: everything meets at shared places such as granaries, markets, roads, tile claims and the treasury.
- **Per-thread lookup.** Try the fallback plan A already named: read the block through the thread register. Up to 6% (M: share in the profile).
- **Other host costs seen at Normal speed (M):** entering import shims 4.2%, import lookup 2%, `setjmp` and `sigprocmask` 1.8%, lock traffic about 1.5%. Part of this can go.
- **Check:** `tools/difftest_fast.py`, `tools/ehdiff.sh`, the same pictures when paused. Measure the two builds in turns, as plan A did.
- **Power:** the same watts at more frames. Per frame about 10% less energy.

### Stage 1 results, 12 December 2026

**The per-thread lookup costs less than the profile said.**

- With skeletons sampled on one thread in both builds, the one-thread build beat the threads build by 2–6% at every speed, in two rounds. In Roma et Nero, paused, that was 13.4 and 12.9 frames a second against 12.6 and 12.4. In Caralis it was 49.4 and 48.9 against 48.2 and 47.1.
- Translated code now finds its thread's block through the thread register, as `pthread_getspecific` does: three instructions inline instead of a call to `_tlv_get_addr` (`MACHINE_OF_THREAD` in `port/patch_runtime.py`). Measured in turns, this gained about 1%, which is within the noise.
- The rest of the gap is elsewhere. One candidate is the x87 stack and the lookup cache reached through the block. It is not looked into yet.

**A string hash was 9% of the main thread at Normal speed, and is now done by host code.**

- The game names its constants and goals by a case-blind FNV hash (0x479110) and looks them up while its people think: about 14,000 hashes a frame in Roma et Nero.
- For each character, the C runtime's `towlower` fetched the thread's locale through four Windows calls: GetLastError, TlsGetValue, FlsGetValue and SetLastError.
- `port/fast.c` does the same hash in a few instructions. It assumes the "C" locale, which the game never changes; under any other locale the game's own function runs.
- It is entered at the translated function's start (`RECOMP_OVERRIDE`); everywhere else the test folds away. No game code changes.
- **Check:** `FAST=check` compared 4.0 million hashes in the threads build and 2.2 million in the one-thread build with the game's own: 0 differ. `tools/difftest_fast.py` and `tools/ehdiff.sh` pass with the new header.

**Measured in turns**, Roma et Nero with skeletons sampled ahead, as `play.sh` plays. Each cell is two rounds, in frames a second:

| | Before | Lookup only | Lookup and hash |
|---|---|---|---|
| Paused | 16.2, 15.8 | 16.6, 15.6 | 16.3, 15.5 |
| Slow | 8.3, 8.2 | 8.4, 8.1 | 9.3, 8.6 |
| Normal | 4.4, 4.2 | 4.5, 4.3 | 5.1, 5.0 |
| Caralis, no limit | 47.5, 45.0 | 47.4, 45.4 | 46.8, 46.1 |

- At Normal speed that is about 16% more frames, and about 15% less energy per frame: 1.05 J instead of 1.24 J.
- Paused and in Caralis nothing changes: neither thinks much.

**What the simulation thinks** (`TRACE=pulses`, Normal speed, with the hash done by host code).

- There is one pulser, with a wheel of 101 buckets. It runs one bucket a frame, at any frame rate.

| | Roma et Nero | Caralis |
|---|---|---|
| Frame | 220–240 ms (counters on) | 21 ms |
| Units thinking a frame | 4,560–4,630 | 128–132 |
| Their time | 145–148 ms | 0.8 ms |
| Route searches started a frame | 850–900, 71–73 ms | 0.2–0.3 |
| Path finder steps a frame | 150,000–160,000, 17–18 ms (inside the searches) | about 100 |

- **By class in Roma et Nero:**

  | Class | A frame | Time |
  |---|---|---|
  | Plebs | 1,060–1,070 | 49–53 ms |
  | Prefects | 690–700 | 26–29 ms |
  | Equites | 375–380 | 26–28 ms |
  | Figures | 1,360–1,420 | 26 ms |
  | Tower guards | 310–325 | 5 ms |

  Everything else adds less than 10 ms.
- **Route searches are half the thinking.** A search takes about 80 µs, from the search's start to its result. Most come from people looking for the best building of a kind (`TGoalPathFindBest`, 440–450 a frame, 37–40 ms) and from walks to a given building (`TGoalPathToBuilding`, 290–360 a frame, 26–29 ms).
- Fable's profile adds: walking along a found route (`TGoalMoveTo` and the movement under it) is about another 18% of the main thread.
- **For stage 2:** in Roma et Nero a person searches roughly every fifth time it thinks. If people thought less often, these searches would shrink with them.
- **For stage 6:** searches could also move to other cores. Each one reads the map and gives one route, but each runs inside its goal's think. Moving them would need the goal split at the search.
- Not counted yet: how many frames a person waits for a route.
- Not done yet from stage 1's list: exception landing pads use `setjmp`, which also saves the signal mask (`sigprocmask`, 0.8%); and the guest heap's lock (1.7%).

### Stage 2. Thinking follows the clock, not the frames

This is the stage that makes every later one count. Without it, frames at Normal speed stop at about 9 a second.

- **Step a: scale the waits.** The port sets the three pulse lengths from the frame rate, so that a person thinks every so many milliseconds, not every 10 frames. The values are the game's own constants. The game keeps them in three plain variables after first use (`0xD25798` figures, `0xD257F4` buildings, `0xD27E88` off screen) (C). The wheel has to be made larger than 100 through the constant it is built from. No game code changes.
- **Step b: a budget.** Our own version of the pulser's "run one bucket" (`sub_00563D60`, about 60 instructions, hooked through its table at `0x99BF14`). It runs units until the frame's simulation budget is used up and carries on next frame. Frame times become even.
- **Step c: frames first while the map moves.** During a trackpad slide, pinch or twist the budget drops, as the battery rule already does for the frame limit. Game time keeps following the clock, and the thinking catches up afterwards.
- **A setting.** "Thinking rate: as the game does at N frames a second." The honest default is today's rate. A lower rate gives more frames.
- **Check:**
  - `PULSES=frames` is the game's own way, untouched.
  - `PULSES=check`: our model of the wheel runs beside the game's own function and must name the same units in the same order, every frame. That proves we read the wheel right before we take over.
  - Running: every unit thinks once per wait, none after it is removed, none lost. Counted every frame.
  - The same save run for some game months both ways. Population, money and goods must differ no more than two runs of the same setting do.
- **Not checkable bit for bit.** Two runs of this game never match (D). How a city develops could shift. The original has the same spread between a slow and a fast PC.
- **Power:** unchanged. The same core is busy; it draws more frames instead of thinking more often.

- **Decided on 12 December:** thinking as the game at 30 frames a second, counted in real time; the budget decides in big cities; the setting offers 20, 30 and 60. Thirty is within what the original ran at on the PCs of its day (about 20 to 60).
- **The three questions asked before the stage started:**
  - Missiles, rubble and every other wait: our runner turns the whole wheel by the clock instead of setting the three variables of step a, so every wait of every kind of unit lasts what it did at 30 frames, with no constant changed. Nothing is ever put in the bucket being run (C), so pacing the buckets paces everything.
  - "Max" in the names: the pulse lengths are what units ask for; the wheel caps any wait at 100 buckets (`MaxPulseLength`). With the wheel paced, a shorter wait is simply fewer buckets, at 30 a second.
  - Tile claims (`Avoidance/TimeSeperationMilliseconds`, 1,000 game milliseconds): at 30 buckets a second a walker thinks every third of a second, so claims outlast its next decision, as at 30 frames in the original. In Roma et Nero people think every 3.5 s with our runner, against 2.3 s today; claims were already shorter than that gap. Nothing in the pictures showed people walking through each other, but this was not looked at closely.

### Stage 2 results, 12 December 2026

Our runner (`port/pulses.c`) turns the game's wheel by the clock: 30 buckets a second by default, as the original at 30 frames a second, with at most half of the game's thread (a fifth while the map moves). It lets each unit think through the game's own functions in the game's own order, stops a bucket partway when its time is up, and goes on next frame. The Settings window offers 20, 30 and 60. `PULSES=frames` is the game's own loop, `PULSES=check` the game's own loop followed by our model of the wheel.

**Checks**

- `PULSES=check`: 471,000 units in Caralis followed in the game's own order, 0 differences.
- A save made by our runner partway through a bucket (99% of its frames end partway) loads under the game's own loop with 0 differences over 463,597 units, and loads back in the same run, going on at 30 buckets a second. A runner frame keeps no position: every entry it has used is blanked, as the game's removal does, so a frame starts at the bucket's first entry.
- Caralis for six game months, the game's own loop at 30 frames a second against our runner at 30 buckets a second, two runs each, pictures at the same real times: November opens at 10,974 denarii in all four; later months stay within the spread of the game's own two runs (its run a lost 230 people in January, the others none). Comparing by frame number, or against the game's own loop at 50 frames, showed differences (an epidemic in January in our runs) that came from the test, not the runner.

**Measured** (`tools/measure.py`, frames a second, round 1 / round 2, in turns; same build, threads, hidden 1280x800 window):

| | Game's own loop | Our runner |
|---|---|---|
| Roma et Nero, paused | 16.1 / 16.0 | 16.7 / 17.0 |
| Roma et Nero, Slow | 9.0 / 9.0 | 8.0 / 7.9 |
| Roma et Nero, Normal | 4.9 / 4.8 | 7.3 / 7.5 |
| Caralis | 48.2 / 47.1 | 47.8 / 46.1 |

- Power stayed at 5.1–5.8 W throughout, so at Normal a frame costs 0.74 J instead of 1.07 J.
- At Normal, Roma et Nero thinks 2.9 buckets a second, within half the thread: a walker every 3.5 s, against 2.3 s today. Thinking takes 70–93 ms of a 137–185 ms frame.
- At Slow the game's own loop thinks only 9 buckets a second; ours tries for 30 and uses its half of the thread, so people think more often than today and frames are a little fewer.
- Caralis doesn't change: its frames are set by drawing (thinking is under 1 ms a frame).
- A Fast row is left out: round 1's figure for the game's own loop came from a game paused by a fire message during the measurement. The tests now use a copy of the settings with every message set to play through (`work/port/user-bench`). Fast is below.

**Moving the map** (Roma et Nero at Normal, a slide over the map, frames a second, round 1 / round 2):

| | Game's own loop | Our runner |
|---|---|---|
| Still | 4.5 / 4.4 | 5.5 / 5.5 |
| Moving | 4.9 / 2.6 | 12.7 / 10.1 |

- While the map moves, thinking takes about 16 ms of a 72 ms frame. The rest of the frame is drawing.
- Unlike the plan's wording for step c, the thinking skipped while the map moves is not made up afterwards. Its credit is capped at two buckets. Making it up would bring a burst of slow frames right after each slide, and a slide is too short for the city to notice.

**The order checked longer:** `PULSES=check` in Roma et Nero, 1,800 buckets and 8,244,944 units in the game's own order, 0 differences.

**Fast, and a floor in game time (13 December).** At Fast, the first version of our runner made Roma et Nero fall apart. More game time passes per second, so each bucket costs more. With thinking held to half the thread, the wheel slowed, each bucket covered more game time again, and people thought every 5 to 12 s. Fires spread before the prefects came, and every fire added point lights for the scene walk (BeaconPointLight bounds updates, 15% of the renderer late in the run), which made frames longer still. The city fell to 29,850 people by June. A profile late in the run: thinking 38% of the main thread, the renderer's scene walk 32%, drawing 19%.

The fix is a floor in game time. Once the current bucket began more than half a second of game time ago (`THINK_LAG`), our runner finishes it in that frame, whatever its share, as the game's own loop does. The game time is the scene's own (TGameScene's update adds each frame's, scaled by the speed). At Normal in Roma et Nero a bucket spans about 0.3 game seconds, so the floor almost never acts (1 bucket in 300 frames). At Fast it acts on nearly every frame.

Measured on frames counted from the port's own log, in turns, nothing else running (frames a second):

| Roma et Nero | Normal | Fast, first minute | Fast, 1–2 min | Fast, 2–3 min |
|---|---|---|---|---|
| Game's own loop | 5.1 | 2.8 | 2.2 | 1.8 |
| Our runner, no floor | 7.7 | 7.1 | 5.9 | 4.5 |
| Our runner, with the floor | 7.7 / 7.8 | 3.0 / 2.9 | 2.3 / 2.3 | 1.8 / 1.8 |

Roma et Nero at Fast for ten minutes, the same build (with the Lock memory fix, cd6c6d1), people in the city at the same real times:

| Game date | Game's own loop | Our runner with the floor |
|---|---|---|
| January | 60,240 | 60,200 |
| March | 58,420 | 57,020 |
| May | 53,640 | 53,920 |
| June | 47,040 | 50,300 |
| July | 41,960 | 46,960 |

- The game itself loses the city at Fast. At about 2 frames a second each frame covers a full second of game time (the game's limit per frame), so a walker thinks every 10 game seconds, against 0.8 at 30 frames, and the fires win. Our runner now does the same, no worse.
- Fast in a city this big needs thinking on its own core (stage 6). Until then, Normal is the speed to play Roma et Nero at.
- Measuring with `tools/measure.py`: its window for Normal started at frame 1,250 and ran into the switch to Fast at frame 1,400, which made Normal with the floor look like 5.9. The table counts from the frame lines instead.

### Stage 3. Less animation work, and rest when nothing moves

- Builds on kept samples in `port/skeletons.c` (models whose sample inputs haven't changed keep their bones; see [plan A](plan-a-skeletons-on-all-cores.md)). Counted as given for the paused case.
- **Running:** when frames are faster than about 20 a second, update each model's animation every second or third frame, in turns. People still move every frame; only the pose is a frame or two old.
- **Nothing moved:** game paused, camera still, no pointer over a control. Drop the frame limit to about 10. Roma et Nero paused goes from 7.0 W (D) to under 2 W (E).
- **Check:** `SKELETONS=check` still compares every sample that is made, bit for bit. Paused pictures must be identical. A switch turns it off.
- **Risk:** animation events (sounds, attached goods) fire a frame or two later.

### Stage 3 results, 13 December 2026

**Resting is built** (`pace()` in `port/d3d9.c`, "Rest while paused" in the Settings window, on by default). In a city, once game time has stood still, the camera hasn't moved and there has been no input for a second, the frame limit drops to 5. The game then waits for input instead of sleeping, so any input brings back the full rate at once.

- Roma et Nero paused gave the same picture, pixel for pixel, at frames 1,500, 1,560, 1,620 and 1,800 (18 s), so nothing is lost by drawing it less often.
- Roma et Nero paused, nothing moving, two rounds in turns: 17.6 frames a second, 111% of a core and 5.33–5.43 W before; 5.0 frames, 35% and 1.58–1.72 W resting. The graphics chip goes from 13.4% to 4.8% busy. That is the "under 2 W" the plan estimated.
- The music goes on: 52 seconds recorded while resting has no gaps or clicks, at the same level as at full speed.
- Wake-ups stay at about 7,500 a second in both, so something else wakes the process. Worth a look later for battery life.

**Animating every second or third frame is not built yet.** What the code says (`port/skeletons.c`):
- It would not act in Roma et Nero today. The plan does it only above about 20 frames a second, and Roma et Nero runs at 8 at Normal. Below that, a pose two frames old would show.
- In Caralis the gain is small: sampling holds the game's thread for about 1.2 ms of a 21 ms frame, and the frame is mostly drawing.
- A sample does more than make the pose. It also moves the animation's controls on: their clocks, completion and loops, which the game reads right afterwards. Skipping it delays those, and so the sounds and goods tied to them. `SKELETONS=check` would report every stale pose as a difference.
- It becomes worth doing once stages 4 and 5 bring Roma et Nero above 20 frames, when the skeleton walk (12 ms) is a large share of a short frame.

### Stage 4. Our own sending of the draw list

- The engine hands over a sorted list (D). The game's loop sends it item by item through D3DX effects, with `CommitChanges` and `BeginPass` for each (D). That is 13 ms.
- Our own loop walks the same list and makes the Direct3D calls directly, without the repeated effect work. It still draws through mtld3d. No Metal code yet.
- **Check:** a shadow mode. For the same frame, the game's loop and ours each produce a stream of Direct3D state and draws. Compare them call for call, bit for bit. Paused frames give identical pictures.
- **Risk:** medium. Each kind of item (terrain, water, people, particles, interface) has to be covered. Kinds we don't cover go the old way.
- **Open question from the docs:** how many effect passes a frame has. Stage 1's counters answer it.

### Stage 4 so far, 13 December 2026

**How the list is sent** (a helper's study of `sub_00624270`, checked with counters in a paused Roma et Nero frame):
- Consecutive items with the same effect make a run: about 733 runs a frame, 8 draws each, 5,900 draws in all. `Begin` and `BeginPass` are once per run, not per item; `CommitChanges` is per item. So the plan's first bullet was wrong about `BeginPass`.
- Our Direct3D layer gets 56,000 calls a frame, 11% of them setting what was already set, and 3,665 state block captures and as many applies.
- Where the 26% of the frame (16 ms) goes: the game's binders, which work out each effect parameter, 8.8%, through 39,600 calls a frame from 37 binders, about 130 ns each. D3DX's `CommitChanges` 3.8%. The instanced path 4%. Choosing a technique 2.5%. D3DX's Set methods together under 1.5%, and its state saving at `Begin`/`End` about 1%.

**The check is built:** `TRACE=d3dstate` (`port/d3d9.c`) keeps the device's whole state as Direct3D 9 defines it, state blocks included, and at each draw hashes what that draw's shaders read (from their constant tables), plus the render states and what is bound. With a switch that alternates frames, `D3DSTATE_DIFF=1` finds the first draw that differs between the two and names the states.

**Tried:**

| Change | Check | Result |
|---|---|---|
| Effects don't save and restore state (`D3DXFX_DONOTSAVESTATE`) | 3,956 of 5,901 draws differ: some passes rely on the texture the restore puts back. Trees turn white | Dropped. It would save about 1% |
| Skip effect parameter Sets that repeat the value D3DX holds (`DRAW_FILTER=1`, `port/draw.c`) | All draws the same; 44% of the 8,900 Sets a frame skipped | No faster: 16.5–16.8 frames a second either way. Kept off, as a tool |
| Keep failed technique searches too (`tools/patch_game.py`, 0x5C562D) | Each key always goes with the same requirement list, so a failed search would fail again | Technique choice from 2.5% to 0.35% of the frame, the draw loop from 26.4% to 24.9%. In |

Frame rates vary by about ±0.3 frames a second between runs, as much as a 2% gain, so the profiles' shares are the measure for steps this size.

**What it means for the stage.** There is no single waste to cut. The time is spread over small game functions, each paying the translated code's overhead. Real gains need the per-item work done natively: the 18 binders that make 91% of the calls (7 to 66 instructions each, with about 15 helpers), then `CommitChanges` and the instanced path. A cheaper first step: a binder whose inputs haven't changed since its last call (the material and texture binders read only the current material and attribute set) can be skipped when D3DX already holds its value. That covers about half the binder calls.

### Stage 5. Our own walk of the scene and bounds

- The old stage 4, unchanged in aim: the same list, compared item for item every frame.
- The gain here comes from keeping results for things that didn't move, not from more cores. More cores come later and cost watts.
- **Estimate:** 21.5 + 9 ms down to about 8 ms. This is the least certain number in the plan. If the engine marks everything as changed each frame, the gain is smaller.
- **Risk:** high. About 160 functions (D).

After stage 5 the game thread draws in about 22 ms. At half the thread for the simulation that is 20 to 25 frames a second at Normal speed, on one busy core plus a little for workers. **This is where I would stop and measure before deciding on more.**

### Stage 5 so far, 13 December 2026

**A fresh profile** (the stage 4 build): a paused frame is 56 ms (17.9 frames a second): the walk of the scene 40%, sending 24%, bounds and the rest of preparing 12%, skeletons 11%. At Normal speed (7.5 frames a second, 133 ms): the walk 27 ms, bounds 8 ms, sending 15 ms, skeletons 8 ms.

**How the walk works** (a helper's study of the translated code, read only): `Scene::Prepare` (0x5CEB70) runs the skeletons, then the bounds of the models that reported a change (0x5D0000), then a visitor (`DisplayListVisitor`) walks a loose quadtree of the top-level models, culls each node against every view (the main and the shadow camera), and makes a 64-byte item per visible geometry entry and view, put into buckets; at the end the buckets are sorted (0x65F200) and handed to the draw loop. Bounds already follow dirty flags. Nothing of the output is kept between frames. Every animated model marks its whole subtree changed in each update, also while paused.

**Measured with `TRACE=walk`** (`port/walk.c`), Roma et Nero:

| | Paused | Normal speed |
|---|---|---|
| Preparing a frame | 38 ms | 63 ms |
| of which the walk | 22.7 ms | 35 ms |
| skeletons, bounds, sort | 6.2, 6.8, 2.1 ms | 11.7, 11.8, 4.2 ms |
| Objects visited, items handed over | 7,546, 11,962 | 9,800, 21,500 |
| Items as in the frame before | 100%, at the same place | 81%, but only 7% at the same place |
| Models whose bounds are redone | 1,351 | 2,500 |
| Skeleton updates | 1,829 | 2,000 |

98% of items lie under a skeletal model: the game makes even still buildings that way. So "buildings don't move" holds for what is drawn but not for the engine's flags: a fifth of the items change each frame at Normal speed, the order changes with them, and a quarter of the models are marked changed. Keeping results gains less than this plan assumed.

**Where the walk's time goes.** Spread thin: 40% of the paused frame over dozens of functions, none over 3%. Culling (each node's box against each view, through five virtual calls to an SSE plane test) is the largest group, about 10% of the frame; lazy world matrices about 4.5%. So the gain must come from doing the walk natively, piece by piece, each piece checked by the paused frames' identical output; keeping results comes after, where it is safe.

### Stage 5 results, and where the plan stops, 13 December 2026

**Done** (branch `stage5`, off by default behind `WALK_CULL`, `WALK_VISIT` and `WALK_ITEMS`; see `docs/playable-results.md`): our own culling, visits of groups, transforms, skeletal models and geometry nodes, items with their distance and light pick, and a memory of buckets already found in the same walk. With `alt` in a paused city, every item comes out byte for byte as the game's.

| Paused Roma et Nero | Stage 4 build | Stage 5 |
|---|---|---|
| Frames a second | 17.9 | 23.5 |
| Power | 5.1 W | 5.4 W |
| Preparing a frame | 39.1 ms | 24.1 ms |
| of which the walk | 22.9 ms | 7.4 ms |

At Normal speed, preparing a frame went from 63 to about 24 ms; the check runs showed about 11 frames a second instead of 7.5, not yet measured cleanly. A profile of the paused frame now: sending the draw list 31%, skeletons 18%, bounds 17%, the walk and the sort the rest.

**Decision, 13 December.** The plan stops after stage 5. Roma et Nero is the worst case, not how the game is played; 60 frames a second there needs stages 6 and 7, weeks of work that would keep more cores busy, against the port's aim of quiet fans. Our own bounds (1 to 1.5 days for about 5 ms) and sort (about 2 ms) are dropped.

**Wrap-up, still to do:**
1. Main's memory fix (`d987995`) is merged into `stage5`; its three retranslated chunks (`recomp_0105.c`, `0112.c`, `0113.c`) and `C4l.exe` were copied from main's `work/lift`. Finish compiling them into `work/lift/fast` and `work/lift/mt` (step 3 of the build steps; for `mt` add `-DRECOMP_THREADS`), then build both binaries (`make -f port/Makefile`, and with `THREADS=1`).
2. Checks with everything on: `alt` paused with `TRACE=walk` in two or three other cities or missions (every item the same); `WALK_CULL=check` at Normal speed (no differences); 20 minutes of Roma at Fast (no crash, memory about as on main, 1,057 MB).
3. Switch the three on by default (`0` turns each off) and update `docs/playable-results.md`.
4. Merge `stage5` into main. Main's translated code then needs the new `recomp_types.h` with 53 hooks: run `port/lift_cc.sh` for `fast` and `mt` there (everything recompiles, since the header changes), or copy the worktree's `work/lift/fast` and `work/lift/mt`, which match main after the merge. Rebuild `caesar4-mt`, the play build. Don't push without asking.

**After that,** the work turns from speed to what is felt in play and in sharing: full screen and native resolutions, remappable hotkeys, the installer that builds from the player's own game, the Intel build, and a build from a fresh clone.

### Stage 6. Simulation on its own core (plan B)

- Needed for anything above about 25 frames at Normal speed. The simulation needs 0.5 to 0.7 of a core; it cannot stay on the drawing thread.
- **First a trial, 2 to 3 days:** find out what thinking writes and what drawing reads. Protect the guest's memory pages, run one bucket, then one frame's preparing, and compare the page sets. The audit in plan A (`SKELETONS_AUDIT`) did the same for writes. If the overlap is small and can be named, go on. If it is everywhere, stop here.
- **Then in steps:** the pulser on a second thread with the game thread waiting (no overlap; proves the move itself). Then overlap with the sending of the list. Then with the walk, which by then is our own code and can read a copy.
- **Known problems (D):** the game's own atomic instructions are translated as plain ones. Drawing needs its own copy of poses and positions.
- **Check:** no bit-for-bit check exists for this stage. The waiting mode, `HEAPCHECK=1`, long runs, and the city comparison from stage 2.
- **Power:** a second busy core, about +5 W.

### Stage 7. Our own Metal renderer, and the walk on several cores

- The old stage 5. Real instancing for the hundreds of identical houses. One block of values per frame.
- Only now is 60 at Normal speed in sight: drawing in 13 to 15 ms on the game thread.
- **Power at 60:** game thread about 85%, simulation core 70 to 100%, render and worker threads about 50%: 11 to 14 W, plus the graphics chip. The chip is 8 to 13% busy at 8 to 15 frames today (D), so about half busy at 60 in this window, more in a large one.
- **With the limit at 30:** about 7 W. That is today's power at seven times the frames.

## 4. Game options

- **Game speed is the largest switch.** Slow: 7.7 to 8.5 frames (M, D). Normal: 4.4. Fast: 2.5, and the game falls behind its own clock.
- **Zoom:** fully zoomed in, drawing costs 16% less (M). The simulation doesn't change. The zoom range is small (1.15 to 2.25 in the constants).
- **Draw distance:** `Figure Clipping Distance` 600, `Attachment Clipping Distance` 600, `Rear Clipping Plane` 1200, `LOD Index Modifier` 5 in the settings file. Lower values should cut people and draws in the distance. Not measured.
- **Shadows** (`Display Shadows` 2) add a pass over the scene. Not measured.
- **Looking at less of the city does not save simulation.** People off screen think twice as often as people on screen (C).
- **Window size:** the graphics chip is nearly idle, so today it doesn't matter. At 60 frames in a large window it will.

None of these changes the verdict. They move drawing by tens of percent; the plan needs a factor of four to eight.

## Where the real limit lies

- **The simulation.** One thread of translated code, about 110 ms per bucket, walking the game's own hash tables and lists. Its time is spread over many functions (D), so it cannot be rewritten piece by piece, and it cannot be split over cores without knowing the game's rules. At Normal speed it needs most of a core. At Fast speed it needs more than one, which it cannot have.
- **Power.** A frame costs about 0.45 J to draw today (D). Sixty of them would be 27 W. So more cores alone are the wrong answer for quiet fans. Stages 3 to 5 cut work; only stages 6 and 7 add cores.
- **Smaller cities are fine.** Caralis already runs at 49 to 60 (D).

## Top risks

1. **Thinking by the clock (stage 2) changes how often people think.** It could change how a city develops. It can only be checked by statistics, not bit for bit. Every later stage depends on it.
2. **Simulation on its own core (stage 6) may not be possible.** Then Normal speed in this city stays at 20 to 25 frames a second.
3. **The numbers are soft.** The simulation's cost drifted from 60 to 115 ms a bucket within one run, other test games ran beside mine, and the gain of our own walk (stage 5) is a guess. Graphics power was never measured. Stage 1 exists to firm these up before anything larger is agreed.

## How I measured

- Program: `work/port/caesar4-mt`, with `PORT_USER=work/port/user-test FPS=60 BEHIND=1 NO_DIALOGS=1`, under `nice`. Five runs of Roma et Nero. Nothing was built.
- Driver and logs were kept in a temporary folder only. The speed buttons were checked again afterwards with the tooltips of all three.
- Frame times come from clean 60-frame windows of the port's frame log, with no `sample` running. Shares come from `sample`. `sample` slows the game, so its wall-clock figures and the watts read beside it were not used.
- Power figures are the docs' (plan A, step 5), not mine.
- Frame limits below the natural rate (`fps 4`, `2.5`, `1.5` in `INPUT`) were used to vary the frame interval at one speed.
