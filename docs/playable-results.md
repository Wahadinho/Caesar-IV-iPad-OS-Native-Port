# Caesar IV native Mac port: playable game results

Tested 11 December 2026 on an Apple M4 Max. This covers phase 3 of the plan, "A playable game". The phase before it is in [main-menu-results.md](main-menu-results.md).

## Result: the game can be played

You can start a mission, build, watch people move in, save, and load the save in a fresh start. The saved games that came with the installation load too. One step is still open: comparing the same save with the original game.

Players start `Caesar IV.app`, which the installer or `build.sh` makes; from the project's folder, start it with `port/play.sh`.

## Results

| Check | Result |
|---|---|
| First mission, Arretium | Campaign map, briefing, tutorial texts and tips all work |
| Building | Houses, a well and a dragged road appear, cost money and show on the map |
| People | 280 move into four houses, and the tutorial moves on |
| Saving and loading | City, money, date, population and unlocked buttons are all back after a restart |
| Saved cities Caralis and Burdigala | Load and draw correctly; Caralis takes about 12 seconds |
| Advisors, world map, overlay list, game menu | Open correctly. Five of the twelve advisor pages were looked at |
| Return to the main menu, then load another city | Works |
| Events | Rome asks for tribute. Bandits arrive, "Go there" shows them marching in formation, and the script gives them orders |
| Longest run | 10 minutes of Caralis at fastest speed: 15 months, with a raid. No crash and no memory errors |
| Speed in Caralis | About 52 frames a second, both at 1280x800 and at 3456x2234 |
| "Best Graphics" preset | Draws the city with anti-aliasing and water reflections, at about 46 frames a second |
| Game time | Follows the clock, not the frame rate: the same month is reached at 30 and at 60 frames a second |
| Music in a city | Matches the game's own music file (waveform correlation 0.97, with city sounds mixed in) |
| Played by hand in full screen, 3456x2234 (13 December) | Arretium from the start, about 19 minutes in the city, until the game wrote the campaign's next save, "Kingdom Tier2 Start". No crash or error, and 60 frames a second held: the slowest minute averaged 53 |

Apart from the hand-played row, the missions were started and played with scripted mouse clicks and keys.

Tests of the translation itself, on the faster build that is now played:

| Test | Result |
|---|---|
| Exceptions, against Microsoft's own handler | 28,944 of 28,944 runs match |
| Busiest functions, against the original machine code | 597 functions match: 446 of the game, 76 of Granny, 75 of D3DX. Ten more differ in ways that don't matter (see below) |
| Functions that turn decimals into integers, after the fix below | 93 of 96 match; the other three differ in ways that don't matter |
| The 38 scenario scripts, with a made-up game | All run 3,000 steps without an error |
| Script state from six saved games, read and written again | Identical, byte for byte |

## Trackpad

| Gesture | Over the map | Over a list, message or panel |
|---|---|---|
| Two-finger slide | Moves the map; the ground stays under the fingers, and it glides on after a flick | Scrolls, a line for every 15 points |
| Option + two-finger slide | Tilts the view (if it starts up or down) or turns it (if it starts sideways) | Scrolls |
| Pinch | Zooms | |
| Twist | Turns the view | |
| Option-drag with one finger | Tilts and turns, like a drag with the right button | |

What a slide does is settled when it begins, so letting go of Option halfway doesn't make the map jump. An Option-slide settles in its first 4 points whether it tilts or turns, and does only that until the next slide. Before 19 December 2026 it did both at once. A city starts only 7 degrees from the flattest view, and once there, the sideways drift of the fingers was all that showed, so sliding up and down turned the view. Option-drag and Q, E, R and F don't have this rule. Tilting follows the game's own "invert" settings for the mouse.

**The mouse works as it did before**: the wheel zooms or scrolls, right-drag turns the view, and the screen edges scroll. Two exceptions:

- A Magic Mouse reports its slides exactly like a trackpad, so they now move the map, and it can't pinch. Switch the trackpad controls off to zoom with it.
- Option-drag turns the view with a mouse as well. Before, Option made no difference.

This is how the gestures start. The Settings window (Command-comma) has a Trackpad pane to choose what each does, which keys to hold, speeds and directions, and an action for a double-tap with two fingers and for a force click (`docs/hotkeys-plan.md`, "Step 7 results").

"Trackpad controls" in that pane switches all of this off, and so does "Trackpad Controls" in the Caesar IV menu. The choice is remembered. A slide then zooms, as it did before.

The gestures are in `port/trackpad.c`. They move the game's own camera, so its limits and map edges still apply. The game's city screen knows which control is under the pointer, and that decides between map and list.

| Check, with scripted gestures | Result |
|---|---|
| Slide of 200 pixels to the side | The ground near the middle of the view moves 200 to 211 pixels |
| Slide, twist and pinch, there and back | The picture is identical again |
| Pinch far past both limits, slide past the map's edge | Stops at the game's limits; the wheel carries on from there |
| Help page and tutorial tips | Scroll, and the map stays put, also at the end of the text |
| Controls in the side panel, and a message too short to scroll | Nothing moves |
| Empty part of the side panel | Moves the map. The game counts this area as map; the wheel zooms there too |
| Map beside an open message | Moves and zooms |
| Pinch while the help is open | Ignored, also after closing it |
| Option + slide against a right-drag | Same directions, and the same limits: 35 and 89 degrees |
| Option + slide with sideways drift (60 across, 200 up or down), also at both tilt limits | Tilts only; the heading stays within 0.3 degrees |
| Option + slide mostly sideways (200 across, 60 up or down) | Turns only |
| Letting go of Option before the glide ends | The view keeps turning; the next slide moves the map |
| All gestures with the city running, at normal and at fastest speed | The camera ends up in the same places as with the city paused |
| Gestures while the game moves the camera (mini-map, reset button) | Ignored until the game is done |
| Switched off and on again | Works, and the choice is stored |
| The same mouse script with the controls off and on: wheel, right-drag, clicks, dragging, help text | Same pictures, apart from people walking |
| Trackpad and mouse in turns, also a wheel right after a glide, with the memory checker on | Both work; no memory errors |

**Not tried by hand yet:** speed, directions and glide need a try on a real trackpad. The scripted gestures skip the Mac's own gesture recognition.

## Full screen and screen sizes

Added 14 December 2026.

**Full screen** is the Mac's own. It can be switched with the green button, Control-Command-F, View > Enter Full Screen, or "Full screen" in the Settings window (Command-comma). The choice is written to the game's own setting, "Full Screen Mode" in `CaesarIV.ini`, so the next start opens the same way. On a MacBook the picture starts just below the camera notch: the strip beside the notch stays black, and nothing is hidden behind it.

