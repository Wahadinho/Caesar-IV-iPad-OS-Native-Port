# Caesar IV native Mac port: main menu results

Tested 11 December 2026 on an Apple M4 Max. This covers phase 2 of the plan, "Boot to the main menu". The phase before it is in [feasibility-results.md](feasibility-results.md).

## Result: the main menu works

The game starts as an Apple silicon program, plays its logo movies, loads its files and shows the main menu. Direct3D 9 is drawn with Metal through mtld3d. There is no Wine and no Rosetta.

Start it with `port/play.sh`.

## Results

| Check | Result |
|---|---|
| Logo movies | Both play, and Esc skips them |
| Main menu | Drawn correctly. The background matches the game's own artwork file |
| Start New Game, Load Saved Game, Settings, Tools | Each opens its screen |
| Campaign map, scenario list, other campaigns | Open without errors |
| Leave Rome | Quits with nothing left running. The exit code is 1; I haven't checked whether Windows gets the same |
| Window mode, 1280x800 | Works, about 220 frames a second on average over 30 s |
| Full screen, 3456x2234 | Works, about 112 frames a second on average over 40 s, limited by the display |
| Changing the resolution in Settings | Saved. The game then asks for a restart, which is its own message |
| Menu music | Matches the game's own music file (waveform correlation 0.9992) |
| Longest run | 60 s, no crash |

How these were tested:

- **Mouse and keyboard** were scripted: clicks and keys were sent to the window as Mac events, the same way real ones arrive. The project owner then used the menus by hand, up to the campaign map.
- **Sound** was recorded just before the speakers, with the speakers muted.
- **Speed** at the menu says little about speed in a city.

## What was added

| Part | How it works now |
|---|---|
| Granny, D3DX, Bink, Miles and its MP3 decoder | Translated from the original libraries, like the game |
| Window, input, full screen | `port/main.m` |
| Direct3D 9 | `port/d3d9.c` passes 252 methods on to mtld3d |
| Sound | Miles plays into a DirectSound mixer, which plays through the Mac's audio (`port/coreaudio.c`) |
| Text | `port/gdi.m` draws with the Mac's text system |
| XML files | `port/xml.c`, over libxml2 |

The game's files in `original/` are never written. Settings and other changes go to `work/port/user/`.

## Bugs found on the way

- **In the original game:** when a texture that holds letters is completely full, the game draws one letter too many and it falls off the edge. At 3456x2234 that garbled the "w" in "Start New Game". `tools/patch_game.py` fixes it in the copy we translate.
- **In the translation:** one function of the game and the inner loops of Miles' sound mixer were missed, because only pointers lead to them. Two very large `switch` tables in D3DX were cut short. All are fixed, and `tools/missed_callbacks.py` and `tools/missed_relocs.py` look for more.
- **In the Mac side:** loading XML from an empty file name failed, so opening a campaign showed "Text layout parsing error". The game does this once per run on purpose, so it now gets an empty document. That Windows does the same is my conclusion from the game's code; I found no documentation of it.

## Known gaps

- **Scenario scripts.** `port/script.c` only pretends to be the C# script server. Starting a city needs a real replacement.
- **Starting or loading a city** stops the game. It asks for a second script object (`EE4DEA71`, from `RomeScriptInterfaces.dll`), doesn't find it, shows "LaunchDotNetRegEXE" and crashes while closing.
- **Font.** The game asks for Palatino Linotype, which Macs don't have. It gets Palatino, whose line height differs, so letters may be a little smaller than on Windows.
- **Miles plug-ins.** Only the MP3 decoder is translated. 3D sound and effects plug-ins are reported as missing.
- **64 Windows functions** are not written yet: desktop menus and icons (14), data arrays passed to scripts (10), internet and certificates (16), and a few others. The game stops with a clear message if it calls one.
- **Displays.** Moving the window between displays with different scaling hasn't been tried.

## Build from scratch

1. `work/venv/bin/python tools/patch_game.py`
2. `work/venv/bin/python tools/run_lift.py work/lift/C4l.exe work/lift/functions.json work/lift/gen2`
3. `port/lift_cc.sh work/lift/gen2 work/lift/obj1 -Ithird_party/pcrecomp/runtime/win32hle` (about half a minute)
4. `port/go.sh`, which builds the rest and runs the game for 60 seconds

Libraries: `tools/lift_dll.py <dll> <name> <base>`, then `port/lift_cc.sh work/lift/dll/<name> work/lift/dll/<name>/obj`.

## Next phase: a playable game

1. Replace the C# script server, so scenarios can start.
2. Load one of the saved games and draw a city.
3. Play the same save in this version and the original, and compare.
