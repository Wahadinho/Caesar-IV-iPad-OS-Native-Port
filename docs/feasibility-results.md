# Caesar IV native Mac port: feasibility test results

Tested 11 December 2026 on an Apple M4 Max, using the GOG version.

## Verdict: go

Both conditions that would have stopped the project are solved:

- **Copy protection.** No game code is scrambled. The wrapper only intercepts 16 ordinary Windows functions at 67 places, and all 67 are identified and replaced.
- **C++ exceptions.** Translated exception handling matches Microsoft's own handler in all 28,944 test runs.

The whole game translates, compiles and links as an Apple silicon program. It starts natively, with no Wine and no Rosetta, and gets as far as `WinMain`, the game's main function. It doesn't show a window or draw anything yet.

## Results

| Check | Result |
|---|---|
| Find all the code | 70,008 code entry points in 3.6 million instructions |
| Translate it to C | 60,823 functions, 0 errors, about 1 minute |
| Compile and link for Apple silicon | All 281 files, 0 errors, one 151 MB program (unoptimised) |
| Start natively | Reaches `WinMain` in about 0.1 s, having read two of the game's own data files |
| C++ exceptions | 28,944 of 28,944 runs match, 18,488 of them with a thrown exception |
| Translated functions against an emulated x86 CPU | 35,988 of 36,000 runs match, over 600 random functions. The other 12 are explained below |
| Build the shader effects | All 53 effects, 988 of 988 builds |
| Convert and compile the shaders for Metal | 740 of 740 |

## How the two stop conditions were tested

### Copy protection

The wrapper is ActiveMARK. I didn't run the original program for this. I traced the calls into the wrapper by analysis and emulation. Each one ends in a normal Windows function such as `CreateFileA` or `ReadFile`, so the port calls its own version directly. The list is in `tools/host/hooks.inc`.

### Exceptions

The test runs each function that catches an exception and carries on, 54 in all, in two ways on the same inputs:

1. The translated version, natively on the Mac.
2. The original bytes with the game's own copy of Microsoft's handler, in a CPU emulator.

It then compares registers, memory, the order of calls and the final outcome.

- **Coverage:** 64 of the 66 catch blocks that resume were exercised. Random inputs never reached `0x8A1ED0` or one of the two in `0x5B6F60`. They are translated the same way as the rest. The other 1,161 catch blocks only clean up and throw again.
- **Can the test fail?** Yes. Breaking the runtime on purpose in two ways produced mismatches only in the runs that use the broken part.
- **Limits:** in this test, the functions each one calls are stand-ins that return random values or throw.

Run it again with `tools/ehdiff.sh` (under 10 minutes).

## The CPU comparison

Each of the 600 random functions ran on 60 sets of random inputs, natively and on an emulated x86 CPU. 593 functions matched every time. The 12 runs that differ, across seven functions, don't affect the game:

- **Leftover CPU flags (7 runs).** The translation skips updating flags that no later instruction reads. I checked the code each run goes on to, and none of it reads them.
- **Dividing by zero (5 runs).** The random inputs made the code divide by zero. Windows would stop the game there, but Apple silicon returns 0 and carries on. This only matters where the original would have crashed, but the next phase should report it instead of hiding it.

**Limit:** the test follows a function only until it calls another one, so code after a first call isn't covered. Playing the same save in both versions, planned for phase 3, is what will test that.

## Bugs found in the translator's exception support

pcrecomp now includes exception support, which my plan said it lacked. It needed porting to macOS and three fixes, all in `tools/`:

1. A `try` inside a catch block corrupted the caller's registers.
2. Functions with three less common stack layouts had no way to resume after a catch.
3. Caught exception objects were never destroyed, which leaked memory.

## Corrections to the plan

| The plan said | What I found |
|---|---|
| Up to 30 game functions are scrambled | None. 16 Windows functions are intercepted at 67 places |
| Exceptions are out of scope for pcrecomp | Supported, with the fixes above |
| About 23,700 functions | About 48,500, by Ghidra's count |
| Compare the Steam and GOG programs | Not done, and no longer needed |

## Known gaps

- **Two maths helpers** in Microsoft's runtime (`0x6CDDE6`, `0x6CE09E`) use instructions the translator skips. They need a small hand-written replacement.
- **About 95 other instructions** were not translated. Almost all are data misread as code.
- **296 functions** that Ghidra found are missing from my list. Nothing in the game calls or points to them.
- **Structured exception filters** (`__try`, a Windows feature separate from C++ exceptions) are skipped when a C++ exception passes through them.

## Not proven yet

- The real `WinMain`. It is translated but has never been run.
- Drawing. The shaders compile for Metal, but no image has been rendered or compared.
- Speed. Nothing has been measured, and the current build is unoptimised.
- The libraries the game depends on: D3DX (72 functions used), Granny animation (56), Miles audio (29) and Bink video (14).
- The C# scenario scripts, which load through `ScriptServer.dll`.
- Saved games.

## What changed on this Mac

Outside the project folder:

- Homebrew: Ghidra (775 MB) and OpenJDK 25 (371 MB).
- Rust 1.100, next to the existing default, with its `i686-pc-windows-msvc` target, plus downloaded Rust packages.
- A 31 MB Ghidra cache in `/var/tmp/ostoich-ghidra`.

The CrossOver copy of the game was only read. The project folder now takes about 4 GB.

Keep `original/` and `work/` private: they contain the game and code translated from it. Only `tools/` is safe to consider sharing, after legal advice.

## Next phase: boot to the main menu

1. Run the real `WinMain` and open a Mac window.
2. Connect mtld3d and draw the first frame.
3. Translate the Granny library the same way as the game.
4. Replace D3DX, Miles and Bink.

The first two steps test the biggest remaining unknown, which is whether the game draws correctly through mtld3d. The plan's estimate of 1 to 2 months for this phase stands; nothing in this test measured it.
