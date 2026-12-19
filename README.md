# Mac port for Caesar IV

A native macOS port of Caesar IV, the 2006 city builder, for Macs with Apple silicon. The game's own Windows code is translated to C from **your own copy of the game**, then compiled for the Mac. Its Direct3D 9 graphics are drawn through Metal.

This repository holds only the tools and the Mac side. It contains no game files, no translated code and no ready-made app. You need your own copy of Caesar IV; the GOG version is the one tested.

**To play**, follow [Building](#building) once, which takes about 35 minutes, then start the game with `port/play.sh` ([Playing](#playing)).

## State

The game can be played: missions, building, saving and loading work, including the saves that came with the game. It runs in a window or in full screen at the screen's own sizes. Trackpad gestures and nearly every key can be changed, and the mouse works as it always did. Results, known gaps and measurements are in [docs/playable-results.md](docs/playable-results.md).

Some known gaps: typed letters follow the US keyboard layout, and a few dozen Windows functions the game might call are not written yet (the game stops with a clear message if it calls one). Very large cities are still slow: the largest one tried, Roma et Nero, runs at about 11 frames a second at normal speed. [docs/plan-60fps-big-city.md](docs/plan-60fps-big-city.md) tells what was done about that and why it stops there.

## What you need

- A Mac with Apple silicon. It is built and played on macOS 27; older versions were not tried
- Xcode's command line tools (`xcode-select --install`)
- Python 3 from Homebrew (`brew install python`; 3.14 was tested, macOS's own 3.9 was not)
- [rustup](https://rustup.rs), to build mtld3d with Rust 1.100
- Caesar IV, installed from GOG, and Microsoft's `d3dx9_29.dll` from the same installation (see step 2)
- About 4 GB of free space, an internet connection for the Python packages and Rust crates, and for one step about 20 GB of memory (see step 5)

Ghidra is not needed to build. Only one test uses it (see [Build from scratch](docs/playable-results.md#build-from-scratch)).

## Building

These steps were tested end to end from a fresh clone on 14 December 2026, on an M4 Max. Run them in one Terminal window, one block after another: later blocks use the `PY` and `P` that step 3 sets. The whole build took 35 minutes there, most of it in step 5.

**1. The repository and the Python tools.** The package versions are the ones tested.

```sh
git clone --recurse-submodules https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
python3 -m venv work/venv
work/venv/bin/pip install capstone==5.0.9 pefile==2024.8.26 unicorn==2.1.4
```

**2. Your copy of the game.** Copy the installed game folder to `original/game`. The game also needs `d3dx9_29.dll`, which its installer puts in Windows' own folder rather than the game's: copy it to `original/d3dx9_29.dll`. With CrossOver, both are in the game's bottle (set `B` to your bottle's folder):

```sh
B="$HOME/Library/Application Support/CrossOver/Bottles/Caesar IV/drive_c"
mkdir -p original
cp -R "$B/GOG Games/Caesar IV" original/game
cp "$B/windows/system32/d3dx9_29.dll" original/d3dx9_29.dll
```

On a 64-bit Windows PC it would be in `C:\Windows\SysWOW64` (not tried). The tested file is Microsoft's version 9.11.519.0000, and `md5 original/d3dx9_29.dll` gives `99f4fc172a5ace36cf00aa7038d23f2c`. It comes from `Feb2006_d3dx9_29_x86.cab` in Microsoft's DirectX End-User Runtime; taking it from there was not tested.

**3. Find the game's functions** (about 3 minutes). The game's sections are marked as data by its copy protection, so the analysis works on a copy with corrected headers. The functions come from the game's C++ type information, its tables of virtual functions and its exception tables, then one function that only a pointer leads to.

```sh
PY=work/venv/bin/python
P=third_party/pcrecomp/tools
mkdir -p work/lift
$PY tools/make_analysis_copy.py original/game/CaesarIV.exe work/lift/C4a.exe
$PY $P/cpp/rtti.py work/lift/C4a.exe -o work/lift/rtti.json --seeds work/lift/rtti_seeds.json --names work/lift/rtti_names.json
$PY $P/cpp/vtable_scan.py work/lift/C4a.exe --seeds work/lift/vt_seeds.json -o work/lift/vtables.json
$PY -c "import json; json.dump(sorted({e['address'] for f in ('rtti', 'vt') for e in json.load(open(f'work/lift/{f}_seeds.json')) if 0x401000 <= e['address'] < 0x9959aa} | {0x6ac89f}), open('work/lift/seeds.json', 'w'))"
$PY tools/make_analysis_copy.py original/game/CaesarIV.exe work/lift/C4l.exe game-only
$PY tools/eh_seeds.py original/game/CaesarIV.exe work/lift/seeds.json work/lift/seeds_all.json
$PY $P/disasm/disasm32.py work/lift/C4l.exe --seed-functions work/lift/seeds_all.json -o work/lift/functions.json > work/lift/disasm.log
$PY tools/add_function.py 726FD0
```

**4. Translate the game to C and compile it** (about 4 minutes). `tools/patch_game.py` fixes some of the game's own bugs in `work/lift/C4l.exe` first. The game is compiled twice: `fast` for the one-thread program, `mt` for the one `port/play.sh` plays. `port/lift_cc.sh` prints `FAIL <file>` for a file that doesn't compile.

```sh
$PY tools/patch_game.py
$PY tools/run_lift.py work/lift/C4l.exe work/lift/functions.json work/lift/gen2 > work/lift/lift.log
port/lift_cc.sh work/lift/gen2 work/lift/fast -Ithird_party/pcrecomp/runtime/win32hle
port/lift_cc.sh work/lift/gen2 work/lift/mt -Ithird_party/pcrecomp/runtime/win32hle -DRECOMP_THREADS
```

**5. Translate the game's DLLs and compile them** (about 30 minutes, nearly all for `d3dx9_29`). Each DLL gets its own address in the game's memory. Finding the functions of `d3dx9_29` takes 23 minutes on one core and held about 20 GB of memory; a Mac with less memory was not tried.

```sh
$PY tools/lift_dll.py original/game/granny2.dll granny2 50000000
$PY tools/lift_dll.py original/d3dx9_29.dll d3dx9_29 51000000
$PY tools/lift_dll.py original/game/Mss32.dll mss32 21100000
$PY tools/lift_dll.py original/game/Miles/mssmp3.asi mssmp3 22000000
$PY tools/lift_dll.py original/game/binkw32.dll binkw32 30000000
for d in granny2 d3dx9_29 mss32 mssmp3 binkw32; do
  port/lift_cc.sh work/lift/dll/$d work/lift/dll/$d/fast
  port/lift_cc.sh work/lift/dll/$d work/lift/dll/$d/mt -DRECOMP_THREADS
done
```

**6. Build mtld3d**, Direct3D 9 on Metal (under a minute once its crates are downloaded). It needs Rust 1.100 or newer.

```sh
rustup toolchain install 1.100 --profile minimal
make -C third_party/mtld3d RUST_STABLE=1.100 native-d3d
```

**7. Build the game** (under a minute). The first command builds `work/port/caesar4`, which uses one thread; the second builds `work/port/caesar4-mt`, which also uses the other cores.

```sh
make -f port/Makefile -j8
make -f port/Makefile THREADS=1 -j8
```

The game is ready: see [Playing](#playing).

`original/` and `work/` are ignored by git. Keep it that way: they hold the game and the code translated from it.

## Playing

From the repository's folder:

```sh
port/play.sh
```

Esc skips the opening screens. To quit, use "Leave Rome" in the main menu or Command-Q. **Command-Q quits at once, without asking to save**, so save first. The Terminal window stays busy until then. The first start takes its settings from your copy of the game.

**Picture.** Control-Command-F or the green button switches to full screen and back. View > Game Size sets the game's size; the one marked "best" fills this screen sharply. A new size takes effect at the next start.

**Keys.** The game's own keys work as on Windows, except that Delete and Shift-Delete do nothing, because they remove soldiers without asking. On a MacBook, hold fn for the F keys. The ones used most:

| Keys | What they do |
|---|---|
| W A S D or the arrows | Move the map |
| `[` and `]` | Zoom out and in |
| Q and E, R and F | Turn the view; tilt it up and down |
| P, `-` and `=` | Pause; slower and faster |
| O, Space | The overlay menu; the last overlay off and on |
| Esc | Cancel a build tool, close a panel, or open the options, where you save and load |
| Command-S, F12 | Quick save, quick load |

**Trackpad.** Slide two fingers to move the map, pinch to zoom and twist to turn. Hold Option and slide up or down to tilt, or sideways to turn. Over a list, a slide scrolls it. More in [the list of gestures](docs/playable-results.md#trackpad).

**Menus and settings.** The Game menu in the menu bar has pause, the speeds, saving, loading and undo. Caesar IV > Settings (Command-comma) has three panes:

- **General**: full screen, the game's size, and options that save power.
- **Keys**: every action, with a key or two for each. The buildings, the build menus and the single overlays have no key until you give them one.
- **Trackpad**: what each gesture does, and how fast.

**Saves and settings** are in `work/port/user`; the game's own folder is never written to.

- **Back it up**: it is the only part of `work/` that can't be built again. Don't delete `work/` without copying it first.
- **Your saves**, `.c4s` files, are in `work/port/user/game/Data/Saved Games`. Saves from Windows can be copied there.
- **The settings**, keys and gestures included, are in `work/port/user/game/CaesarIV.ini`.

**If something goes wrong**, look at the end of `work/port/play.log`, which holds the last run only. If `port/play.sh` returns at once and the log says "No such file or directory", the second command of step 7 hasn't been run or has failed. When you report a problem, send the end of that log, but never the game's files or anything else from `original/` or `work/`.

## Updating

Quit the game, then:

```sh
git pull
git submodule update --init
make -f port/Makefile -j8
make -f port/Makefile THREADS=1 -j8
```

That is enough for most updates. Some also change how the game is translated. This lists the files that matter, right after `git pull`:

```sh
git diff --stat ORIG_HEAD HEAD -- tools third_party port/lift.flags port/patch_runtime.py
```

If it prints nothing, you are done. Otherwise repeat these steps of [Building](#building) first, then the two `make` commands. In a new Terminal window, set `PY` and `P` again as step 3 does.

| Changed | Repeat |
|---|---|
| `third_party/mtld3d` | Step 6 |
| `port/lift.flags` or `port/patch_runtime.py` | The `port/lift_cc.sh` lines of steps 4 and 5 |
| `tools/patch_game.py` or `tools/run_lift.py` | Step 4 |
| `third_party/pcrecomp`, or another script that steps 3 to 5 use | Steps 3 to 5 |

## Layout

| Folder | What |
|---|---|
| `tools/` | Translation scripts, fixes for the game's own bugs, tests, a test host |
| `port/` | The Mac side: window, Direct3D, sound, text, trackpad, missing Windows functions |
| `docs/` | Results of each phase and the plans |
| `third_party/` | [pcrecomp](https://github.com/sp00nznet/pcrecomp) (x86 to C translator, MIT) and [mtld3d](https://github.com/athei/mtld3d) (Direct3D 9 on Metal, zlib), as submodules |
| `original/` | Your copy of the game (not in the repository) |
| `work/` | Everything generated: translated code, objects, logs; also your saves and settings, in `work/port/user` (not in the repository) |

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. No part of the game is included or distributed here; you need a legally obtained copy.

The code and documents in this repository are under the MIT licence (see [LICENSE](LICENSE)). The projects in `third_party/` keep their own licences. The licence does not cover Caesar IV or any part of it.
