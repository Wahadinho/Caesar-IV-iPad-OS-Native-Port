# Mac port for Caesar IV

A native macOS port of Caesar IV, the 2006 city builder, for Macs with Apple silicon. One script translates the game's Windows code from **your own copy of the game** and builds a Mac program from it. The graphics are drawn through Metal.

The game can be played: missions, building, saving and loading work, in a window or in full screen. You can change nearly every key and trackpad gesture.

This repository contains no game files, no translated code and no ready-made app.

## What you need

- **A Mac with Apple silicon.** The port is built and played on macOS 27; older versions were not tried.
- **The files of Caesar IV from GOG**, as its installer puts them on a disk: the folder with `CaesarIV.exe` in it.
- **Microsoft's `d3dx9_29.dll`**, which the same installer puts in Windows' own folder, `C:\Windows\SysWOW64` (`system32` on a 32-bit Windows).
- **Apple's command line tools.** If you don't have them, run `xcode-select --install`.
- **5 GB of free disk space** and an internet connection.

## Build

```sh
git clone https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
./build.sh "/path/to/Caesar IV"
```

Without a path, the script asks for it, and you can drag the folder into the Terminal window. The first build takes about 7 minutes on an M4 Max, and longer on slower Macs. You can stop it with Control-C: `./build.sh` goes on from there, and needs no path any more.

Whatever else it needs, such as Rust and two Python packages, it downloads into this folder. If you already use rustup, it adds Rust 1.100 to that instead.

**Your own game is only read.** The script copies it to `original/game`, and the port uses that copy from then on. On the same disk, the copy takes no extra space.

**`d3dx9_29.dll`** is found by itself if it's in the game's folder, or in the Windows folder of the disk the game is on. Otherwise name it too:

```sh
./build.sh "/path/to/Caesar IV" "/path/to/d3dx9_29.dll"
```

## Play

```sh
port/play.sh
```

The first start takes its settings from your copy of the game. **Save before you quit with Command-Q: it doesn't ask.**

| Keys | What they do |
|---|---|
| W A S D or the arrows | Move the map |
| `[` and `]` | Zoom out and in |
| Q and E, R and F | Turn the view; tilt it up and down |
| P, `-` and `=` | Pause; slower and faster |
| O, Space | The overlay menu; the last overlay off and on |
| Esc | Cancel, close a panel, or open the options, where you save and load |
| Command-S, F12 | Quick save, quick load |

**On a trackpad,** slide two fingers to move the map, pinch to zoom and twist to turn. Hold Option and slide to tilt or turn.

**To change keys, gestures or the game's size,** open Caesar IV > Settings (Command-comma). Control-Command-F switches to full screen and back.

**Your saves and settings** are in `work/port/user`. Back up that folder: everything else in `work/` can be built again. Saves from Windows go in `work/port/user/game/Data/Saved Games`.

## Update

Quit the game, then run these. The script repeats only what changed.

```sh
git pull
./build.sh
```

## If something goes wrong

- **The build stops:** it says why, and which log to look at. Run `./build.sh` again once that is fixed.
- **The game stops or doesn't start:** look at the end of `work/port/play.log`, which holds the last run only.

When you report a problem, send the end of that log. Never send the game's files, or anything else from `original/` or `work/`: they hold the game and the code translated from it.

## Known gaps

- Very large cities are slow: the largest one tried runs at about 11 frames a second at normal speed.
- Typed letters, as in a save's name, follow the US keyboard.
- A few dozen Windows functions are not written yet. If the game calls one, it stops and the log names it.

More in [the results page](docs/playable-results.md), which also covers [how the build works](docs/playable-results.md#build-from-scratch), [every trackpad gesture](docs/playable-results.md#trackpad) and the tools for testing.

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. No part of the game is included or distributed here; you need a legally obtained copy.

The code and documents in this repository are under the MIT licence (see [LICENSE](LICENSE)). It uses [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT), which translates the game's code to C, and [mtld3d](https://github.com/athei/mtld3d) (zlib), which draws Direct3D 9 on Metal. Both keep their own licences. The licence does not cover Caesar IV or any part of it.
