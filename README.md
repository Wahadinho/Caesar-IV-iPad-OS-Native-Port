# Mac port for Caesar IV

A native macOS port of Caesar IV, the 2006 city builder, for Macs with Apple silicon. The game's own Windows code is translated to C from **your own copy of the game**, then compiled for the Mac. Its Direct3D 9 graphics are drawn through Metal.

This repository holds only the tools and the Mac side. It contains no game files, no translated code and no ready-made app. You need your own copy of Caesar IV; the GOG version is the one tested.

## State

The game can be played: missions, building, saving and loading work, including the saves that came with the game. On a trackpad you can move, zoom, turn and tilt the map with gestures (see [the list](docs/playable-results.md#trackpad)); the mouse works as it always did. Results, known gaps and measurements are in [docs/playable-results.md](docs/playable-results.md).

Some known gaps: typed letters follow the US keyboard layout, and a few dozen Windows functions the game might call are not written yet (the game stops with a clear message if it calls one). Very large cities are still slow; [docs/plan-60fps-big-city.md](docs/plan-60fps-big-city.md) is the plan for that.

## What you need

- A Mac with Apple silicon
- Xcode's command line tools
- Rust, to build mtld3d
- Python 3 with `capstone`, `pefile` and `unicorn`
- Ghidra and a Java runtime (both from Homebrew), for the analysis step
- Caesar IV, installed from GOG

## Building

The steps from a fresh clone are still being written up and haven't been tested end to end yet. What exists so far:

```sh
git clone --recurse-submodules https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
python3 -m venv work/venv
work/venv/bin/pip install capstone pefile unicorn
```

Copy the installed game folder to `original/game`. Then follow [Build from scratch](docs/playable-results.md#build-from-scratch). `port/play.sh` plays the game with sound.

`original/` and `work/` are ignored by git. Keep it that way: they hold the game and the code translated from it.

## Layout

| Folder | What |
|---|---|
| `tools/` | Translation scripts, fixes for the game's own bugs, tests, a test host |
| `port/` | The Mac side: window, Direct3D, sound, text, trackpad, missing Windows functions |
| `docs/` | Results of each phase and the plans |
| `third_party/` | [pcrecomp](https://github.com/sp00nznet/pcrecomp) (x86 to C translator, MIT) and [mtld3d](https://github.com/athei/mtld3d) (Direct3D 9 on Metal, zlib), as submodules |
| `original/` | Your copy of the game (not in the repository) |
| `work/` | Everything generated: translated code, objects, logs (not in the repository) |

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. No part of the game is included or distributed here; you need a legally obtained copy.

The code and documents in this repository are under the MIT licence (see [LICENSE](LICENSE)). The projects in `third_party/` keep their own licences. The licence does not cover Caesar IV or any part of it.
