# Mac port for Caesar IV

Caesar IV, the 2006 city builder, as a native app for Macs with Apple silicon. An installer makes the app on your Mac from **your own copy of the game**. This repository and the installer contain nothing of the game.

## What you need

- A Mac with Apple silicon, macOS 26 or later and 5 GB of free space. Only macOS 27 was tried.
- Caesar IV from GOG, installed: the folder with `CaesarIV.exe` in it. GOG's setup program alone won't do.
- Microsoft's `d3dx9_29.dll`, if the installer asks for it. It is on the Windows PC where the game is installed, in `C:\Windows\SysWOW64`.

## Install

1. Download `Caesar IV Installer.zip` from [the releases](https://github.com/ostoich/caesar4-mac/releases) and open it.
2. Open the installer. If macOS blocks it, go to System Settings > Privacy & Security and choose Open Anyway.
3. Choose your game's folder. If Apple's command line tools are missing, the installer offers them first.

It puts Caesar IV in your Applications folder. Your own game folder is only read.

## Play

Open the app. **Save before you quit with Command-Q: it doesn't ask.**

- **Trackpad:** slide two fingers to move the map, pinch to zoom, twist to turn, hold Option and slide to tilt.
- **Keys, gestures and the game's size:** Caesar IV > Settings.
- **Saved games:** Caesar IV > Show Saved Games in Finder. Saves from Windows go there too.

## Update

Quit the game, download the new installer and choose Update. Your saves and settings stay.

## Build it yourself

The same without the installer. Name the folder the app should go in, then the folder of your game; to update after `git pull`, the first one is enough.

```sh
git clone https://github.com/ostoich/caesar4-mac.git
cd caesar4-mac
./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"
```

## If something goes wrong

If the installer stops, it says why, and goes on from there when you try again. If the game stops, look at the end of `~/Library/Logs/Caesar IV.log`, and send that when you report a problem. Never send the app or the game's files.

How it works, and what is still missing: [the results page](docs/playable-results.md).

## Legal

This project is not affiliated with or endorsed by the developers or publishers of Caesar IV. Caesar IV and related names are trademarks of their owners. You need a legally obtained copy of the game.

The code and documents here are under the [MIT licence](LICENSE), which does not cover Caesar IV or any part of it. They use [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [mtld3d](https://github.com/athei/mtld3d) (zlib), which keep their own licences.