**Sizes** are chosen on the Mac side: View > Game Size in the menu bar, or the "Game size" menu in the Settings window. The game's own "Game Screen Resolution" list shows the same sizes, so the game marks the same choice. They are the sizes of the display the game opens on. These are the sizes System Settings offers for that display, from 800x600 up to the panel itself, plus the one size that exactly fills full screen below the notch:

| Display | Sizes offered | "Best" |
|---|---|---|
| MacBook Pro, 3456x2234 panel | 1920x1200, 2336x1460, 2336x1510, 2560x1600, 2624x1640, 2624x1696, 2992x1870, 2992x1934, 3456x2160, 3456x2168, 3456x2234 | 3456x2168, full screen below the notch |
| Dell U2725QE, 3840x2160 panel | 800x600 to 3840x2160 | 3840x2160 |

In both menus, the size stored in the game's settings has a tick, and "best" marks the size that fills full screen on this display. "Game's default size (1024 x 768)" puts the game's own default back. A choice is written to `CaesarIV.ini` through the game's own settings and takes effect at the next start, like a choice in the game's own list.

**Sharp pictures.** A game pixel is a pixel of the display's panel. A 2560x1600 game in a window covers 2560x1600 pixels of the screen, not scaled. A size larger than fits is scaled down to fit, keeping its shape. In full screen the picture is as large as fits, keeping its shape, and pixel for pixel at the "best" size. On the Dell, where "looks like 2560x1440" puts 1.5 panel pixels in a point, game pixels are still counted in panel pixels. A window moved to another display is fitted again for that display.

**A first start** gets full screen at the "best" size, and graphics level 2 of the game's 0 to 4, the level the port was played at. `port_start_settings` in `port/screen.m` writes them into `CaesarIV.ini` before the game reads it. Without that, until 20 December 2026:

- **The first mission crashed.** On a first start the game asks Windows for the speed of the processor and the memory to pick a level. Nobody answers on a Mac, so all its graphics settings became 0, draw distances too, and it read past a list (`0x8705B0`). It had not shown, because the settings here came with the installed game.
- **The city filled only a corner of the picture.** In full screen, for a size the display doesn't have, the game takes the next larger one but draws the city as large as the one it asked for. Its own first size is 1024x768. So in full screen such a size is replaced by the "best" one, also when the settings come from a Windows PC.

Tested by starting the first mission and saving, with: no settings; settings with a 1920x1080 full screen; a 1280x800 window, where nothing is changed; and the file a crashed first start had left.

The code is `port/screen.m` (the display's sizes and the game's settings) `port/main.m` (window, full screen) and `port/settings.m` (the Settings window). The size list reaches the game through `EnumAdapterModes` in `port/d3d9.c` and `EnumDisplaySettings` in `port/misc.c`.

| Check, in a window, with scripted input and a copy of the settings | Result |
|---|---|
| Game's list and the Settings window's menu, game opened on the Dell | 800x600 to 3840x2160; "best" on 3840x2160; the game's default last |
| Choosing 1920x1200 in the Settings menu | Written to `CaesarIV.ini` by the game's own save; the tick moves to it |
| Start at 1920x1200 on the MacBook | A window of 1920x1200 screen pixels. A click on the main menu's Settings opens it |
| 2560x1600 in a window | The window's picture is the game's picture, pixel for pixel: they line up at no offset and are equally sharp |
| 3456x2234 in a window on the MacBook | The game itself shrinks its window to 3436x2134, taking off its own frame. Shown scaled at 3201x1988 pixels; the game's picture stays 3436x2134; clicks land |
| Window moved to the Dell and back | Fitted again each time, 3328x2067 and 3201x1988 pixels; clicks land on the Dell too |
| "Game's default size" | Writes 1024x768 |
| Picking in View > Game Size and in the Settings window, in turns | Each pick is written to `CaesarIV.ini`; both menus then tick it |

