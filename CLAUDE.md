# Caesar IV native Mac port

State: the game can be played: missions, building, saving and loading work. Results, known gaps and build steps: `docs/playable-results.md`. Earlier phases: `docs/main-menu-results.md`, `docs/feasibility-results.md`.

## Layout

| Folder | What | Rules |
|---|---|---|
| `tools/` | Our own code: lifting scripts, tests, the test host | Edit here |
| `port/` | Our own code: the Mac side (window, Direct3D, sound, text, missing Windows calls) | Edit here |
| `installer/` | Our own code: Caesar IV Installer.app for players, a window around `build.sh`, and `make.sh`, which packs it | Edit here |
| `third_party/` | pcrecomp (x86 to C translator, MIT) and mtld3d (Direct3D 9 on Metal, zlib) | Keep unmodified; put changes in our own files |
| `original/` | The GOG game files, C# scenario scripts included | Read-only, private |
| `work/` | Generated: translated game code, objects, logs, Python venv | Never edit by hand, private |

## Run and test

- `./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"` makes `Caesar IV.app` from the player's own game, which is a folder, a disk image or a setup program; the first path alone updates it. It is what the README tells players to run. `DEV=1 ./build.sh` is ours: it takes the game from `original/`, builds both programs in `work/port` and makes no app. Keep its steps' input lists right when a script gains an input.
- The app reads the same paths as the project's folder, from its Resources, and writes only to `~/Library` (`find_folders` in `port/main.m`). Put new files the port makes under `port_made` or `user_folder`, never under `port_root`. Test an app with `open -n -g <app> --env CFFIXED_USER_HOME=<test folder>`, so it leaves the user's `~/Library` alone.
- `installer/make.sh` packs `work/installer/Caesar IV Installer.zip`: our code, `build.sh` and what that would download, in a folder `carried`. It needs `brew install xz cmake` once, for innoextract. It must hold nothing of the game, its art included, and no folder names of this Mac; the script checks both. A new file that `build.sh` needs from `third_party/` goes in its `put` lines. Test it with `open -n -g -a <installer> --env CFFIXED_USER_HOME=<folder> --env INSTALL_TO=<folder> --env INSTALLER_SHOTS=<folder> <the game>`: it stays behind, keeps off `/Applications`, and leaves a picture of every page.
- `port/play.sh` plays with sound and no time limit. It plays `work/port/caesar4-mt`, the THREADS=1 build: rebuild that with `make -f port/Makefile THREADS=1`. `port/go.sh` builds, then runs for `T` seconds (default 60); `port/run.sh` only runs.
- Test without disturbing the user: `BEHIND=1 NO_DIALOGS=1 T=20 INPUT="200 key 27; 500 key 27; 900 click 640 491" SHOT=1400 port/go.sh`. `INPUT` is frame, action, game pixels, and also mutes the sound; other actions are `rclick`, `move`, `down`, `up`, `type <text>` and `fps <n>` (see `port/main.m`). `SHOT` writes `work/port/shot-01400.bmp`; `SHOT=100s` takes the picture 100 seconds after the start instead.
- Game speed buttons in a 1280×800 window: pause `click 1092 777`, Slow `1124 777`, Normal `1156 777`, Fast `1188 777`. Before 12 December 2026, runs labelled "normal speed" clicked Slow.
- Set `FPS=60` when `INPUT` has frame numbers: the port's own limit drops to 30 on battery, and to 5 in a paused city with nothing moving, which would move the clicks. Set `PORT_LOG=<file>` and `PORT_USER=work/port/user-test` when the user may be playing at the same time: the game's settings file, with the window size the clicks depend on, is otherwise shared with theirs. A test folder without settings, or with `Full Screen Mode` 1 and a size the display doesn't have, starts at the display's best size (`port_start_settings`), so the clicks miss: put `Full Screen Mode` 0 and the size in its `CaesarIV.ini`. `HEAPCHECK=1` finds use after free and double frees.
- After a change to `port/lift.flags` or the `recomp_types.h` part of `port/patch_runtime.py`, recompile the translated code with `DEV=1 ./build.sh`, then check with `tools/difftest_fast.py` and `tools/ehdiff.sh`.
- Fixes to the original game's own bugs go in `tools/patch_game.py`, then retranslate.

## Git

- `original/` and `work/` are ignored and must stay so: they hold the game and code translated from it. Don't paste translated functions into other files either.
- `third_party/` projects are submodules pinned to the versions we tested. After cloning: `git submodule update --init`.

## CodeGraph

This project is indexed (`.codegraph/` exists). The index covers `tools/`, `port/`, `third_party/`, the game's C# scripts, and any new source folder. `work/` is left out in `codegraph.json`, because it holds millions of lines of machine-translated code.

- For "how does X work" or "where is X" questions, spawn an Explore agent and tell it to use `codegraph_explore` first, with `projectPath` set to this folder's absolute path. Don't call `codegraph_explore` or `codegraph_context` in the main session.
- In the main session, use only the targeted lookups: `codegraph query`, `node`, `callers`, `callees` and `impact`, as MCP tools if available, otherwise in the shell. Run `impact` before changing a shared symbol.
- For translated game functions, use `grep` in `work/lift/gen2/` for `sub_<ADDRESS>` (8 uppercase hex digits).
- If results look out of date, run `codegraph sync`.
