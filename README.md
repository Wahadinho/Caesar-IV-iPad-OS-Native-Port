# Mac port for Caesar IV

Caesar IV, the 2006 city builder, as a native app for Macs with Apple silicon. An installer makes the app on your Mac from **your own copy of the game**. This repository and the installer contain nothing of the game.

## What you need

- A Mac with Apple silicon, macOS 26 or later, 7 GB of free space and an internet connection. Only macOS 27 was tried.
- Your own copy of Caesar IV for Windows, version 1.2: a disk image (`.dmg`, `.iso`), a setup program (`.exe`), or the folder it is installed in. Only the edition GOG sells is known to work.

## Install

1. Download `Caesar IV Installer.zip` from [the releases](https://github.com/ostoich/caesar4-mac/releases) and open it.
2. Open the installer. If macOS blocks it, go to System Settings > Privacy & Security and choose Open Anyway.
3. If Apple's window about command line tools appears, choose Install there. Then choose your copy of the game.

It downloads whatever is missing and puts Caesar IV in your Applications folder. Your own copy is only read.

## Play

Open the app. **Save before you quit with Command-Q: it doesn't ask.**

- **Trackpad:** slide two fingers to move the map, pinch to zoom, twist to turn, hold Option and slide to tilt.
- **Keys, gestures and the game's size:** Caesar IV > Settings.

## Saved games

Caesar IV > Show Saved Games in Finder opens the folder they are in:

```
~/Library/Application Support/Caesar IV/game/Data/Saved Games
```

To go on with a city from Windows, copy its `.c4s` file there. On the PC it is in `Data\Saved Games` in the game's folder.

## Update

Quit the game, download the new installer and choose Update. Your saves and settings stay.

## Uninstall

1. Quit the game, and move Caesar IV and the installer to the Trash. Your saves and settings stay, for a later install.
2. To remove those too, copy any saves you want to keep, then paste this into Terminal. **It deletes your saved games for good.**

```sh
rm -rf ~/Library/"Application Support/Caesar IV" ~/Library/Caches/"Caesar IV" ~/Library/Caches/"Caesar IV Installer" ~/Library/Logs/"Caesar IV.log" ~/Library/Preferences/io.github.ostoich.caesar4-mac.plist ~/Library/Preferences/io.github.ostoich.caesar4-mac.installer.plist
```

Apple's command line tools stay, because other programs may use them. If nothing else does, delete the folder `/Library/Developer/CommandLineTools`.

## Build it yourself

The same without the installer. Name the folder the app should go in, then your copy of the game; to update after `git pull`, the first one is enough.

```sh
git clone https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
./build.sh "/where/to/put/the/app" "/path/to/your/Caesar IV"
```

## If something goes wrong

If the installer stops, it says why, and goes on from there when you try again. If the game stops, look at the end of `~/Library/Logs/Caesar IV.log`, and send that when you report a problem. Never send the app or the game's files.

How it works, and what is still missing: [the results page](docs/playable-results.md).

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. You need a legally obtained copy of the game.

The code and documents here are under the [MIT licence](LICENSE), which does not cover Caesar IV or any part of it. They use [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [mtld3d](https://github.com/athei/mtld3d) (zlib), which keep their own licences.