Full screen, on the MacBook, with scripted input (it takes over the screen, so only with the user's OK):

| Check | Result |
|---|---|
| Start with "Full Screen Mode" 1 at 3456x2168 | Opens in full screen below the notch: 3456x2168 pixels on the screen, pixel for pixel. A picture of the screen lines up with the game's own at no offset |
| Click on the main menu's Settings in full screen | Opens it |
| Control-Command-F, then the green button, starting in full screen | Back to a window, then full screen again. "Full Screen Mode" is written 0, then 1 |
| The same, starting in a window | Full screen, then a window again; written 1, then 0 |
| "Best" on the MacBook | 3456x2168: full screen starts below the 33-point menu bar, a point lower than the notch's own safe area |

Two faults were found and fixed on the way. A window that can't be resized kept its size in full screen, centred on black, so the window can be resized while it is in full screen. And the picture's place was set again on every frame, through a rounding difference.

## What was added

| Part | How it works now |
|---|---|
| Scenario scripts | `port/csharp.c` reads and runs the game's C# files directly. There is no .NET |
| Script state in saved games | `port/nrbf.c` reads and writes the format .NET used, so saves should work in both versions. Loading one of ours in the original hasn't been tried |
| The link between scripts and game | `port/script.c` |
| Speed | Registers and floating-point values are kept in local variables (`port/lift.flags`, `port/patch_runtime.py`). Caralis went from 19 to about 52 frames a second, and loading from 67 to 12 seconds |

## Bugs found on the way

- **Random crash after a mission starts.** The game frees a text that its caller frees as well. Windows hides this mistake; here it damaged memory. Fixed in `port/misc.c`. Afterwards four mission starts and the ten-minute run showed no memory errors.
- **Two missing instructions in D3DX.** The translator left them out in four places. `tools/lift_dll.py` now fills them in.
- **Decimals that don't fit in an integer.** An x86 processor stores a fixed value in that case; the translation stored 0 or the nearest limit. Fixed for the whole game in `port/patch_runtime.py`.
- **In the game's own scripts, left as they are.** When raiders have destroyed enough, the script orders them to "Retreat", which isn't one of the twelve orders the game knows. The game refuses it. Another script line changes a list while reading it. Both stop the script for one step, and it carries on at the next. The script stops the raid itself just before that, so the raiders should leave anyway.

## Differences that don't matter

- Leftover processor flags and status bits that no code reads.
- The sign of "not a number" after 0 divided by 0.
- A division by zero, where the original processor would stop with an error.
- One D3DX function rounds its stored values toward zero for a moment, and ours rounds to nearest. For colours that is a difference of about 0.00000006.

## How sure we are about the script link

`RomeScriptInterfaces.dll` and `ScriptServer.dll`, which did this job on Windows, were not opened. Everything comes from the game program, the scripts and the saved games. That leaves a few points I concluded rather than read:

- the number behind the message type `kLocalEventMessage` (0);
- the position of some values that scripts read from the game;
- what the original does when a script fails. Here the failed step is skipped and the next one runs.

## Not checked

- **The original game, side by side.** The pictures, the speed of game time and the course of a city haven't been compared. The original doesn't run on this Mac as it is, because Rosetta isn't installed.
- **The campaign after the first mission.** Arretium was played to its end (see Results), but no later mission was started.
- **Battles.** Bandits were watched on their march to the city, but not in a fight.

## Known gaps

- **Speed.** One processor core does almost all the work, so very large cities are slow: the largest one tried runs at about 11 frames a second at Normal speed.
- **Keyboard.** Typed letters follow the US layout, for example in a save's name.
- **Font.** The game asks for Palatino Linotype, which Macs don't have, and gets Palatino. Letters may be a little smaller than on Windows.
- **Miles plug-ins.** 3D sound and effects plug-ins are reported as missing.
- **55 Windows functions** are not written yet. The game stops with a clear message if it calls one. No run of the finished build did.
- **Displays.** The game makes its size list once, at start, for the display it opens on; the Mac menus follow the window. A size smaller than full screen is enlarged in full screen and is less sharp; choose "best" for a sharp picture. Settings made before 14 December, such as 3456x2234 in full screen, are scaled to about 97% below the notch until "best", 3456x2168, is chosen. With the menu bar set to hide on the desktop, "best" is an estimate until full screen has been used once on that display; the size full screen really had is then remembered.
- **The game's Settings screen** marks the stored size, even when the game took its frame off it in a window.

## Build from scratch

`./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"` does all of it and makes `Caesar IV.app` from a folder, a disk image or a setup program (see the [README](../README.md#build)). `DEV=1 ./build.sh` is for work on the port: it takes the game from `original/game` and `original/d3dx9_29.dll`, makes no app, and also builds `work/port/caesar4`, the one-thread program that some tests use. Each step below is a function of that name in the script, with the exact commands. A step runs again only when its commands, its input files or the pcrecomp version differ from its last good run, which `work/build/<step>` remembers; its log is `work/build/<step>.log`. With 16 GB of memory or more, the graphics library, the game and the DLLs are made side by side. What the steps make:

1. **The function list**, `work/lift/functions.json` (`functions`). The ActiveMARK wrapper marks every section of `CaesarIV.exe` as writable uninitialised data, so pcrecomp's `rtti.py` and `vtable_scan.py` find nothing in it (0 classes). They read `work/lift/C4a.exe`, a copy with corrected section headers. The disassembler reads `work/lift/C4l.exe`, which also marks the wrapper's own code as data, so only the game is translated. Its seeds are the virtual functions from RTTI and the vtable scan inside the game's code, the C runtime's entry point 0x6AC89F, and every exception funclet and handler stub (`tools/eh_seeds.py`): 33,526 in all. `tools/add_function.py 726FD0` then adds a function that only a stored pointer leads to (`tools/missed_callbacks.py` finds such pointers after translating).
2. **The translated game**, `work/lift/gen2`: `tools/patch_game.py`, then `tools/run_lift.py` (`translate`). The function list is made from the unpatched copy, as it was here.
3. **The game's objects**, `work/lift/fast` and `work/lift/mt`: `port/lift_cc.sh` (`compile`), which compiles only files that changed.
4. **The DLLs**, each translated at its own base by `tools/lift_dll.py` into `work/lift/dll/<name>`, then compiled into `fast` and `mt` beside it (`library`, `compile`). `d3dx9_29.dll` is not in the game's folder: the game's installer runs Microsoft's DirectX setup, which puts it in Windows' `system32`. Where the script looks for it is under [The installer](#the-installer).
5. **The programs** (`graphics`, `build_program`): mtld3d with `make -C third_party/mtld3d RUST_STABLE=1.100 native-d3d` (its `rust-version` is 1.100, so an older `stable` fails), then `make -f port/Makefile` for `work/port/caesar4` and `make -f port/Makefile THREADS=1` for `work/port/caesar4-mt`. `port/go.sh` runs the first make and then the game for 60 seconds.

After a change to `port/lift.flags` or to the `recomp_types.h` part of `port/patch_runtime.py`, run `DEV=1 ./build.sh`, or the `port/lift_cc.sh` lines of its `compile`. Both sides must agree on where registers are kept.

`work/port/caesar4-mt` gives each thread its own registers, so its translated code is compiled into the `mt` folders with `-DRECOMP_THREADS`. See step 1 of [plan A](plan-a-skeletons-on-all-cores.md). Since 12 December 2026 `port/play.sh` plays this program, so rebuild it with `make -f port/Makefile THREADS=1` after a change; `BIN=work/port/caesar4 port/play.sh` plays the one-thread build, and `BIN=work/port/caesar4-mt port/run.sh` runs it with a time limit.

**Ghidra** is used only by `tools/ehdiff.sh`, whose `tools/ehdiff_prep.py` reads `work/ghidra/functions.tsv`. After `build.sh`, with `brew install ghidra` (it brings its own Java), this makes it. The "Failed to disassemble" errors in its log are expected.

```sh
mkdir -p work/ghidra
"$(brew --prefix)/opt/ghidra/libexec/support/analyzeHeadless" "$PWD/work/ghidra" C4a -import "$PWD/work/lift/C4a.exe" -scriptPath "$PWD/tools/ghidra" -postScript ExportFuncs.java "$PWD/work/ghidra/functions.tsv" > work/ghidra/analyze.log 2>&1
```

**The app** (`make_app` in `build.sh`) has the program and mtld3d in `Contents/MacOS`, and in `Contents/Resources` the files the program reads, at the same paths as in the project's folder: `original/game`, `work/lift/C4l.exe` and `work/lift/dll/*.dll`. `original/d3dx9_29.dll` is kept for updates. So the app runs without the project's folder and the player's game. It is signed ad hoc on the player's Mac.

- **It never writes inside itself** (`find_folders` in `port/main.m`). Saves and settings go to `~/Library/Application Support/Caesar IV`, caches to `~/Library/Caches/Caesar IV`, the log to `~/Library/Logs/Caesar IV.log`.
- **mtld3d's shader cache** always goes beside the program that runs. The app's copy of mtld3d asks `port/program.c` for that path, which answers with the caches folder. `third_party/` is unchanged.
- **The icon** is drawn by `tools/icon.m` from a picture in the player's own game, so none of its art is in this repository.
- **Saves from `port/play.sh`** are copied for the app when it is made, if the app has no folder of its own yet. From then on the two are apart.

**The game is copied** into the app, with `cp -c`, which takes no space on the same disk. The build itself reads it through the links in `work/build/original`. Playing through such a link was tried on 20 December 2026 and dropped, because it put the player's own files at risk:

- The port keeps writes out of the game's folder by comparing paths with `original`. Through a link, the current folder is the real one, so `CaesarIV.ini` was written into the game's own folder.
- Deleting a file that only the game's folder has, such as a save that came with it, deletes it there, in the copy too (read in the code, `DeleteFileA` in pcrecomp's `kernel32_ext.c`).

**Tested** on 19 and 20 December 2026, from a fresh clone in a folder with a space in its name, with an empty home folder, only Apple's command line tools (their Python 3.9 and compiler, not Xcode's) and no Homebrew or Rust to be found.

- **Same files.** The function list, all of `work/lift/gen2` and the C of all five DLLs came out byte for byte as in the working folder. `tools/disasm.py` finds the same functions as pcrecomp's own `disasm32.py`, but decodes each instruction once, so `d3dx9_29` needs 3.5 GB of memory instead of about 20.
- **The app**, opened as Finder does: with an empty home folder it reached the main menu; with saves it loaded a city, made a quick save and stored a trackpad setting. Nothing inside the app changed and its signature stayed whole. It also loaded and saved with the project's folder and the player's game closed to it.
- **A crash**, made on purpose: the log has all of its report.
- **Updating:** with the app's folder alone, the game is not copied again; after the app was moved and the port changed, only the changed file was compiled and the program replaced. Newer saves of the app stay.
- **Stopping:** Control-C, or a part that fails, stops the parts beside it at once and keeps the finished steps. The script says what to do for: no path, a missing folder, a folder or file without the game, another version, the game's folder named first, a folder that can't be written to, and a `d3dx9_29.dll` that is neither there nor downloadable.
- **Not tried:** the download of Rust's installer itself (a copy from this Mac stood in for it), a real Mac with 8 or 16 GB of memory (a virtual one with 8 GB worked, see "The installer"), a game folder from a real Windows PC, an Intel Mac, and the alert the app shows after a crash (its script compiles; nobody has seen it).

## The installer

`Caesar IV Installer.app` (`installer/`) asks for the player's copy of the game (a disk image, a setup program or the installed folder), makes `Caesar IV.app` from it on their Mac and puts that in `/Applications`, or in `~/Applications` where the first can't be written to. It is a window around `build.sh`, which does all the work. A ready-made app could never be shared, even without the game's files: its program is the game's own code, translated.

- **What it holds** (`installer/make.sh`): `build.sh`, `tools/`, `port/`, the parts of pcrecomp and mtld3d the build reads, and a folder `carried` with what `build.sh` downloads otherwise: the graphics library, ready-made, the Python packages, and innoextract for setup programs. What is left to fetch is Apple's command line tools and Microsoft's `d3dx9_29.dll`, and the installer sees to both. The licences of all of it are in its menu (`installer/licences.py`).
- **What it must not hold:** `make.sh` stops if a file in it is also in `original/`, if there is a Windows program or translated code in it, or if a file names this Mac's folders. The graphics library in `work/port` has the builder's folder names in its messages, so `make.sh` builds its own, without them. The icon has the frame of the app's, around a temple of our own, because the app's icon is cut from a picture in the game. The window shows the real one once the game is chosen.
- **Finding the game** (`find_game` in `build.sh`, so the script takes the same): a folder is searched for `CaesarIV.exe`. A disk image is opened read-only and closed again. A setup program is unpacked with innoextract if Inno Setup made it, as GOG's, or else with macOS's own `tar`, which reads zip, 7-Zip, cabinet and RAR archives, also as programs. Setup programs are looked for on an image and in a folder too. The unpacked game goes into the app, without GOG's 232 MB setup of .NET.
- **Only one edition works,** whatever it comes in: the port is made from one exact `CaesarIV.exe` (version 1.2, 16,093,185 bytes), because the translated code knows its addresses. Another one is refused with a message. The edition GOG sells has it; no other was seen.
- **Where it works:** in a copy of its sources in `~/Library/Caches/Caesar IV Installer`, so that it can go on after a stop. The folder is removed when the app is ready. An update therefore translates and compiles everything again, with the game that is in the app.
- **`d3dx9_29.dll`:** it is looked for in the game's folder, in the Windows folder of that disk, and in the DirectX package that a setup program brings along, as GOG's does. Otherwise `build.sh` downloads it (`fetch_dll`). Microsoft's DirectX package of June 2010 has it in its first 53 of 100 MB, and macOS's own `tar` unpacks it. The file can't be carried: Microsoft's licence for the DirectX SDK forbids passing it on to run on anything but Windows. If the download fails, the player can choose the file.
- **Apple's command line tools:** the installer opens Apple's window for them by itself, and goes on when they are there. Apple's window opens in the middle of the screen and has no icon in the Dock, so the installer's own window hid it at first. Now the installer's window moves to the bottom of the screen, stays above other windows while it waits, and has a button that brings Apple's to the front. Installing them any other way would need the player's password, and the licence is the player's to accept.

**Signing.** The installer in the releases is signed with a "Developer ID Application" certificate and checked by Apple (notarized), so macOS doesn't block it. Without `SIGN`, `make.sh` signs ad hoc, and macOS would block a downloaded copy until the player allows it in System Settings. Each new version to publish needs all of this again:

```sh
SIGN="Developer ID Application: <name> (<team>)" installer/make.sh
xcrun notarytool submit "work/installer/Caesar IV Installer.zip" --keychain-profile <profile> --wait
xcrun stapler staple "work/installer/Caesar IV Installer.app"
ditto -c -k --keepParent "work/installer/Caesar IV Installer.app" "work/installer/Caesar IV Installer.zip"      # again, now with Apple's approval in it
spctl -a -vv "work/installer/Caesar IV Installer.app"      # must say: source=Notarized Developer ID
```

**Tested** on 20 December 2026, with the packed installer opened as Finder does, behind the other windows, with an empty home folder and an Applications folder of its own:

- **A whole install**, from nothing, with GOG's setup program picked in the file picker, and before that with the game's folder. The app made from the setup program started the first mission and saved, with no settings of an earlier game; the other one loaded a city and saved. The user then installed it into the real `/Applications` from the same setup program, and it opened in full screen, pixel for pixel. The player's copy and the installer itself were unchanged afterwards, both signatures whole, and nothing was left in `~/Library/Caches`.
- **Without a network:** with `d3dx9_29.dll` beside the game, `build.sh` from the installer made the app with the network cut off. Without that file, the installer says what is missing; it takes the file from the player, and says so if it is another version.
- **Disk images and setup programs:** an `.iso`, a `.dmg`, a zip archive that is a program, a setup program inside a `.dmg`, a folder with a setup program, and `CaesarIV.exe` itself. Each app had every game file as in the original, and no image stayed open. A file without the game is refused with a message.
- **Downloading `d3dx9_29.dll`** from Microsoft, in the installer and with plain `build.sh`: the file is the right one, stopping ends the download too, and with the first part too short on purpose, the script went on to the whole package.
- **Stopping** ends every compiler at once; the next start goes on from there.
- **Updating** replaced the program and kept the game in the app. While the game runs, it says to quit it first.
- **What it explains:** no command line tools, a folder without the game, another version of the game, and another app named `Caesar IV.app`.
- **A downloaded installer's mark** (quarantine) on the parts it carries does not reach the app it makes.
- **Signed and notarized:** a whole install from GOG's setup program with the signed installer took about 7 minutes, and the app it made opened to the main menu. A copy downloaded from the release, with the mark of a download put on it by hand, is accepted by macOS's own check (`spctl`).
- **A Mac that never had Apple's tools, with macOS 26:** the user did a whole install with the first release in a virtual Mac (UTM on the same M4 Max; macOS 26.6.2, 8 cores, 8 GB of memory), with the installer downloaded from the release and GOG's setup program. Apple's window was hidden behind the installer's, see above. Once found, the tools were installed and the installer went on by itself. The game opened and drew a city properly.
- **Not tried:** the installer's window, as it is now, next to Apple's real one (tested with the tools missing at first and then there, but without Apple's window); dropping the folder on the window (opening it with the installer was tried); and any real Mac other than this one, so also any other chip.

## Frame limit

Added 11 December 2026, step 1 of "What is left". The game draws at most 60 frames a second, or 30 on battery when "30 frames a second on battery" is checked in the Settings window (Command-comma). It is checked unless the player unchecks it. While the camera moves the limit is 60 on battery too, so moving the map stays smooth, and it goes back to 30 a third of a second after the camera stops. Unplugging or plugging in is noticed within a second. Before, the limit was the display's rate, 120 on this Mac.

The limit is `pace()` in `port/d3d9.c`; the Settings window and the power source are in `port/main.m`. mtld3d can limit frames too, but only when the device is made, so it couldn't follow the cable.

Measured with `tools/measure.py` in Caralis and the main menu, hidden window of 1280x800. Each cell is frames a second, processor (100% = one core), processor power, graphics busy:

| Scene | Before (display's rate) | Mains power (60) | Battery (30) |
|---|---|---|---|
| Main menu | 123, 7%, 0.19 W, 39% | 60, 5%, 0.09 W, 3% | 30, 5%, 0.10 W, 1% |
| Caralis, camera still | 60, 117%, 5.4 W, 29% | 60, 112%, 5.6 W, 30% | 30, 64%, 2.9 W, 10% |
| Caralis, map moving | 88, 117%, 5.4 W, 31% | 60, 79%, 3.9 W, 21% | 60, 83%, 4.0 W, 16% |
| Loading Caralis | 12.1 s | 11.9 s | 12.2 s |

- In Caralis on mains power nothing changes, because it already ran at about 60. The gain there has to come from less work per frame.
- The moving view scrolled towards the map's edge, which costs less to draw, so it ran at 88 before.
- Loading presents only about 13 frames, so the limit doesn't slow it.
- Game time keeps its speed: at fastest speed, Caralis went from September to November in about a minute at 60 and at 30 frames, and the treasury fell by about the same.
- Checks: pretending to unplug drops to 30 within a second and plugging in goes back to 60; unchecked, it stays at 60 on battery; unchecking is remembered; a picture of the Settings window shows both options.
- The graphics figure for the menu at 123 frames varies between runs (39 to 55%).

**Not checked:** a real power cable (only pretended; the reading comes from the system), how smooth 30 and 60 look on the 120 Hz screen, opening the Settings window by hand, Low Power Mode.

## Thinking paced by the clock

Added 12 December 2026, stage 2 of [the 60 fps plan](plan-60fps-big-city.md). The game lets its people and buildings decide what to do next on a wheel of 101 buckets, one bucket a frame, so the more frames, the more thinking: twice as much at 60 frames as at 30. The port now turns the wheel by the clock, 30 buckets a second, as the original did at 30 frames a second, whatever the frame rate. "People think as the game did at" 20, 30 or 60 frames a second in the Settings window changes that; 30 is the default. Thinking gets at most half of the game's thread, and a fifth while the map moves. A city too big for that, such as Roma et Nero, thinks less often instead of drawing fewer frames, but never less often than the game's own loop would: once a bucket has spanned half a second of game time, it is finished in that frame, as the game does (at Fast in Roma et Nero, on nearly every frame). Each unit still thinks through the game's own functions, in the game's own order. The code is `port/pulses.c`; results and checks are in the plan.

## Resting while paused

Added 13 December 2026, stage 3 of [the 60 fps plan](plan-60fps-big-city.md). In a city, with the game paused, the camera still and no input for a second, the game draws only 5 frames a second. Before, it drew the same picture as fast as it could: Roma et Nero paused gave the same picture, pixel for pixel, for 18 seconds at 17 frames a second. While resting, the game waits for input rather than sleeping, so a click, a key or the pointer moving brings it back to full speed at once. The main menu, a running game and a moving camera never rest. "Rest while paused" in the Settings window turns it off; it is on unless the player unchecks it. The code is `pace()` in `port/d3d9.c`. Game time comes from the city's scene (`port/pulses.c`), and the last input from the event loop in `port/main.m`.

Roma et Nero paused, nothing moving, `tools/measure.py`, two rounds in turns:

| | Frames a second | Processor | Power | Graphics busy |
|---|---|---|---|---|
| Before | 17.6 / 17.5 | 111% | 5.33 / 5.43 W | 13.3 / 13.5% |
| Resting | 5.0 / 5.0 | 35% | 1.58 / 1.72 W | 4.7 / 4.9% |

- The music goes on while resting: a recording of 52 seconds paused has no gaps or clicks, and its level is the same as at full speed, so the game's sound doesn't depend on its frames.
- **Not checked by hand:** waking at once on real input. The scripted tests post their input between frames, so they don't wait on it; the wait is AppKit's own `nextEventMatchingMask`.

## Lock memory in big cities

Added 13 December 2026. Roma et Nero at Fast stopped after about five minutes with "no room for 16 MB of Lock memory". Lock memory holds the copies of textures and buffers that the game writes into. mtld3d takes it from `reserve` in `port/d3d9.c` in steps of 16 MB and never gives it back, though it reuses what it frees.

- **The scene, not a leak.** Once loaded, Roma et Nero takes 1.1 GB of it, though its textures and buffers hold under 300 MB: mtld3d pads every buffer to whole 16 KB pages, which Metal needs, and the city has 14,000 small ones. A rain or snow shower adds 41,000 more within 30 seconds, made by the game's precipitation particle emitters, of 0.6 to 4 KB each: 110 MB of data in 650 MB of pages. They go when the shower ends. The run that stopped had a wave of fires instead, whose flame and smoke emitters make the same kind of buffers. Between peaks, use creeps up with the weather, to 1.3 GB after ten minutes.
- **The fix.** Lock memory now reaches up to 0xFF000000 instead of 0xF0000000: 2,032 MB instead of 1,792. Nothing else uses that range. When it is full, 16 MB blocks come from the top of the game's own 2 GB, downward, as long as the game keeps 512 MB free there. The padding is mtld3d's and stays.
- **Checks.** Before the fix, two more ten-minute runs at Fast went through, at most 1,552 MB, during a shower. After it, ten minutes with the default runner: no failure, at most 1,296 MB. Ten minutes with `PULSES=frames` and the upper range cut to 1 GB (`LOCK_HIGH_MB=1024`): 208 MB came from below 2 GB without trouble, until the game's 512 MB would have run short after nine minutes and the game stopped with "Ran out of memory". The cut was there to show that.
- **The game's own memory runs out at Fast.** Below 2 GB the game can have 1,776 MB. In Roma et Nero at Fast it held 930 MB after 5 minutes, 1,210 after 15, 1,460 after 25 and 1,740 after 36: about 26 MB a minute, not levelling off. Then a 48-byte block could not be had, the game threw `bad_alloc`, nothing caught it, and it stopped. Lock memory was not involved: it stayed above 2 GB, at 1,456 MB. Fixed in the game's code, see below.
  - **What grows.** People leaving the city (`TGoalEmmigrate`) search for a way to the map edge (`TGoalPathToMapEdge`, 0x743D10, through the game's route search at 0x510620). A search keeps every tile it has looked at, 48 bytes each, until it ends; each step (returning 2) adds about 33. From about the sixth minute so many people leave that there are over 30,000 such steps a minute. After 36 minutes these blocks held 717 MB, in 15.7 million blocks. Everything else the game held grew by 15 MB. The port's heap, which keeps freed blocks for their own size only, added about 70 MB.
  - **Why the searches don't end.** A search heads for the nearest tile on the map's border, but in Roma et Nero (512 × 512 tiles) most of the border can't be walked, and some districts reach no open stretch at all. A search walks up to a closed border, then fills everything within its length limit (1.25 times the distance to the nearest border, plus 20), tens of thousands of tiles, before it finds an open stretch or fails. It gets only 25 tiles a step instead of 100 when the last frame took over 30 ms, and at Fast the city draws 2 frames a second. So searches lived for minutes, and people started them faster than they ended: 89 searches held 50 MB at six and a half minutes. A walk searches up to three times before it fails, and a person whose walk failed stayed in the city.
  - **The fix** (`tools/patch_game.py`, 0x743BB0, 0x743FEE, 0x6EEC80, 0x73B780). Map-edge searches get 100 tiles a step whatever the frame time, and give up after 5,000 (about 7,000 tiles, 0.3 MB, 50 steps). A search that found the edge is deleted when the walk starts, not when it ends. A person whose walk to the edge fails leaves the map anyway, without walking there. With a limit of 20,000 the searches alive at once still passed 110 MB after nine minutes and kept growing. Searches seen to find the edge looked at 29 to 26,580 tiles, so some people who would have found it now leave where they stand.
  - **After the fix**, 20 minutes at Fast with `TRACE=heapmem`: the game held 929 MB at 5 minutes, 1,009 at 9, 1,037 at 15 and 1,057 at 20, about 4 MB a minute from the ninth minute (before: 930 at 5 and 1,210 at 15, and it ran out at 36). The searches alive at once held 9 to 31 MB, and none took more than 50 steps or 7,700 tiles. 126 searches found the edge; the walks of 838 people failed, and they left. 17 people seemed to fail more than three times, minutes apart: probably new people at the addresses of people who had left, which the tracer can't tell apart. Not checked: longer than 20 minutes, and how people leaving where they stand looks while playing.
  - **The game's, not the port's pacing.** With the game's own loop (`PULSES=frames`) it grows the same way: 26 MB a minute from the sixth minute.
  - **At Normal**, 20 minutes: these searches stop after the first five minutes, and the game's memory grows 2 to 5 MB a minute, more slowly as time goes on (860 MB at 5 minutes, 914 MB at 19).
  - **Not known:** why so many people leave at Fast, and whether the original game does the same on a PC.
  - **Tools.** `TRACE=heapmem` (`port/heapmem.c`) logs the live blocks every minute, by size class and by the game functions that made them, and counts these searches by their result. It also counts the map-edge searches alive, by size and age, says where the four largest began and are now, and logs where the first 25 found the edge or failed, and which person failed more than once. It is not in the Makefile's list: add `heapmem.o` to `OURS` on the make command line. The logs are in `work/port/measure/heapmem/`.
- **Not checked:** a shower and fires at once, and hours of play at Normal.

## Tools for finding faults

- `INPUT` has the actions `slide <dx> <dy>`, `glide <dx> <dy>`, `pinch <ratio>`, `twist <degrees>`, `wheel <notches>`, `option 1` (or `control 1`, `shift 1`), `smartzoom`, `forceclick`, `gesture <name> = <value>` (the Trackpad pane's control), `gestures` (a picture of that pane in `work/port/trackpad.png`; `gestures reset` for its Restore Defaults), `camera` (logs where the view looks), `rdown`, `rup`, `trackpad`, `battery 1` or `0` (pretend to be on battery), `battery30` (the setting), `settings` (writes a picture of the Settings window's General pane to `work/port/settings.png` and logs the size menu), `size <w> <h>` or `size default` (sets the size directly), `viewsize` and `popsize` with the same arguments (picks it in View > Game Size, or in the Settings window's menu), `screen <n>` (moves the window onto display n), and `full`, `ctrlcmdf` and `green` (full screen through the menu, the keys or the green button; ignored with `BEHIND` or `WINDOWED`); see `port/main.m`. `PORT_SCREEN=<n>` opens the game on display n (0 has the menu bar). `TRACE=trackpad` logs what the camera does. `TRACKPAD`, `BATTERY30` and `ON_BATTERY` set to `0` or `1` overrule the settings and the power cable.
- Keys (`docs/hotkeys-plan.md`, `port/hotkeys.c`): `INPUT` also has `key <vk> control shift option command` (any of the four words; a Command chord goes to the menus), `menu`, which logs the Game menu (`port/gamemenu.m`) as it would open now, `pick <action>`, which chooses its item, `keyeq <vk>`, which says whether a plain key would set off a menu item, `hold <vk>`, `release <vk>`, `bind <action> = <keys>`, which writes a `Mac Key` entry into the test's `CaesarIV.ini` and changes the keys at once, and `do <action>`, which runs one of the port's own actions as its key would (`do 11/402` presses Slow, `do TurnLeft` turns for 4 frames). `HOTKEYS=0` or `1` overrules `Mac Keys` in the settings file. `TRACE=hotkeys` logs each of the game's key bindings that fires, the form in front, the controls pressed with the mouse or by key, each turn or tilt held (degrees turned), the game speed and pause, the build tool, building type and open build panel, and the overlay by name. `do 11/828` chooses the well, opening the water panel first if it is closed; `do 28/7` opens the options, then their save screen. The Keys pane of the Settings window has `keys [text]` (a picture, searching), `typekey`, `record`, `restore`, `usekeys`, `resetkey` and `clearkey` (step 5 results in the plan). Without a Dell connected, a test's `CaesarIV.ini` needs `Full Screen Mode` 0 for `SIZE` to hold the game's size.
- `TRACE=counts` logs draws and skeletons per frame, and the time spent working out animation tables (`port/animtables.c`).
- `ANIMTABLES=0` turns off the animation table cache (`work/port/cache/animation-tables.bin`); `ANIMTABLES=check` works every table out anyway and compares it with the kept one. Deleting the file empties the cache.
- `WORKERS=<n>` caps the threads `port_parallel` uses in the THREADS=1 build, and `WORKERS=1` keeps everything on the game's thread. `WORKERS=test` checks translated maths run in parallel against the same run one call at a time; `WORKERS=guard` checks that a job can't call an unsafe Windows function. See [plan A](plan-a-skeletons-on-all-cores.md).
- `SKELETONS=0` samples skeletons in the old order: one after another, on the game's thread. In the THREADS=1 build the default samples them ahead, on all cores, while the game falls behind its frame limit. `SKELETONS=check` samples ahead, then lets the game sample in the old order and compares bones and animation clocks bit for bit. `SKELETONS=resample` samples each of the game's samples again on all worker slots at once and compares.
- `PORT_LOG=<file>` keeps a test's log apart, so it doesn't overwrite the log of a game being played at the same time.
- `PORT_USER=<folder>` gives a test its own settings and saves instead of `work/port/user`. The game's settings file holds the window size, which the clicks of `INPUT` depend on, and a game being played rewrites it. `work/port/user-test` has copies of the saves and a 1280 × 800 window (the settings file is UTF-16).
- `SKELETONS_PER_THREAD=<n>` (default 150) sets how many models a thread gets when sampling ahead; `TRACE=controls` counts Granny control calls on models sampled ahead that are still waiting for their turn; `SKELETONS_AUDIT=<n>` compares all writable guest memory before and after the nth batch; `SKELETONS_FILL=1` (with `check`) fills our poses with a pattern before sampling.
- `SKELETONS_REUSE=0` samples every skeleton every frame. By default, where skeletons are sampled ahead (and in check mode), a model whose sample would have exactly the inputs of its last one keeps that sample's bones, which while the game is paused is nearly every model. `SKELETONS=check` compares every sample that would be kept with the game's own, bit for bit. See [plan A](plan-a-skeletons-on-all-cores.md).
- `FAST=0` runs the game's own versions of the functions that `port/fast.c` does faster (so far its case-blind string hash, 0x479110); `FAST=check` runs both every time and logs any difference.
- `PULSES=frames` lets the game turn its own wheel, a bucket a frame; `PULSES=check` does that and follows it with our model of the wheel, unit by unit, logging any difference. The default is our runner by the clock. `THINK_RATE=<n>` sets its buckets a second over the Settings window's choice; `THINK_SHARE` (0.5) and `THINK_SHARE_MOVING` (0.2) the most of the game's thread that thinking takes; `THINK_LAG` (0.5) the game seconds a bucket may span before it is finished in the frame.
- `REST_FPS=<n>` sets the frames a second while paused and nothing moves (5), overruling the Settings window; `REST_FPS=0` never rests. `FPS` turns resting off too, so tests that click by frame number keep their pace. Every `PULSES_EVERY` frames (3,600) the log gets buckets a second, the thinking's time and how often the share stopped it.
- `TRACE=pulses` logs, every `PULSES_EVERY` frames (600), what the simulation thinks per frame: units by class with their time, route searches started and the path finders' steps (`port/pulses.c`).
- `TRACE=lockmem` logs each 16 MB step of Lock memory and, every 30 seconds, the live textures and buffers by kind and pool, the game functions that made the most of them, how the pages stand and how much the game holds below 2 GB (`port/d3d9.c`). `LOCK_HIGH_MB=<n>` takes only n MB above 2 GB, to test what comes after.
- `TRACE=d3dcount` logs Direct3D calls a frame by method, how many set what was already set, and state block applies. `TRACE=d3dstate` hashes, at each draw, the device state that draw reads, and logs a hash a frame: two frames that set up every draw alike hash the same. With a switch that alternates frames (`DRAW_FILTER=alt`), `D3DSTATE_DIFF=1` names the first draw that differs and the states that differ there (`port/d3d9.c`).
- `TRACE=binders` and `TRACE=techniques` count the game's effect parameter binders and technique choices over frames 1,300 to 1,310 (`BINDERS_AT` moves them); `DRAW_FILTER=1` skips effect parameter Sets that repeat a value, and `TRACE=draw` logs how many (`port/draw.c`, off by default: no faster).
- `TRACE=walk` logs, every 60 frames, the time of each part of the game's preparing of a frame (skeletons, bounds, the walk of the scene, the sort), the models whose bounds are redone, skeleton updates, objects and items, and how many items handed to the draw loop are byte for byte as in the frame before (`port/walk.c`). It uses the hooks in `port/patch_runtime.py` (`HOOKS`): game functions of the walk that our code can wrap or replace, switched on at run time.
- `WALK_CULL`, `WALK_VISIT` and `WALK_ITEMS` (the last needs `WALK_VISIT`): parts of the game's walk of the scene done by our own code in `port/walk.c`: the culling tests, the visits of groups, transforms, skeletal models and geometry nodes, and the items below them. Set to `alt`, ours runs every other frame; with `TRACE=walk` in a paused city, every item must then come out byte for byte as in the frame before, and the first difference is logged. `WALK_CULL=check` runs both tests at every node and logs any difference. All three are on; `=0` gives back the game's own code for that part. In paused Roma et Nero they take the walk from 22.9 to 7.4 ms a frame, and the game from 17.9 to 23.5 frames a second (`docs/plan-60fps-big-city.md`, stage 5).
- `SHOT` also takes seconds since the start: `SHOT=100s,200s` writes `work/port/shot-t0100.bmp` and `shot-t0200.bmp`, so runs at different frame rates can be compared at the same game time. The log gives each shot's frame and time.
- `python3 tools/measure.py` measures processor, energy, graphics time, memory and wake-ups in phases of a run, and how long loading took (see its first lines).
- `HEAPCHECK=1 port/run.sh` reports memory that is used after it was freed, or freed twice.
- `work/venv/bin/python tools/difftest_fast.py --pe work/lift/C4l.exe --gen work/lift/gen2 --cases 25 --seed 4 <address> ...` compares functions with the original machine code.
- `tools/ehdiff.sh` compares exceptions with Microsoft's handler.
- `tools/test_csharp.c` and `tools/test_nrbf.c` test the scripts and their saved state. How to build them is in their first lines.
- `tools/vtable.py <name>` lists the virtual functions of a game class.

## What the game uses

Quiet fans are one of the two reasons for this port, so this matters as much as frames per second. Measured with `tools/measure.py` on an Apple M4 Max, in a hidden window of 1280x800 with medium graphics. 100% is one processor core.

| Scene | Limit | Frames a second | Processor | Processor power | Graphics busy |
|---|---|---|---|---|---|
| Main menu | 60 | 60 | 7% | 0.15 W | 2% |
| Small city ("port test") | none (display: 120) | 120 | 55% | 3.1 W | 29% |
| Small city | 60 | 60 | 32% | 1.6 W | 14% |
| Caralis | none (display: 120) | 60 | 117% | 5.4 W | 28% |
| Caralis | 60 | 60 | 111% | 5.9 W | 29% |
| Caralis | 30 | 30 | 55% | 3.2 W | 15% |

The two limited Caralis rows were measured again with the build that has the trackpad controls.

Where the main thread's time goes in Caralis:

| Part | Share |
|---|---|
| The engine's renderer, preparing the picture (`sub_005BA4F0`) | 53%: 33 for working out what to draw, 12 for skeletons, 8 not identified |
| The engine's renderer, drawing it (`sub_005BA080`) | 32%: 13 in D3DX, 6 in Direct3D calls |
| People and their decisions (`sub_008A9800`) | 13% |

- New shaders alone could only touch the 6%. Replacing the engine's renderer could reach up to about 85%. That is an upper limit, not an expected saving.
- The game wakes the processor 7,000 to 9,000 times a second, even in the menu. Two likely causes are short sleeps in the runtime's waiting functions (`hle_wait` and `hle_enter_cs` in `kernel32.c`). This hasn't been traced yet.
- The original asks the system not to wait for the display, so it draws as fast as it can. That is probably why it runs hot under CrossOver, but it couldn't be measured here.

**Not measured:** full screen or a large window, graphics power, the fans themselves, cities larger than Caralis.

## What is left

Agreed on 11 December 2026: **each step gets its own plan, and work starts once that plan is agreed.** The frame limit comes first.

1. **Frame limit: done**, see "Frame limit".
2. **Less processor work per frame.** Matters most in big cities. One small part: build mtld3d with its `production` profile for playing (`PROD=1`). The `release` build the port uses keeps its debug checks, one of which shows in the Caralis profile. Keep the checked build for tests.
3. **Fewer wake-ups.** Real waits instead of short sleeps, in our own copies of the runtime files.
**Steps 4 and 5 now have a joint plan: [cores-and-gpu-plan.md](cores-and-gpu-plan.md).** It found that the graphics chip already does the skinning. Its stage 1 is done: animation tables are kept on disk, so Caralis loads in 7.2 s instead of 11.9 s, without the short stutters when new animations appear. Decided on 12 December: processor and graphics use during play come before loading time.

4. **Our own Metal renderer: undecided.** Measure again after steps 1 to 3. Then, if agreed, a trial with the skeletons only (12%), comparing processor time, energy and graphics time at the same frame limit. To check first: who uses the bone positions, whether models can be animated separately, and whether the graphics chip already does part of it.
5. **Use all processor cores**, for shorter loading and smooth big cities without more power overall. Translated code can only run one thread at a time, so each part has to be rewritten first. In this order:
   1. Loading a city, if models can be unpacked separately. Whether this comes before steps 2 to 4 is open.
   2. Skeletons, the trial from step 4.
   3. Working out what to draw.
   4. Sending it to be drawn, which needs our own renderer.
   5. People and their decisions: last or never, because it could change how a city develops.
6. **A settings window** for the port's own options. A Mac Settings window (Command-comma) exists, with 30 frames on battery and the like in its General pane, every key in its Keys pane, and the gestures, their speeds, directions and keys in its Trackpad pane. The menu bar's Game menu has pause, the speeds, saving, loading and undo. Still open: cores, and whether the game's own Settings screen should hold them instead.
7. **Open checks:** the items under "Not checked" and "Known gaps", and the trackpad by hand.
8. **Near the end: the original game's own faults.** Agreed on 13 December 2026: fixes and speed-ups of the game's own code wait until the port is nearly done. Waiting so far:
   1. A 40-minute run of Roma et Nero at Fast, to check that the game's memory stays level past the 36 minutes where it used to run out (see "The game's own memory runs out at Fast"; tested for 20 minutes).
   2. A double free at 0x8898E7: a route goal's Process deletes its search at +0x10 without clearing it, and Activate deletes it again when a walk fails and +0x61 (search again) is set. Found in the code, not seen happening; map-edge goals have +0x61 cleared.
   3. Map-edge searches: why so many people leave at Fast, and keeping the way out of each district instead of searching again for every person who leaves.

Two ideas, not decided: a tutorial of the game's rules, and more cheat codes.
