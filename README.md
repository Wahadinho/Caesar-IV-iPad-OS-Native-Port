# Mac port for Caesar IV

Caesar IV, the 2006 city builder, as a native app for Macs with Apple silicon. One script makes the app from **your own copy of the game**. This repository contains no game files and no ready-made app.

## What you need

- A Mac with Apple silicon, 5 GB of free space and an internet connection. Only macOS 27 was tried.
- The folder of Caesar IV from GOG, the one with `CaesarIV.exe` in it.
- Microsoft's `d3dx9_29.dll`, which the game's installer puts in `C:\Windows\SysWOW64`. Copy it into the game's folder.
- Apple's command line tools: `xcode-select --install`.

## Build

Name the folder the app should go in, then the folder of your game:

```sh
git clone https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"
```

This makes `Caesar IV.app`, with a copy of the game inside. Your own game folder is only read. You can move the app anywhere.

## Play

Open the app. **Save before you quit with Command-Q: it doesn't ask.**

- **Trackpad:** slide two fingers to move the map, pinch to zoom, twist to turn, hold Option and slide to tilt.
- **Keys, gestures and the game's size:** Caesar IV > Settings.
- **Saved games:** Caesar IV > Show Saved Games in Finder. Saves from Windows go there too.

## Update

Quit the game, then name only the folder the app is in. Your saves and settings stay.

```sh
git pull
./build.sh "/where/the/app/is"
```

## If something goes wrong

If the build stops, it says why; run the same command again to go on. If the game stops, look at the end of `~/Library/Logs/Caesar IV.log`, and send that when you report a problem. Never send the app or the game's files.

How it works, and what is still missing: [the results page](docs/playable-results.md).

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. You need a legally obtained copy of the game.

The code and documents here are under the [MIT licence](LICENSE), which does not cover Caesar IV or any part of it. They use [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [mtld3d](https://github.com/athei/mtld3d) (zlib), which keep their own licences.
