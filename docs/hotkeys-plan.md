# Plan: a full, optional hotkey map

Proposed 14 December 2026. Your decisions of the same day are in "Decisions" at the end. Each step still needs your go-ahead. Step 0, the research, was done the same day: its results are in "Step 0 results", and its only code is a trace that changes nothing (`TRACE=hotkeys`, `port/hotkeys.c`). Step 1 was done on 15 December: the map in `CaesarIV.ini` now rewrites the game's own key table ("Step 1 results"). Step 2 the same day: keys that press the game's own controls (the speed buttons), and Q, E, R and F to turn and tilt the view ("Step 2 results"). Step 3 the same day: keys for the build tools, the build menus and every building, all unbound by default ("Step 3 results"). Step 4 on 17 December: keys for the overlays, the advisors, the game's screens and saving ("Step 4 results"). Step 5 the same day: the Keys pane, and the Settings window in toolbar panes ("Step 5 results"). Step 6 on 19 December: the Game menu ("Step 6 results"). Step 7 the same day: the Trackpad pane ("Step 7 results").

Sources: **(C)** read from the game's data or the translated code, **(P)** from the port's own code, **(E)** estimated.

## In short

- **The game already has a hotkey system, and it is data.** `Data/db/dbuihotkey.dat` holds 142 bindings. Each binding ties a key, up to three modifier keys and a screen to one of 52 named actions that the game's code knows (C). About 30 of those actions matter to a player in the city. The game has no keys for buildings, build menus, overlays, advisors other than the chief, the Slow, Normal and Fast buttons, turning or tilting.
- **Some of the game's own keys aren't on a MacBook keyboard.** The only speed keys are keypad minus and plus. Pause, Print Screen and keypad Enter are missing too. Home, Page Up, Delete and the F keys need fn. You play on the MacBook without a mouse or keyboard, so the defaults must work there.
- **Proposed design: one list of actions in the port, each done one of four ways:**
  1. **The game's own hotkey table, rewritten from your map**, for the 52 actions the game knows. The game keeps doing what it does today: a key's meaning on each screen, keys held down, and keys left alone while you type.
  2. **Pressing the game's own control.** The port finds the button in the game's live interface by its number and calls what a click on it calls. This covers build menus and buildings, overlays, advisors and reports, the speed buttons, the turn arrows and undo. It works at any game size, doesn't move the pointer, and the game sees a real press: sounds, highlights and tutorials all follow.
  3. **Calling the game's camera functions**, as the trackpad already does, for turning and tilting by key.
  4. **The port's own actions**: full screen, and trackpad controls on and off.
- **The map is kept in the game's settings file, `CaesarIV.ini`**, through the game's own settings store, as full screen and the game's size are. Only your changes are stored. The game's code reads keys only from its table, so the port builds that table from the ini's entries. Command chords belong to the menu bar.
- **Mapping is done only in the Mac's own interface.** The game has no screen for keys: its settings have Video, Audio and Interface tabs, none about keys (C). The game's own menus and look stay as they are.
- **The Settings window gets a Keys pane**: a searchable list of every action, two keys each. You record a key by typing it, and can clear or reset one action or all of them. A Trackpad pane chooses what each gesture does.
- **A Game menu in the menu bar** holds the most used actions (pause, the speeds, saving, loading, undo). It shows their keys, and Command shortcuts such as Command-S can be set for them.
- **Order**: research first, then the list of actions with the game's own keys rewritten from the defaults. Neither changes how the game behaves. Then speed and camera, building, the rest, the Settings panes, the Game menu, and play by hand. About two to three weeks of work (E).

## 1. Keys the game already has

### The table (C)

`dbuihotkey.dat` is read by the game at start. Each binding holds:

- a screen, by the game's form number: 11 is the city (`C4 Main Game Form`), 7 the empire map, 40 the scenario editor;
- a key, as a DirectInput key code;
- up to three modifier slots. 0x7FFF means none. 0xE0 is either Control, 0xE1 either Shift, 0xE2 either Alt (Option): Control-S is QuickSave and Shift-Delete kills the selected units;
- a "held" flag for actions that last while the key is down (scrolling, zooming);
- the action's name. `sub_00846AA0` turns each name into the object that does it (for example `EEUIEMGPauseGame`, `TGameSpeedHotkey`, `TResetCamera`). Its list has 52 names.

In the city:

| Key | The game's action | What it does |
|---|---|---|
| W A S D, arrows (held) | ScrollUp, ScrollLeft, ScrollDown, ScrollRight | Moves the map |
| `[` `]` (held) | ZoomOut, ZoomIn | Zooms |
| Home | ReturnToHome | Puts the camera back to its starting view (`TResetCamera`) |
| P, Pause | PauseGame | Pauses or resumes |
| Keypad − and + | DecreaseSpeed, IncreaseSpeed | A slower or faster speed |
| Space | ToggleOverlay | The last overlay on or off (`TToggleLastOverlayState`) |
| U | ToggleMainGameUI | Hides or shows the main panels |
| I | DisplayScenIntro | The scenario's briefing |
| L, Page Up | ShowPreviousMessages | The message log |
| Esc | CloseWindow | Cancels the build tool or closes a panel (`EEUIEMGCancelUpdateState`) |
| F3, F4 | DisplayEmpireLevel, DisplayAdvisorChief | The empire map; the chief advisor |
| F10, Control-S | QuickSave | Quick save |
| F12, Control-F12 | QuickLoad, AutoLoad | Loads the quick save or the last autosave |
| F9, Print Screen | TakeSnapshot | A picture; with Shift without the interface, with Control of the city |
| Control-F, Control-H | SelectNextInFamily, SelectHome | The next building of the same kind; the home of the selected walker |
| `,` and `.` | FollowUnitWatchZoom, FollowUnitNoWatchNoZoom | Follows the selected walker, with or without zooming in |
| Control (held) | UnconstrainDrag | While dragging; by its name, frees the shape of a drag |
| `` ` `` (held) | EnableMouseMovement | While held, the mouse turns the camera: on press the pointer stops moving the map, while held the camera turns, on release the pointer is freed |
| Return, keypad Enter | DisplayChat | Chat, in online games |
| Delete, Shift-Delete | KillAllUnits, KillAllSelectedUnits | Removes all soldiers, or the selected ones, at once, without asking (step 0) |

On the empire map, Esc opens the options, F2 goes back to the city and F4 opens the chief advisor. The scenario editor has its own Esc, zoom, scroll, Home, save, load and Control keys. F9 and Print Screen take a picture on every screen.

### Known to the game but bound to no key (C)

- **AdminReport, PeopleReport, ResourcesReport** (`TReportButton`): AdminReport switches the selected building's panel to its admin page, its workers (step 1); the other two are likely its other pages. They are ready for keys with no new code beyond the table.
- **TogglePerspective** (`EEUIEMGTogglePerspective`) does nothing: its action returns at once (step 0). Not offered.
- **ToggleUI** (`TToggleUIRender`) calls one function, by its name the interface's drawing on or off. U (ToggleMainGameUI) already hides the panels. Not offered until tried.
- **FollowUnitNoWatchZoom**: the fourth way of following a walker.
- Nine developer views and counters (`ToggleDevMipmapView` and others). Not offered.

### Keys outside the table (C, checked in step 0)

The city's screen adds its own bindings in its code, on two layers:

- **On with the table's own keys: the soldiers' groups, on the digits 1 to 0.** A digit selects its group, Shift-digit adds the selection to it, Control-digit makes it, and Option-digit selects it in a second way. So the digits aren't free. They share layer 0 with the table (step 1).
- **On only with a setting no screen shows:** S sound on or off, F7 and F8 with or without Shift for the volumes (held), T and Shift-T the terrain's labels, and `` ` `` to turn the camera. They come on when `CaesarIV.ini`'s `Starting Keyboard Layout` is 1 or 2. It is 0 as shipped, and in your file.

Text fields (a save's name, the governor's name, chat) take letters through Windows' character messages, not through the table. While one has the focus, no binding fires (step 0).

### No screen for keys in the game (C)

- The game's settings have three tabs. Video and Audio are what they say. Interface holds the mouse and camera options: left- or right-handed, invert pitch and yaw, mouse sensitivity, edge-scroll speed, camera type and edge behaviour, allow zoom, and the message options. None of the three shows or changes a key.
- The in-game options menu has return to game, save, load, briefing, previous messages, settings, restart and exit. No keys either.
- The game's text has a full list of key names, and the game asks DirectInput what each key is called, but no form or control uses them. A screen for keys was perhaps planned and never shipped. The keys can only be changed by editing `dbuihotkey.dat`.
- A few tooltips name keys: the editor's brush sizes ("Hotkey 1" to "Hotkey 8"), and "Game Options (F10)", which is out of date, since F10 is quick save in the table. They stay as they are (see "Decisions"), so after a remap they may name the old key.

### On a MacBook keyboard

| The game's key | On a MacBook |
|---|---|
| Keypad − and +, the only speed keys | Missing |
| Pause | Missing; P does the same |
| Print Screen, keypad Enter | Missing; F9 and Return do the same |
| Home, Page Up, Delete | fn-Left, fn-Up, fn-Backspace |
| F2 to F12 | Need fn, unless the Mac is set to use them as F keys; without fn they set brightness and sound |
| Right Control | Missing; the left Control does the same |

### How keys reach the game today (P)

The pump in `port/main.m` turns each Mac key into a Windows key message and DirectInput key state (`hle_input_key`), by its position on a US keyboard. The game's hotkeys read DirectInput's key codes. Command chords go to the menu bar. Control, Shift and Option become Windows' Control, Shift and Alt. In the Settings window, keys belong to that window.

## 2. Every action to be mappable

Route: **T** the game's table, **P** pressing the game's control, **C** the game's camera functions, **O** the port's own.

| Group | Actions | Route |
|---|---|---|
| Game speed | Pause (on and off), Slow, Normal, Fast; slower, faster | P for the speed buttons (`TGameSpeedRadioButton`); T for pause, slower and faster |
| Camera | Scroll four ways, zoom in and out (held); turn left and right, tilt up and down (held); back to the start view; follow a walker (three ways); perspective | T for scrolling, zooming, start view, following, perspective; C for turning and tilting; P also offers the turn arrows' own step (`TRotateArrowLeftButton`, `TRotateArrowRightButton`) |
| Build tools | Roads, clear land, the three kinds of houses | P |
| Build menus | The 11 buttons that open a panel: markets and storage, goods, farms and raw materials, entertainment, health, government, water, beautification, education, military, religion | P |
| Buildings | Each building in those panels, about 90 (C) | P: its menu's button, then the building's |
| Overlays | The overlay menu; the last overlay on and off; Normal, Water, Risks, Entertainment, Education, Health, Religion, Revenue, Desirability, Law; and the entries inside each | P, and T for the last overlay |
| Advisors and reports | The three reports; the chief advisor; each other advisor: ratings, labour, imperial, entertainment, education, health, religion, population, legion, finance, trade | T for the reports and the chief; P for the others |
| Panels and windows | Options, briefing, message log, empire map, city, hide panels, hide the interface, chat, help | T, and P for help |
| Saving | Quick save, quick load, the last autosave; Save… and Load… | T, and P for the options menu's Save and Load |
| Selection and soldiers | Next of a kind, the home of the selected walker, soldiers' groups, killing units | T, and the code's own keys for groups (step 0) |
| Editing | Undo (`TUndoButton`) | P |
| Pictures | A picture, without the interface, of the city | T. The Mac's own Command-Shift-3 works anyway |
| Mac window | Full screen (also Control-Command-F), trackpad controls on and off | O |

**Names and lists come from the game.** The Keys pane shows each action by the game's own text, in the game's language: a control's tooltip, for example the Water overlay's. The buildings, the overlay entries and the advisors are read from the game's control table (`dbuicontrols.dat`) when the game starts. So our code holds no list of the game's buildings, and buildings locked in a scenario can show as such.

**The scenario editor** keeps the keys it has in the table, which become remappable for free through route T. It gets no new actions.

## 3. How a key reaches an action

### Where keys are caught

In the pump, before the game sees them:

1. **A Command chord** goes to the menu bar, as today. A Game menu item with a Command shortcut queues its action just as a key would.
2. **A key bound to a P, C or O action** on the screen in front is not passed to the game (since step 2, on the city's screen; since step 4 on any screen). The action is queued and runs at the city's next input step, on the game's thread; with another screen in front, from the pump (step 4). That step is the hook `port/trackpad.c` already has on `EEUIFMainGame`'s input read, where the trackpad moves the camera. A held action runs every frame until the key comes up.
3. **Everything else** passes to the game as today, where the rewritten table decides.

While a text field has the focus, nothing is caught: every key goes to the game as typed.

### The routes weighed

**T: the game's own table, rewritten.**
- **How:** after the game loads the table, the port replaces the bindings in memory with yours. It does so again on every change in the Settings window. Mac key codes become DirectInput codes; Control, Shift and Option become 0xE0, 0xE1 and 0xE2. Step 0 found the game's own setters for a live binding's key and modifiers, and its function that adds a binding to a screen.
- **Fallback, if the bindings in memory prove hard to replace:** the port writes its own `dbuihotkey.dat` into the save folder. The game reads it in place of its own, since the save folder lies over the game's folder and reads look there first (P). A change then waits for the next start.
- **Risk: low**, once the bindings' layout in memory is known. A wrong layout means wrong keys or a crash at a key press. It is guarded the way `trackpad.c` is: if the game isn't the version we know, the port keeps the game's own table and logs it.
- **Gains:** each key's meaning on each screen, held keys and typing all work as the game does them.
- **Test:** `INPUT="... key 80"` presses P. The log names the binding the game found. After a remap, the old key does nothing and the new one works.

**P: pressing the game's control.**
- **How:** the port finds the live control by its form and number, from the game's control table. It checks the control is shown and enabled. Then it calls the function a mouse click on it calls, which runs the control's events from `dbuicontrolevents.dat`. For a building, the port presses its menu's button, then the building's button a frame later.
- **Risk: medium.** Step 0 found the press: the same steps a mouse release runs on any button, radio button or check box, which the game itself uses to press a radio button from its code. Pressing a button that isn't shown might confuse the game, so the port presses only what a player could click: shown, enabled, with its panel open. Locked buildings stay locked.
- **Gains:** everything a click does happens: the sound, the highlight, the cost shown, the menu's own state, and tutorials that wait for a click. No coordinates are used, so every game size and full screen work. The pointer stays where it is, so a building's outline appears under the pointer, not at the button.
- **Test:** the key and a scripted click on the same button must give the same log line and the same picture. For example, at 1280 × 800, the Slow key against `INPUT="... click 1124 777"`.

**P′: clicking the control's place on the screen. Kept as a fallback, not proposed.**
- **How:** post a click at the centre of the control's live rectangle, then move the pointer back.
- **Risk: medium to high.** If the control isn't there (its panel is closed or covered, or the panels are hidden with U), the click lands on the map, where it may place, demolish or select. Avoiding that needs the same checks as P, so P′ saves only the one function. The building's outline jumps to the button for a frame, and a held key can't be a click.
- **Use:** only for a kind of control where P's function can't be found.

**C: calling the game's own function.**
- **How:** as `trackpad.c` does, through the camera controller's move and turn and the zoom steps. While the key is held, each frame turns or tilts by a rate per second.
- **Risk: low for the camera**, since it is already in use and checked. **High as a general route**, so it is proposed only for the camera. Each other action would need its own function, its arguments, and the interface's bookkeeping done by hand: a building chosen without its button leaves the menu and its highlight out of step. Tutorials wouldn't see it either.
- **Test:** the log shows the camera before and after. Holding the key for one second turns by the set rate, and tilting stops at the game's steepest and flattest view.

**O: the port's own.** Full screen goes through the same function as the menu and the Settings window's checkbox, so its existing test path (`full`) applies.

### New scripted input for tests (`port/main.m`)

- `key <vk> [control] [shift] [option]`: a key with modifiers (step 1).
- `hold <vk>` and `release <vk>`: a held key, for the camera (step 1).
- `do <action>`: runs an action through the dispatcher, as a key bound to it would (step 2).
- `bind <action> = <keys>`: changes the test's map through the same code the Keys pane uses (step 1).
- `keys`: a picture of the Keys pane, like `settings` (step 5).
- `TRACE=hotkeys`: logs each key, the action found, its route, and what changed: the game speed, the screen in front, the build tool and building type, the open panel, the overlay, the camera. Since step 1 it logs the bindings that fire, the screen in front, the controls pressed, and the game speed and pause; since step 2 also the keys the port catches, the controls it presses, and the degrees each held turn or tilt moved the view; since step 3 the build tool, building type and open panel, a building's state when pressed, and a press that changed neither the tool nor the panel; since step 4 the overlay by its name, and a press that changed nothing it follows.

Tests set `PORT_USER` and `FPS=60`, as other scripted runs do. Each test then has its own `CaesarIV.ini`, so your map, saves and window size are never touched.

## 4. Storage and defaults

### Where the map is kept

**Decided: in the game's settings file, `CaesarIV.ini`**, through the game's own settings store, the way full screen and the game's size are kept today (`port/screen.m`).

- **The game itself never reads keys from that file**: its code reads them only from `dbuihotkey.dat`. So the port reads the map from the store when the game loads its table, and builds the game's table from it (route T). For the actions the game doesn't know (routes P, C and O), the port alone reads it.
- **One entry per action you changed**, in the file's own "name, tab, value" form, readable by hand. For example `Mac Key PauseGame` with `P, Pause`, or `Mac Key QuickSave` with `Control-S`. An action you cleared has an empty value. One you never touched has no entry and follows the defaults, including new defaults in later versions of the port. Actions the game knows use its name (`Editor QuickSave` where a screen has other keys for it); the others use their form and control number (`11/402`), or the port's own name. The keys' spelling is in "Step 1 results".
- **`Mac Keys`** with 0 turns the whole map off: the game's own table as shipped, and nothing caught by the port. `HOTKEYS=0` or `1` overrules it, as `TRACKPAD` does.
- **Keys are kept by position**, named as on a US keyboard, which is how the port sends keys to the game today. So W A S D stay together on any keyboard layout. The pane shows the letter of the layout in use.
- **The Trackpad pane's choices** are part of the map, kept the same way. The port's other options (trackpad controls on or off, 30 frames on battery, resting, the thinking rate) stay in NSUserDefaults, where they are now.
- **Written through the store, never into the file directly.** The game writes the whole file from its store whenever it saves its settings, so a direct edit would be undone. A change in the Settings window goes into the store, which writes the file, and the port rebuilds the game's table at once.

**Why the ini:** one place for the game's settings and its keys; it travels with the save folder, and with a player's folder when the installer comes; tests get their own with `PORT_USER`, so they never touch your map; and it is a text file you can read.

**Checked in step 0 (item 5):** the game keeps entries it doesn't know when it writes the file, its "Reset Defaults" leaves them alone, and the port can read a text value under a new name through the store. So the fallback, a file of the port's own beside it, isn't needed. Details in "Step 0 results".

Export and import of a map as a file would be easy to add later. It isn't proposed now.

### Defaults (decided: the small set)

- **All the game's own keys stay**, so habits from Windows still work.
- **Second keys that a MacBook has**, for the game's keys it lacks: slower `-`, faster `=`.
- **A small set for the most used new actions**, on keys the game leaves free in the city: B C E F G H J K M N O Q R T V X Y Z, `-` `=` `;` `'` `/` `\`. The digits are taken by the soldiers' groups (step 0). Building has no default keys (decision 8).

| Action | Proposed key |
|---|---|
| Slow, Normal, Fast | Unbound (decision 7): the digits are taken, `-` and `=` step through the speeds, and the Game menu has all three. Each can still be given a key |
| Turn left, right (held) | Q, E |
| Tilt up, down (held) | R, F |
| Roads, clear land, undo, the build menus, the buildings | Unbound (decision 8). Each can be given a key |
| Overlay menu | O (decision 9) |

Every other action starts unbound.

**One exception to keeping the game's keys:** Delete (KillAllUnits) and Shift-Delete (KillAllSelectedUnits) start unbound, since step 0 found they remove soldiers without asking. Delete is fn-Backspace on the MacBook, easy to hit by mistake. Both stay mappable.

**The Game menu's Command shortcuts (proposed):** Command-S quick save, Command-Shift-S Save…, Command-O Load…, Command-Z undo. Pause and the speeds get no Command shortcut by default; the menu shows their keys from the map.

### Conflicts with the Mac

- **Command chords are only for the Game menu's items.** The Keys pane offers them there and nowhere else. Those that the Mac or the port's other menus use are refused, and recording one says so: Command-comma, Command-Q, Command-H, Command-Option-H, Command-M, Command-Tab, Command-Space, Command-`` ` ``, Command-Shift-3, -4 and -5, and Control-Command-F for full screen.
- **The system takes some keys before the game sees them**: Control with the arrows (Spaces and Mission Control), Control-Space (input sources), the F keys without fn (brightness and sound), fn or the globe key alone, Command-Tab and Command-Space. The recorder never receives these; a note in the pane names them.
- **Option** is free with keys. With the trackpad it is the tilt key (sliding with Option) and turns a click into a right-click. Both stay unless changed in the Trackpad pane.
- **A modifier alone** can be a held key, as Control is for UnconstrainDrag. The recorder takes one when it is pressed and released with nothing else.
- **Two actions on one key on the same screen aren't allowed.** Recording asks whether to take the key from the other action, which then shows as unbound, or to cancel. The same key on different screens is fine: Esc closes a panel in the city and opens the options on the empire map.

## 5. Remapping in the Settings window (Command-comma), and the Game menu

All mapping is done in the Mac's own interface: this window and the menu bar. Nothing is added to the game's screens.

**Layout (decided):** toolbar panes, as Mac apps have them: **General** (today's options), **Keys** and **Trackpad**. The Settings window's code moves out of `main.m` into `port/settings.m`, since `main.m` keeps growing.

**The Keys pane:**

- A checkbox, "Use hotkeys" (`Mac Keys` in the ini). Unchecked, the game's own keys work as shipped, nothing else.
- A search field. It matches an action's name or a key ("F" finds Tilt down; "Water" finds the overlay and the buildings).
- A list grouped as in section 2, with the build menus opening to their buildings. Its columns are the action, a first key and a second key. The game's table has two keys for many actions (W and Up, P and Pause), so two seems the right number.
- Clicking a key's cell records: it says "Type a key", and the next key, with its modifiers, is taken. Esc cancels. A small × in the cell clears it.
- Changed rows are marked. Right-clicking a row offers "Reset to Default" and "Clear". **"Restore Defaults"** at the bottom resets all, after asking. *Step 5: an entry can't be removed from the game's store, so these write `Default`, read as no entry.*
- Locked buildings show greyed with "locked in this scenario", and stay mappable.
- Changes take effect at once, without a restart.

**The Trackpad pane** (route O; today's behaviour is the default):

| Gesture | Choices | Default |
|---|---|---|
| Slide with two fingers | Move the map; turn and tilt; off | Move the map |
| Slide with a key held | The key: Option, Control or Shift. Does: turn and tilt; move the map | Option, turn and tilt |
| Pinch | Zoom; off | Zoom |
| Twist | Turn; off | Turn |
| Click and drag with a key held | Acts as dragging with the right button (turn and tilt); the key, or off | Option |
| Double-tap with two fingers (smart zoom) | Any action from the list; nothing | Nothing |
| Force click | Any action from the list; nothing | Nothing |

- **Speeds:** sliders for turning and tilting (0.4 degrees a point today) and for zooming.
- **Directions:** either the game's own "Invert Mouse Pitch" and "Invert Mouse Yaw", as today, or reversed for the trackpad alone. This settles "speeds and directions, the key for tilting", still open in step 6 of "What is left" in `playable-results.md`.
- A slide that starts on a list or panel still scrolls it.
- Smart zoom arrives only when the Mac's "Smart zoom" trackpad setting is on. Force click needs a Force Touch trackpad, and the Mac may use it for Look Up. Swipes with three or four fingers belong to the Mac (Spaces, Mission Control) and aren't offered.

**The Game menu** (decided), in the menu bar between the app's menu and View:

- **Pause** (its title says Resume while paused); **Slow**, **Normal**, **Fast**, with a tick on the speed in use;
- **Quick Save**, **Quick Load**, **Save…**, **Load…**;
- **Undo**.

Each item runs its action from the list, the same way its key does. It shows the action's first key from the map, so the menu always tells you the keys. Only Command shortcuts are handled by the menu itself; other keys still go through the dispatcher, so typing in the Settings window never sets off a menu item. Items that can't act just now (outside the city, or with a dialog open) are greyed out.

## 6. Order and checks

Every step ends with its check run and a commit. As before, each step starts only once you agree to it.

**Step 0. Research, reading only (1 to 2 days, E). Done 14 December 2026; see "Step 0 results".** To be found and written down as named addresses, the way `trackpad.c` names its own:

1. **The bindings in memory:** where the game keeps them after loading, their layout, and whether it reads the file only once. Also how a key press finds a binding (screen, modifiers, held keys), and whether bindings are skipped while a text field has the focus.
2. **The keys outside the table:** the soldiers' groups, and what TogglePerspective, ToggleUI, EnableMouseMovement and KillAllUnits do.
3. **Pressing a control:** how a click finds its form and control, and what it calls on a button, a radio button (the speed buttons) and a check box. Also how to find a live control from its form and number, and whether it is shown and enabled.
4. **The state that the dispatcher and the checks read:** the screen in front, an open dialog (`trackpad.c` reads one already), a text field with the focus, the game speed, the build tool and its building type, the open build panel, the overlay shown.
5. **The settings store, for the map:** whether the game keeps entries it doesn't know when it writes `CaesarIV.ini`, and what its "Restore Defaults" does to them. Also how to add a new name to the store and get and set a text value.

*Check:* a `TRACE=hotkeys` that only logs. Each press of one of the game's keys names the binding the game found. Each click names the form and control under it, and what a press would be called with. Run in a test city, the game's keys pressed one by one and one button of each kind clicked. Behaviour doesn't change: the run's pictures match those of a run without the trace. For item 5, a test run (`PORT_USER`) sets a `Mac Key` entry through the store, changes a setting in the game's own Settings screen and presses its "Restore Defaults". The test's `CaesarIV.ini` shows what became of the entry.

**Step 1. The action list and the dispatcher, no new keys (1 to 2 days). Done 15 December 2026; see "Step 1 results". The dispatcher moved to step 2, which has the first actions it needs.** `port/hotkeys.c` holds:

- the list of actions: route T actions written in the code, route P actions built from the game's control table at start;
- the map, from the defaults and the `Mac Key` entries in the game's settings store;
- the game's table, rewritten from the map;
- the new scripted input.

*Check:* with the defaults, every game key does what it did, and the step 0 run gives the same log and pictures. With a test's `CaesarIV.ini` moving Pause from P to K, P does nothing and K pauses. With `Mac Keys` at 0, the game's table is untouched.

**Step 2. Speed and camera (1 day). Done 15 December 2026; see "Step 2 results".** Slow, Normal, Fast and Pause by pressing the buttons; turning and tilting held, through the camera functions; the `-` and `=` second keys.

*Check:* each speed key gives the same log line and the same picture of the speed buttons as a click on them. The game speed reads 25, 100 or 300 (the settings file's values), or 0 when paused. Checked at 1280 × 800 and at a second size. Holding Q for a second turns by the set rate. Tilting stops at the game's limits. Both work while the game is paused.

**Step 3. Building (2 to 3 days). Done 15 December 2026; see "Step 3 results".** The 16 build buttons and each building.

*Check:* a coverage run in a test city presses every build key in turn, with Esc between them. The log shows the build tool and building type each time, and names any key that did nothing. Locked buildings log "locked" and change nothing. A picture shows the building's outline under the pointer. Placing with a click after the key works and costs the same as through the menu.

**Step 4. Overlays, advisors, reports, panels and saving (2 days). Done 17 December 2026; see "Step 4 results".**

*Check:* the same coverage run for these. The log shows the overlay, form or panel in front after each key, and Esc closes it as after a click. Quick save writes a save in the test's folder.

**Step 5. The Keys pane, and the Settings window's move into panes (2 to 3 days). Done 17 December 2026; see "Step 5 results".**

*Check:*
- Pictures of each pane (`keys`).
- `bind` through the recorder's code: a remapped key works at once, without a restart. A conflict asks, and a Command chord is refused.
- "Restore Defaults" brings back the defaults and removes every `Mac Key` entry.
- The map survives a restart and a save of the game's own settings.
- Your own `CaesarIV.ini` is the same before and after the test runs.

**Step 6. The Game menu (1 day). Done 19 December 2026; see "Step 6 results".**

*Check:* each item does what its key does, with the same log line. The menu shows the keys from the map and follows a remap at once. The tick follows the speed, whether changed by key, menu or click. Command-S quick saves into the test's folder. Items are greyed out on the empire map and with a dialog open. Typing a letter in the Settings window's search field sets off nothing.

**Step 7. The Trackpad pane (1 day). Done 19 December 2026; see "Step 7 results".**

*Check:* scripted slides, pinches and twists under each choice. Smart zoom and force click are scripted the way `slide` is, since AppKit can't make gesture events. Then a check by hand on the MacBook.

**Step 8. By hand.** You play a session with only the MacBook's keyboard and trackpad. The actions you missed or found clumsy decide the final defaults.

**In all: about 11 to 14 working days (E).** Steps 2 to 4 depended on step 0's answer for route P. It found the press, so they don't need P′.

## Step 0 results (14 December 2026)

Read from the translated code (C) and seen in test runs (R). The addresses are the game's own. `port/hotkeys.c` names the ones the trace uses, as `trackpad.c` names its own. "Likely" marks what step 2, 3 or 4 must still see in a run before relying on it.

### 1. The bindings in memory, and how a key finds one

- **Read once, at start** (C). `0x847F70` opens `db\dbuihotkey.dat` and `0x847DE0` reads it. For each binding, `0x846AA0` makes the action's objects from its name, and `UIForm::AddHotKey` (`0x5827F0`) adds it to its screen's form. The file isn't read again.
- **A binding is a `UIHotKey`** (C), 0x38 bytes, its function table at `0x99DE5C`:
  - +8: the key, as the keyboard's key object. The keyboard (`ISKeyboard` at `[0xB96F10]`) keeps one for each DirectInput code, in the array at +0x10.
  - +0xC, +0x10, +0x14: up to three modifier keys. +0x2C: the modifiers as a mask (1 Shift, 2 Control, 4 Alt).
  - Four actions: +0x1C on press, +0x24 while held, +0x20 on release, and +0x18 on the key object's own fourth test. The soldiers' digits use that fourth one for a second way of selecting.
  - +0x34: on or off.
  - Setters for a live binding: the key `0x5AB200`, a modifier `0x5AAEE0`, the actions `0x5AAE20`, `0x5AAEA0`, `0x5AAE60` and `0x5AADE0`.
- **Kept per screen and layer** (C). A form holds a list of layers at +0x18, each a sorted list of bindings (`0x582670`). `0x57DBF0` turns a whole layer on or off.
- **How a key finds one** (C). On a key, the front form's input step (`0x581630`, slot 12 of its table) first asks its focused control (form+0xFC) whether it takes keys. If it does, as a text field does, no binding fires and the key goes to that control. Otherwise it walks the layers from the top, calling each binding's check (`0x5AAF40`), and stops at the first that fires.
- **Modifiers must match exactly** (C). A binding fires only when the keyboard's current mask (keyboard+0x1C) equals its own. So P doesn't fire with Shift held, and Shift-P can be a binding of its own.

### 2. The keys outside the table

- **The city's own bindings** (C, R) are added by its form's constructor (`0x72A180`), after the table is loaded:
  - On layer 0: the soldiers' groups on 1 to 0 (`EEUIEHKSelectGroup`, `EEUIEHKAddSelectionToGroup` with Shift, `EEUIEHKCreateGroup` with Control, and `EEUIEHKSelectGroup` again with Option).
  - On layer 1: S (`EEUIEMGToggleSound`), F7 and F8 with or without Shift (`EEUIEVolume`, held), T and Shift-T (`EEUIEMGToggleTerrainLabels`), and `` ` `` (turning the camera, as the table's EnableMouseMovement does).
  - `0x729BF0` chooses the layers from `Starting Keyboard Layout` in `CaesarIV.ini` (read into `0xD1D330`): 0 turns layer 0 on and layer 1 off, 1 the reverse, 2 both. It is 0 as shipped and in your file.
- **TogglePerspective** does nothing: its action (`0x7D1B40`) returns at once (C).
- **ToggleUI** (`TToggleUIRender`) calls `0x725690`; not tried, so not offered yet (C).
- **EnableMouseMovement**, the table's `` ` ``: on press `EEUIEDisableMouseMove`, while held `EEUIERotateCamera`, on release `EEUIEEnableMouseMove` (R). So while it is held, the mouse turns the camera.
- **KillAllUnits and KillAllSelectedUnits** are both made from `EEUIEMGKillUnits`. Its action (`0x7D27B0`) goes over the units and removes each through the unit's own function, then settles the city's accounts. It opens no question (C; not tried in play). So Delete and Shift-Delete start unbound (decision 4).

### 3. Pressing a control (C)

- **The front form** is the last in the interface manager's list (`[0xD1B334]`, the list at +0x40 to +0x44). The city's form is at manager+0xC8; a form's number is at form+0x16C.
- **A control by its name.** A control's name in `dbuicontrols.dat` (its ProgrammerCode, lowercased, UTF-16) hashes with FNV-1 to the key `0x591CD0` turns into the form's own number for it. `0x57E950` (form, number) returns the live control, or 0.
  - Each record of `dbuicontrols.dat` is 0x210 bytes, followed by seven strings.
  - The record holds the control's key across all forms at +0x14C (kept at control+0x58), its form at +0x150, its panel group at +0x154, its type at +0x15C and its number in its form at +0x160 (kept at control+0x4C).
- **What a click runs.** A left press on a button (`0x5989A0`) takes the mouse: the form keeps the button at +0x100. The release (`0x5989E0`) does three things in turn:
  - records the use for the scenario scripts (`0x58F120`);
  - if the pointer is still on the button, calls its slot 57 (+0xE4), which a radio button and a check box each have their own of;
  - queues the button's click event (`0x58D0F0`, event 1008). The queue runs later, from `0x589640`.
- **Route P's press**, with no pointer and no coordinates:
  1. Check the control is shown and enabled.
  2. Call its slot 57.
  3. Record the use (`0x58F120`).
  4. Queue event 1008.

  The game itself presses a radio button from its code this way (`0x4C0E00`: slot 60, then event 1008).
- **The speed buttons** are controls 400 (pause), 402 (Slow), 401 (Normal) and 403 (Fast) of form 11. Their click event, "Toggle Game Speed" with −1, 0, 1 or 2, runs `0x7C9C30`, which sets the speed through `0x7C9AF0`.

### 4. The state the dispatcher and checks read

- **A dialog in front**: the front form isn't the city's (C).
- **form+0x100 is the control holding the mouse** since a left press on it, not an open dialog (C, R). `port/trackpad.c` calls it `FORM_DIALOG`, which is wrong; a follow-up, not changed here.
- **Typing**: the form's focused control (+0xFC) is a text field, `UIEditBox` (likely).
- **Speed**: the city's form+0x214 holds 0 Slow, 1 Normal, 2 Fast. Paused is the byte at `[[[0xD1B344]+0x34]+0x15C]+0x11C` (C; seen in step 1's runs, R).
- **Build tool**: the manager+0x100 holds the current tool. For a building, the building's type is at tool+0x4C, the same value as its button's +0x1E8 (likely). Roads and other dragged tools keep it elsewhere; step 3 finds where. *Step 3: the tool and the type are as said here (R). Roads and the other dragged tools are told apart by the tool's class, not a type.*
- **Open panel**: `0xD1B248` holds the open build panel, the overlay sub-panel and the overlay menu (likely). *Step 3: its first word is the open build panel, 0 when none is (R).*
- **Overlay**: the object at `[[0xD23B84]]` holds the current overlay's name hash, the previous one, and whether it is shown (likely). *Step 4: at +0, +4 and +8 (a byte). The hash is FNV-1 of the overlay's name in lower case, as the overlay buttons' events name it ("Water"); with no overlay it is the empty name's (R).*

### 5. The settings store (C, R)

- **Unknown entries are kept.** A test's `CaesarIV.ini` got `Mac Key PauseGame` = `P, Pause` and `Mac Keys` = `1`. Both stayed through two saves by the game:
  - the port's own save of a new game size through the store;
  - a normal quit after the game's own Settings screen, "Reset Defaults", its question answered Yes, and OK.

  The game writes the file sorted by name, with a tab between name and value.
- **"Reset Defaults" leaves them alone.** It asks "Are you sure you want to restore these settings to their default values?", then resets what that screen shows.
- **Text values under new names.**
  - The store (`0x4988C0`) keeps every value as text. `0x562EE0` (name, &text) gets one and `0x5631F0` (name, &text) sets one. The number functions the port uses today wrap these.
  - A name is a text object, made by `0x401520` from a wide string and the game's text manager (`0x557000`). The game makes its own names, such as `Starting Keyboard Layout`, this way.
  - The trace reads `Mac Keys` and `Mac Key PauseGame` this way (R). Writing is the same, then a save (`0x562B60`), as the port does for the game's size; step 1 is its first use.

### The check

`TRACE=hotkeys` changes nothing; without it no hook is installed. With it, the port:

- hooks the binding check (`0x5AAF40`, through its slot in the `UIHotKey` table);
- logs each binding that fires, once per press: the key, its modifiers and mask, and the classes of its four actions;
- logs each change of the front form, and each control pressed with the mouse, with its form, number, key, name from `dbuicontrols.dat` and class;
- reads the `Mac Key` test lines through the store once, at start.

**The run** (R): the saved city Caralis (`port test.c4s`, copied into the test's own folder) at 1280 × 800.

- `SIZE=1280x800` holds the game's size. Without it, the screen the window opens on decides the size, and the clicks miss.
- The log is `work/port/hotkeys-on.log`.
- The command:

```
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=100 TRACE=hotkeys PORT_USER=work/port/user-hotkeys SHOT=3400 \
INPUT="200 key 27; 500 key 27; 900 click 640 308; 1000 click 640 239; 1060 click 324 645; 2300 click 1124 777; 2350 click 1156 777; 2400 key 80; 2460 key 80; 2520 key 107; 2580 key 109; 2640 key 49; 2700 key 192; 2760 key 32; 2820 key 32; 2880 key 85; 2940 key 85; 3000 key 84; 3060 key 119; 3120 key 83; 3180 key 80" port/run.sh
```

| Input | What the trace logged |
|---|---|
| At start | `Starting Keyboard Layout` 0; `Mac Keys` = `1`, `Mac Key PauseGame` = `P, Pause`, read through the store |
| Load Saved Game, the save, Load | form 12, control 4 "MM Button2 Load Saved Game…" (`UIButton`); form 13, "SP_Load3 File List Box" (`UIFileListBox`), then "SP_Load5 Load Button"; then form 11, the city, in front |
| Clicks on Slow and Normal | form 11, control 402 "Play speed slow button" and 401 "Play speed normal button" (`UIRadioButton`) |
| P, three times | press: `EEUIEMGPauseGame` |
| Keypad + and − | press: `TGameSpeedHotkey` |
| 1 | press: `EEUIEHKSelectGroup`, and the fourth trigger `EEUIEHKSelectGroup` |
| `` ` `` | press `EEUIEDisableMouseMove`, held `EEUIERotateCamera`, release `EEUIEEnableMouseMove` |
| Space, twice | press: `TToggleLastOverlayState` |
| U, twice | on release: `TToggleMainGameUI` |
| T, F8 | nothing: layer 1 is off |
| S | the table's scrolling (`TScrollHotKeyPress`, `…Hold`, `…Release`), not layer 1's sound key |

**Pictures** (R):
- The traced run's picture at frame 3400 differs from an untraced run's in 3.3% of its pixels.
- Two untraced runs with the same input differ from each other in 69%: the camera stands a little apart, and a farm's stock differs. The city's simulation is paced by the clock (`port/pulses.c`), so scripted runs don't repeat to the pixel.
- So the trace stays within the runs' own variation.

### What step 0 changes for the next steps

- **Route P has its press**, so P′ isn't needed. Steps 2 to 4 keep their estimates.
- **Route T, in step 1:** the map changes the live bindings through the game's setters, and adds a second key with `AddHotKey` and the factory. The bindings the city adds in its code (the groups, layer 1) live in the same layers and can be found and changed the same way.
- **Typing:** the game's own test decides whether the player is typing, which is whether the focused control takes keys. The port asks the same before it catches a key for a P, C or O action.
- **Defaults:** the digits are taken, so section 4 proposes Slow, Normal and Fast unbound, for you to settle. Delete and Shift-Delete start unbound.
- **A follow-up outside this plan:** `port/trackpad.c` names form+0x100 `FORM_DIALOG`, but it is the control holding the mouse. Only the front form gets input, so the city's input step doesn't run under a dialog anyway. The trackpad behaves right; only the name and its comment mislead.

## Step 1 results (15 December 2026)

`port/hotkeys.c` now holds the map and rewrites the game's own key table from it, in every run, not only with the trace. Sources as above: (C) the translated code, (R) the runs.

### What it does

- **The actions come from the game's own table**, read from `dbuihotkey.dat` at start, not from a list in our code.
  - Each name the table binds is one action on every screen where it has the city's keys. TakeSnapshot is F9 and Print Screen on 30 screens: one action.
  - A screen with other keys for it gets an action of its own, named after the screen. The editor scrolls with the arrows only, and has QuickSave on F4 and AutoLoad on Shift-F4: these are `Editor ScrollUp` to `Editor AutoLoad`.
  - That makes 48 actions from the 142 bindings. Four more, known to the game but on no key, are named in the code: AdminReport, PeopleReport, ResourcesReport and FollowUnitNoWatchZoom.
- **The controls to press** (route P): every button, check box, radio button and building button in `dbuicontrols.dat`, less the game's unused ones (names starting `zzz` or `x`). That is 880, named by form and number: `11/402` is Slow. Their entries are read, but do nothing until step 2 presses controls, and the log says so. Steps 2 to 5 choose which of them the Keys pane offers, and how they are named there.
- **The defaults** are the table's own keys, except that KillAllUnits and KillAllSelectedUnits start with none (decision 4). The MacBook's second keys, `-` and `=`, come with step 2.
- **Finding the live bindings** (C, R): once the game has loaded its table, the port finds each record's binding on layer 0 of its form, by the key and modifier objects the keyboard keeps for its codes. All 142 are found.
- **A binding moved to another key** (C): its modifiers are cleared, then set again through the game's own setters (the key `0x5AB200`, a modifier `0x5AAEE0`), which count its keys again. Then the form's layer 0 and its list of all bindings are sorted with the game's own sort (`0x580840`, with the order at `0x99DE6C`), as `AddHotKey` leaves them. A binding of more keys comes first, so Control-S is met before Control alone.
- **A key fewer** (C): the binding is switched off (+0x34). The game sets that byte only when it makes a binding, and when it turns a whole layer on or off. The city's form does that once, when it is built (`0x729BF0`, called only from its constructor `0x72A180`). So a binding switched off stays off. If the map gives the key back, it is switched on again only if its layer was on.
- **A key more** (C), as the table's loader adds one: the action's four objects from the factory (`0x846AA0`, which takes the name as a narrow text, made by `0x4014A0`), then `AddHotKey` on layer 0, with the held flag of the action's other bindings.
- **Clashes**: two of the table's actions on one key on one screen are logged ("PauseGame and ZoomIn both have P on screen 11"). The game then takes whichever it meets first. The city's own keys (the digits, layer 1) aren't checked yet.
- **`Mac Keys` 0, or `HOTKEYS=0`**: nothing is changed, Delete included.

### The entries in `CaesarIV.ini`

- `Mac Key <action>`, a tab, then the keys separated by ", ": `K, Pause`, `Control-S, F10`, `Shift-Space`.
- Modifiers come first, each followed by "-": Control, Shift, Option.
- Keys are named by their place on a US keyboard, as `port/hotkeys.c` lists them:
  - letters, digits, `-` `=` `[` `]` `;` `'` `,` `.` `/` `\` `` ` ``;
  - Escape, Return, Space, Tab, Backspace, F1 to F12, Up, Down, Left, Right, Home, End, Page Up, Page Down, Insert, Delete, Pause, Print Screen;
  - the keypad's, as "Keypad +";
  - Left Control, Right Control, Left Shift, Right Shift, Left Option and Right Option, for a modifier used alone (UnconstrainDrag is Left Control).

  Control and comma is written `Control-,`.
- An empty value is no key. An entry not understood (`Ctrl-K`) keeps the action's defaults, and the log says so.
- The file is UTF-16, and the game writes it sorted by name. The port writes an entry through the store and saves at once (`bind`).

### Corrections to earlier sections

- **The soldiers' digits share layer 0 with the table** (C): the city's constructor passes layer 0 for them. So they are on as long as the table's keys are, and `Starting Keyboard Layout` 1 turns both off. Layer 2, always on, holds no keys. Section 1 said the digits were always on; corrected there.
- **AdminReport** switches the selected building's panel to its admin page (R): for a mothballed sheep farm, its workers, "0 / 31". It opens no report of its own. PeopleReport and ResourcesReport are likely the panel's other pages; not tried yet. Corrected in section 1.
- **Speed and pause** (step 0, item 4) are now seen in runs (R). Slow, Normal and Fast set the city form's +0x214 to 0, 1 and 2. P sets and clears the paused byte. `TRACE=hotkeys` logs both.

### The checks (R)

All in the saved city Caralis, as in step 0, at 1280 × 800.

- `PORT_SCREEN=1` opens the window on the Dell. On the built-in screen, the game in its own full screen mode chose 1920 × 1200 despite `SIZE=1280x800`, and the clicks missed. In step 0 the window happened to open on the Dell.
- Each run has its own copy of the test folder: `work/port/user-hotkeys`, then `user-hk-b`, `-c` and `-d` (ignored).

| Run | The test's `CaesarIV.ini` | What happened |
|---|---|---|
| A: step 0's run, then Delete and Shift-Delete | `Mac Key PauseGame` = `P, Pause`, the default | The map changed only KillAllUnits and KillAllSelectedUnits. Every binding, form and control line is the same as in step 0's log. Delete and Shift-Delete fire nothing |
| B | PauseGame `K`, AdminReport `J`, DisplayScenIntro `I, F1`, ToggleOverlay `Shift-Space` | P fires nothing; K pauses and resumes. J shows the admin page. F1, the added key, and I, the kept one, both open the briefing. Space does nothing, Shift-Space toggles the overlay. Then `bind PauseGame = G`: K does nothing, G pauses. After a restart G still pauses, since `bind` wrote `Mac Key PauseGame` = `G` |
| C | `Mac Keys` 0, PauseGame `K` | The table as shipped: K fires nothing, P pauses, Delete fires the game's `EEUIEMGKillUnits` |
| D | PauseGame `Ctrl-K`, ZoomIn `P`, QuickSave `Control-,, F10`, Editor QuickSave `F5`, `11/402` `B`, TakeSnapshot `F9, Print Screen` | `Ctrl-K` not understood, PauseGame's defaults kept. The clash of ZoomIn and PauseGame on P logged. The others read as written, `11/402` set aside for step 2, TakeSnapshot left as it is |
| B again, without the trace, `HEAPCHECK=1`, with `bind`s that take keys away | B's after its run | The map applied with no hook installed. No use after free or double free, to the end of the run |
| The THREADS=1 build, which `play.sh` runs | C's | The map read through the store |
| `hold` and `release` | C's | W held from frame 1300 to 1400, and again from 1460: two presses of W logged, so the release let go of it |

**Pictures**: run A's at frame 3400 shows the same scene as step 0's. They differ in 69% of their pixels, as two untraced runs of step 0 do: the farm's stock is 7, not 5.

**The command** for run A is step 0's, with `PORT_SCREEN=1` and two more keys:

```
PORT_SCREEN=1 SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=100 TRACE=hotkeys PORT_USER=work/port/user-hotkeys SHOT=3400 \
INPUT="(step 0's) ...; 3180 key 80; 3240 key 46; 3300 key 46 shift" port/run.sh
```

### Scripted input added (`port/main.m`)

- `key <vk>` followed by any of `control`, `shift` and `option`.
- `hold <vk>` and `release <vk>`.
- `bind <action> = <keys>`, through the function the Keys pane will use (`port_hotkeys_bind`). An empty list takes the keys away.

`do <action>` comes with step 2, which has the first actions the table doesn't run; `keys` with the pane, in step 5.

### What step 1 changes for the next steps

- **Step 2** starts with the dispatcher: catching keys in the pump for routes P, C and O, which step 1 left out since none of those actions does anything yet. The speed buttons are `11/400` to `11/403`.
- **The list of controls is raw.** Which of the 880 the Keys pane offers, grouped and named by the game's own text, is for steps 3 to 5.

## Step 2 results (15 December 2026)

`port/hotkeys.c` now also catches keys for actions the game's table doesn't run. Sources as above: (C) the translated code, (R) the runs.

### What it does

- **The dispatcher** (`port_hotkeys_key`) is called from the pump in `port/main.m` before a key reaches the game. It keeps a key from the game when all of these hold:
  - the map is on;
  - the screen in front is the city's (form 11). Other screens come with the actions that need them;
  - no text field on that screen has the focus. This is the game's own test, the focused control's slot 8, which `0x581630` asks before its bindings;
  - the key, with the modifiers held, is bound to one of the city's route P or C actions.

  The key's release is kept from the game too, and so are the Mac's repeats while it is held. Every other key reaches the game as before.
- **Pressing a control (route P)** runs at the city's next input step, in the hook `trackpad.c` already has.
  - The control is looked up by its number (`0x57E950`). The form's map at +0xE0 is keyed by the control's number at +0x4C (C).
  - It is pressed only if a click could reach it. These are the tests of the game's own hit test (`0x57FE30`) and of its buttons' press and release (C):
    - its form is in front;
    - it is shown (+0x08) and doesn't pass the mouse through (+0x81);
    - its layer, the panel it belongs to, isn't hidden. The layer is at +0x84, or found by the control's key through `0x57EF50`; it is hidden when layer+0x10 is set;
    - a button is on. That is any class built on `UIButton`, found from its run-time type information; it is on when +0x192 is set, which the game's lock list clears. A check box also needs +0x1EA clear.
  - The press then does what a click's release does: it records the use for the scenario's scripts (`0x58F120`), calls the control's slot 57, and queues its click event (`0x58D0F0`, 1008).
- **Turning and tilting (route C)**: TurnLeft on Q, TurnRight on E, TiltUp (toward the horizon) on R, TiltDown on F.
  - While the key is held, each of the city's input steps turns the view by 90 degrees a second, or tilts it by 45, through the camera's own turn (`port_camera_turn` in `trackpad.c`).
  - Each step moves the view by the time since the last step, at most 0.1 s. So time spent with another screen in front isn't caught up at once.
  - The game stops the tilt at its own steepest view (89 degrees below the horizon) and its flattest (35).
  - Q turns the view left: the city on the screen moves right.
- **The speed buttons** are route P actions: `11/400` pause, `11/402` Slow, `11/401` Normal and `11/403` Fast. They have no key by default (decision 7). A `Mac Key 11/402` entry, or `bind 11/402 = B`, gives Slow a key.
- **`-` and `=`** are second keys of DecreaseSpeed and IncreaseSpeed, through the game's table. They step through Slow, Normal and Fast as the keypad's keys do.
- **Clashes are logged.** A key of a route P or C action hides whatever else has it on that screen: "11/402 takes P on screen 11 from the game's PauseGame", or "TurnRight takes 1 on screen 11 from the game's EEUIEHKSelectGroup" (the soldiers' group). Two of the port's own actions on one key are logged too.
- **Held keys are let go when the app goes to the background.** Their release then goes to the other app, so a turn would otherwise go on (`port_hotkeys_let_go`). Not tried by script: a test run behind other windows is never the active app.
- **`Mac Keys` 0 or `HOTKEYS=0`**: nothing is caught, and `do` refuses.

### The checks (R)

All in the saved city Caralis, as before. Each run has its own copy of the test folder (`work/port/user-hk2-a` to `-f`, ignored). Its `CaesarIV.ini` gives `11/400` K, `11/402` B, `11/401` N and `11/403` M.

| Run | What happened |
|---|---|
| A, 1280 × 800 | Clicks on Slow and Normal, then B, N, M and K. Each key gives the same speed line as the click (`game speed 0`, `1`, `2`), and K "paused". `-` and `=` step the speed. Q held 0.98 s turned the view 87 degrees; E turned it back 88. R and F held 3 s each stop at 89 and 35 degrees below the horizon. With the game paused by P, Q held turned 87 degrees. `do 11/402` and `do 11/401` press their buttons |
| B, 1920 × 1200 | The same lines from the keys and from clicks at 1.5 times the places, since the game's interface grows with its size. F tilts 43 degrees in 0.98 s. With the panels hidden (U), B logs "isn't shown" and the speed stays; after U again, B presses Slow. With the options in front (Esc), M and Q reach the game, which does nothing with them; back in the city, M presses Fast |
| C | Return opens the chat, a form of its own (18), and Q reaches it. `bind TurnLeft = Z`: Z turns, Q does nothing. `bind 11/402 = P`: the clash is logged, and P presses Slow instead of pausing. `bind TurnRight = 1` logs the clash with the soldiers' group. `bind 11/402 =` (no key): P pauses again |
| D, `HOTKEYS=0` | B, Q and `-` do nothing; keypad − slows the game; `do 11/403` refuses |
| `HEAPCHECK=1`, no trace | All the keys, binds and `do`s above: no use after free or double free, to the end of the run |
| The THREADS=1 build, which `play.sh` runs | B presses Slow; Q turns 87 degrees in 0.98 s |

**Pictures**: the speed buttons' area is the same to the pixel after each key as after a click on the same button, for Slow, Normal and Fast, at both sizes. The area is 130 × 30 pixels at 1280 × 800 and 195 × 45 at 1920 × 1200. Between two different speeds it differs in 1523 and 3568 pixels. Between pictures before and after Q, the houses on the left move to the right.

**Not tried**: a text field on the city's own screen. Its only ones are a granary's name and the chat, and the chat opens as a screen of its own. The dispatcher asks the game's own question, so a key typed into such a field would reach the field.

**Test setup**: the Dell isn't connected now.
- On the built-in screen, the game in its own full screen mode (`Full Screen Mode` 1, the test folders' setting) takes 1920 × 1200 despite `SIZE`, and the clicks miss. So each test's `CaesarIV.ini` has `Full Screen Mode` 0. Run B also sets `Game Window Width` 1920 and `Game Window Height` 1200.
- In that full screen mode, with the window size left at 1280 × 800, the city's 3D view filled only the top-left 1280 × 800 of the 1920 × 1200 picture. This was seen only in that test setting and wasn't looked into.

The command for run A:

```
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=100 TRACE=hotkeys PORT_USER=work/port/user-hk2-a SHOT=2340,2400,2460,2520,2580,2640,2880 \
INPUT="200 key 27; 500 key 27; 900 click 640 308; 1000 click 640 239; 1060 click 324 645; 2300 click 1124 777; 2320 move 640 300; 2360 click 1156 777; 2380 move 640 300; 2420 key 66; 2480 key 78; 2540 key 77; 2600 key 75; 2660 key 78; 2720 key 189; 2780 key 187; 2840 click 1188 777; 2860 move 640 300; 2900 hold 81; 2960 release 81; 3000 hold 69; 3060 release 69; 3100 hold 82; 3280 release 82; 3300 hold 70; 3480 release 70; 3500 key 80; 3540 hold 81; 3600 release 81; 3620 key 80; 3700 do 11/402; 3760 do TurnRight; 3800 do PauseGame; 3860 do 11/401" port/run.sh
```

### Scripted input added (`port/main.m`)

- `do <action>`: runs one of the port's own actions as its key would, and lets go of it 4 frames later. `do 11/402` presses Slow; `do TurnLeft` turns for those 4 frames. For the game's own actions it says that their keys run them.

### What step 2 changes for the next steps

- **Step 3** presses the build buttons the same way. A building inside a closed panel is on a hidden layer, so it isn't pressed. So the panel's button is pressed first, and the building's at the next input step, once the panel is shown.
- **Other screens**, such as the options' Save and Load in step 4, need their own place to run a press. The city's input step runs only while the city is in front.
- **Slow, Normal and Fast** stay unbound by default, as you decided after this step (decision 7).
- **No turn arrows:** no control in the city's list is named as one, so the turn arrows' own step through route P (section 2) is left out until one is found.

## Step 3 results (15 December 2026)

Keys can now choose every build tool and building, as a click on its button does. None has a key by default (decision 8). Sources as above: (C) the translated code, (R) the runs.

### What it does

- **The 16 build buttons and 103 buildings are route P actions**, named by form and number like the speed buttons: `11/316` Roads, `11/89` Clear Land, `11/828` the well. The 16 are Roads, Clear Land, the three kinds of houses, and the 11 buttons that open a panel of buildings. The buildings are the building buttons of `dbuicontrols.dat` (type 1012) in those panels, less the game's unused ones.
- **A building in a closed panel.** The panel of a building is its group in `dbuicontrols.dat`. The button that opens it is read from `dbuicontrolevents.dat`, where each menu button's click event is "Toggle Group (Param)" with that group's number (C):

  | Panel (group) | Opened by |
  |---|---|
  | Markets and storage (11), goods (13), farms and raw materials (15), entertainment (17), health (18) | `11/91`, `11/93`, `11/95`, `11/97`, `11/98` |
  | Government (43), water (44), beautification (45), education (46), military (47), religion (48) | `11/800`, `11/799`, `11/802`, `11/803`, `11/801`, `11/804` |

  When a building's panel is closed, the port presses that button first, then the building's at the next input step, one frame later. The log says so: "11/828's panel 44 is closed: pressing 11/799 … to open it". Nothing in our code lists the game's buildings or panels: both come from the game's files at start.
- **The build tool** is the manager's +0x100, as step 0 found. Its class tells what was chosen (R):
  - `TUpdateStateBuild` for most buildings and the three kinds of houses, with the building's type at +0x4C;
  - `TUpdateStateBuildRoad` for roads and `COPUIClearLand` for clearing land;
  - `TUpdateStateBuildBridge`, `TUpdateStateBuildWall`, `TBuildAquaductState`, `TUIUpdateStateBuildReservoir` (the reservoir and the pump house) and `TUpdateStateBuildBuildingsByDrag` (the hedgerows) for their own kinds;
  - `TUpdateStateMain` when nothing is chosen.
- **Locked buildings** (C, R). A building's button (`COPUIFMGBuildingButton`) has its own state at +0x1F8. Its slot 57 (`0x72E000`) chooses the building only when the state is 1 and the button is on. With 0 it does nothing; with another value it passes the state to the game's own answer for a locked building. The press does what a click does in each case, and the trace logs the state: "can be built", "locked in this scenario: a click does nothing either", or "locked (state 4): the game answers as to a click".
- **The trace** logs each change of the build tool, its class and building type, and of the open panel. About 20 frames after each press, it logs the press if it changed neither: "… changed neither the build tool nor the open panel".

### The checks (R)

In the saved city Caralis at 1280 × 800, as before. The test folders are `work/port/user-hk3-*`, copies of step 2's (ignored).

**The coverage run**: `do` for each of the 119 actions in turn, 40 frames apart: the 103 buildings, then Roads, Clear Land and the three houses, then each panel's button twice. Between two of them a right-click cancels the tool or closes the panel. Esc, as the plan had it, isn't used: with a building chosen it drops the tool and opens the options menu (form 28), and it does the same after a well chosen by mouse.

| What | Result |
|---|---|
| Buildings that can be built | 83, each logging "can be built". Each chose a build tool: 78 different building types, plus the bridges, walls, aqueduct and the like by their tools' classes |
| Locked buildings | 21. 20 log state 0 (in this scenario: the coliseum, the circus, the five temples, gold, iron, marble and others), one state 4 (Statue6). Each logs "changed neither the build tool nor the open panel", and no other press does |
| Buildings not pressed | 2, which log "isn't shown": the game hides their buttons in this scenario (a nameless government one, `11/838`, and the religion panel's Priest, `11/856`) |
| Panels opened first | 28 times the panel was closed and its button was pressed first; each building was then pressed a frame later |
| Roads, Clear Land, the houses | Each chose its tool (above) |
| The 11 panel buttons | Each opened its panel, and the second press closed it |

**Placing a well, by key and through the menu.** Two runs from the same save, the game paused by P, the pointer at (395, 425) on free grass:

- **By key:** `Mac Key 11/828` = `V` in the test's `CaesarIV.ini`. V opened the water panel and chose the well a frame later.
- **Through the menu:** a click on the water button, then on Well.

Both routes chose the same tool and building type (`TUpdateStateBuild`, `9B4998D0`). In both pictures the well's outline, green with "Well 5 Dn", stands under the pointer, not at the button. The two pictures of that 300 × 200 area differ in 984 of 60,000 pixels, fewer than two runs of the same input do (step 0). A click (`down` then `up`) placed the well in both runs, and the treasury went from 11282 to 11277 Dn in both: the 5 Dn the outline showed.

At first the pointer stood at (400, 480), where part of the outline is red: the click placed nothing, in both routes.

| Run | What happened |
|---|---|
| `HEAPCHECK=1`, the coverage run | The same 83, 21 and 2 as above. No use after free or double free, to the end of the run |
| The THREADS=1 build, which `play.sh` runs | V opens the water panel and chooses the well; X, given to `11/316`, chooses roads |
| Esc | After a well chosen by mouse and after one chosen by `do`, the same three lines: the options in front, the game paused, the tool dropped |

The command for the coverage run, with the `do` list written out by a script from `dbuicontrols.dat`:

```
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=150 TRACE=hotkeys PORT_USER=work/port/user-hk3-b \
INPUT="200 key 27; 500 key 27; 900 click 640 308; 1000 click 640 239; 1060 click 324 645; 2280 move 500 400; 2300 do 11/<first>; 2330 rclick 500 400; 2340 do 11/<next>; …" port/run.sh
```

### What step 3 changes for the next steps

- **Step 5's Keys pane** can show the buildings under their panels from the actions' groups, and mark the locked ones from their button's state.
- **The two-step press** (the panel's button, then the control) will also serve the overlay menu's entries in step 4, if they turn out to have a panel of their own. *Step 4: they do; see there.*

## Step 4 results (17 December 2026)

Keys can now show each overlay, open each advisor and the game's other screens, and save and load. The overlay menu has O by default (section 4); every other action of this step starts unbound. Sources as above: (C) the translated code and data, (R) the runs.

### What it does

- **Overlays** are route P actions: the overlay menu's button `11/870` (O), the ten overlay buttons `11/871` to `11/880`, and the 31 entries of their sub-menus (`11/1003` to `11/1032`, `11/1636`). The game's own Space still turns the last overlay off and on.
  - In `dbuicontrolevents.dat` the menu's button opens its panel with "Toggle Show Overlay Group", and each overlay button with a sub-menu opens it with "Toggle Overlay Group" (C). The port reads these as it reads the build menus'. So an entry in a closed sub-menu opens the menu, then the sub-menu, a frame each, then is pressed.
  - The port never presses the same button twice for one key, so it can't close a panel it has just opened. It waits up to 15 frames for a panel to open.
  - `11/1244`, "Activate Overlay Menu", is never shown in the city; the overlay menu is `11/870`.
- **Controls on another screen**, opened from the city. A key in the city can press a button of the options (form 28) or of the advisors (form 42). The port first presses the city's button for that screen, Options (`11/24`) or Forum (`11/86`), then the control once its screen is in front. The game opens these two screens from its code, not from its data, so these two links are written in `port/hotkeys.c`. The key works with that screen in front too.
  - The advisors are radio buttons: `42/1` chief, `42/2` labour, `42/3` imperial, `42/4` ratings, `42/5` commerce, `42/6` health, `42/7` education, `42/8` entertainment, `42/9` religion, `42/10` finances, `42/11` legion, `42/12` population.
  - The options: `28/7` Save…, `28/5` Load…, and the others, such as `28/0` Return to Game.
- **The game's other screens** from the city: options `11/24`, message list `11/87`, help `11/889`, empire map `11/90`, the advisors `11/86`, province level `11/84`. Their own buttons are actions too, such as the empire map's `7/91` back to the city and the load screen's `4/2` Cancel.
- **Keys are caught on any screen** where an action has them, not only on the city's, and still never while a text field has the focus. A press on another screen runs from the pump in `port/main.m`, on the game's thread: the city's input step runs only while the city is in front.
- **The trace** logs the overlay by name ("overlay Water, shown"), with the names read from the overlay buttons' events and hashed as the game does. A press is logged as having "changed nothing the trace follows" when the screen in front, the build tool, the panels and the overlay are as before and, for a radio button, it was already selected.

### The checks (R)

In the saved city Caralis at 1280 × 800, as before. The test folders are `work/port/user-hk4-*` (ignored).

| What | Result |
|---|---|
| Overlays | O opens and closes the overlay menu; closing it also turns the overlay off, which is what that button does. Then `do` for each of the 41 overlay buttons and entries, 40 frames apart. 33 overlays were shown, each logged by its name: Water, Desirability, Fire, Collapse, Problems, Health Risks, the entertainments, schools, health, the five gods, Taxes, Tax Collection, Storage, Security, Forum, Basilica, Happiness. The seven buttons with a sub-menu opened it. Normal logged "changed nothing", as no overlay was shown then. Eight times a closed menu or sub-menu was opened first. Space twice turned the last overlay off and on |
| Advisors | `do 42/1` from the city opened the advisors' screen and chose the chief a frame later. `42/2` to `42/12` each chose its advisor; a picture shows the ratings. `42/1621` goes back to the city. In this save the advisors' screen opens on the ratings (a picture), so `42/4` pressed first logs "changed nothing", rightly F4, the game's own, opens the advisors as before |
| Screens | The options, message list and help each come in front (forms 28, 29 and 27), and Esc closes them. The empire map (form 7): Esc there opens the options, `28/0` Return to Game goes back to the map, and `7/91` to the city. The advisors the same way. The game's own I (the briefing, form 19), L (message log) and U twice work as before |
| Saving | F10 and Control-S, the game's own, each wrote a quick save into the test's `Saved Games`. `do 28/7` from the city opened the options, then the save screen (form 3) a frame later; Esc went back to the city. `do 28/5` opened the load screen (form 4), and its Cancel (`4/2`) went back to the city. F12 loaded the quick save |
| Province level | `11/84` isn't shown in this scenario: "isn't shown, so not pressed" |
| Esc, by mouse | The same screens opened by clicks. After Esc, the same screen was in front as after the keys: the city after the options, message list, help and save screen; the options after the overlay menu, the advisors and the empire map. Esc doesn't close the load screen, opened either way |
| `HEAPCHECK=1`, both runs above | The same overlays, advisors, screens, two quick saves and the quick load. No use after free or double free, to the end of each run |
| The THREADS=1 build, which `play.sh` runs | O opens the overlay menu, `11/1009` opens its sub-menu and shows Theater Access, `42/4` opens the advisors' screen, `28/7` opens the save screen, F10 quick saves |

Seen along the way, the game's own behaviour, the same by mouse:
- With the overlay menu open, Esc opens the options; the menu stays open.
- Esc opens the options over the empire map and over the advisors, but a second Esc doesn't close them there: it runs the city's cancel instead (`EEUIEMGCancelUpdateState`). Return to Game does. The first coverage run got stuck there; the screens and saving were then run again with `28/0`.

The commands, with the `do` lists written out by a script:

```
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=190 TRACE=hotkeys PORT_USER=work/port/user-hk4-d \
INPUT="(the load); 2300 move 500 400; 2340 key 79; 2380 do 11/871; …; 2380+40n do 11/1636; key 32; key 32; key 79; …; do 42/1; …; do 42/12; do 42/1621; key 115; do 42/1621" port/run.sh
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=130 TRACE=hotkeys PORT_USER=work/port/user-hk4-e \
INPUT="(the load); 2300 move 500 400; 2340 do 11/24; 2400 key 27; …; key 121; key 83 control; do 28/7; key 27; do 28/5; do 4/2; …; key 123" port/run.sh
```

### What step 4 changes for the next steps

- **Step 5's Keys pane** has its list: the build actions of step 3, the overlays, the advisors, the screens and the options' buttons above, and the game's own actions. The rest of the 880 controls (a market's goods, the soldiers' orders and the like) can stay out of the pane.
- **Step 6's Game menu**: Save… and Load… are `28/7` and `28/5`, which open the options first; quick save and load are the game's own.
- **Not tried**: AdminReport, PeopleReport and ResourcesReport. They are the game's own actions with no key, and need a building selected.

## Step 5 results (17 December 2026)

The Settings window (Command-comma) now has toolbar panes, **General** and **Keys**. General holds the options it had, unchanged. Keys lists the actions and records a new key when you type it. The window's code moved from `port/main.m` into `port/settings.m`; the list and its changes are in `port/hotkeys.c`. Sources as above: (C) the translated code and data, (R) the runs.

### What it does

- **The window** switches panes from its toolbar and takes each pane's size. `main.m` keeps the menu actions and the pump; the size menu's items are shared with View > Game Size as before.
- **The list** has 241 actions in the groups of section 2: Game speed, Camera, Build tools, Build menus, Overlays, Advisors and reports, Panels and windows, Saving, Selection and soldiers, Editing, Pictures, Mac window. A last group holds the game's own actions on its other screens and in the scenario editor, and any other control given a key in `CaesarIV.ini`. Each build menu opens to its buildings, each overlay button to its sub-menu.
  - **Names.** The game's controls are named by the game's own text, from its language file: the control's own text, or else the first line of its tooltip. So "Well", "Water", "Slow speed", "Pause" (the speed panel's button). The game's table, the camera and the Mac window have no such text, so their names are written in `port/hotkeys.c` ("Pause and resume", "Turn left (held)", "Full screen").
  - **Locked buildings** are greyed, with "locked in this scenario". The pane asks the same building rule that the button's own refresh asks (`0x72DB10`, C), which changes nothing; the button's own state is set only when its panel opens. In Caralis, 21 buildings, the same as step 3 found.
  - **Changed rows** have a dot.
- **Search** matches a name, or the whole name of a key: "F" finds Tilt down, not Fast speed. A group whose name matches shows whole. "water" shows the Water build menu with its seven buildings, and the Water overlay.
- **Recording.** Clicking a key's cell shows "Type a key…". The next key is taken with Control, Shift or Option. A modifier pressed and let go alone is taken as itself ("Right Control"). Esc cancels. A Command chord is refused, with a line saying why, and so is a key the game has no name for. The × clears the cell. The pump in `main.m` hands the window's keys to the recorder before AppKit, so a key typed there never reaches the game or a menu. Keys typed into the window's questions go to the questions.
- **Conflicts.** Two actions that can act on the same screen can't share a key. The game's own actions have their forms; a control, its form, plus the city for the options' and advisors' buttons. The pane asks in a sheet: Take It takes the key from the other action, which keeps its other key; Cancel changes nothing.
- **Right-click** on a row offers Reset to Default and Clear. **Restore Defaults…** asks in a sheet, then resets every action.
- **Use hotkeys** writes `Mac Keys`. Unchecked, the game's table goes back to its keys as shipped at once, and the port catches nothing. The pane still shows the map, and changes made then wait for the box to be checked. `HOTKEYS` still overrules it for a run, and the pane says so.
- **Every change takes effect at once**, through the same code as `bind`.
- **Route O**: "Full screen" and "Trackpad controls on and off" run their menu items. Both start unbound.

### `Default` instead of removing entries

The plan said Restore Defaults removes every `Mac Key` entry. The game's settings store has no way to remove one: no erase was found in its code (C). It writes all its entries back at each save, so a line removed from the file would come back. Reset and Restore Defaults therefore write `Default`, which the port reads as no entry. The action gets its default keys, and a later change to the defaults reaches it too. After Restore Defaults, lines such as `Mac Key ZoomIn` = `Default` stay in the file.

### The checks (R)

In the saved city Caralis at 1280 × 800, as before. The test folders are `work/port/user-hk5-*` (ignored). The scripts go through the pane's own code, beneath AppKit:

- `typekey <action> <1 or 2> <Mac key code> [control shift option command]` clicks the key's cell, then hands the recorder a key event as the pump does; `typekey <action> <1 or 2> mod <code>` presses and lets go a modifier alone.
- `record <action> <1 or 2> <key> [take or keep]` names the key and answers the question.
- `restore`, `usekeys 0` or `1`, `resetkey <action>` and `clearkey <action> <1 or 2>` call what the button, the box and the row's menu call.
- `keys [text]` writes a picture of the Keys pane to `work/port/keys.png`, searching for the text.

| What | Result |
|---|---|
| Pictures | Both panes with their toolbar, in the Mac's dark appearance: `settings`, `keys`, `keys water`, `keys pause`, `keys well` |
| A recorded key works at once | J (key code 38) typed as Pause and resume's second key: the game's table had it at once, and J paused and resumed. V typed for the well: V chose it, "can be built" |
| A conflict | J typed for Zoom in: "J is already the key of “Pause and resume”", asked. Cancel kept it. Take It moved it: Pause and resume kept P, Zoom in got ] and J. P for Zoom in asked too. [ for Zoom in, taken from Zoom out |
| Refused | Command-K: "Command chords belong to the menu bar". Esc: "Not changed" |
| Modifiers | Right Control alone for "Free a drag's shape"; Control-Shift-K; Option-X |
| Reset, Clear, Use hotkeys | Reset to Default on Zoom in; Clear on a picture's second key. Unchecked, V and K went to the game (nothing caught); checked again, V chose the well. With `Mac Keys` 0 from the start, a key recorded for the well was written and shown, and V acted only once the box was checked |
| Restore Defaults | 9 actions back to their defaults; the list showed none changed, and every `Mac Key` entry read `Default`. After a restart, J and V did nothing and P paused |
| The game's own settings save, then a restart | The options' Game Settings (`28/9`), Bloom ticked, OK. The game rewrote `CaesarIV.ini` (Bloom, its size, the last game) and kept all ten `Mac Key` entries as they were. After a restart, J zoomed in, V chose the well, K pressed Pause |
| Your own `CaesarIV.ini` | The same checksum before and after the test runs (last written 15 December) |
| `HEAPCHECK=1`, without the trace | All of the above in one run: no use after free or double free, to the end of the run |
| The THREADS=1 build, which `play.sh` runs | J recorded and pausing, V the well, Restore Defaults |

Seen along the way: the game's OK also wrote its own resolution list's choice, 3456 × 2234. `SIZE=1280x800` isn't one of the screen's sizes, so the list had marked its last one. A test matter only: the player's sizes are the screen's.

**Not checked:** the window opened by hand. Clicks on a key's cell, the two sheets, the right-click menu and typing in the search field were not driven: the scripts reach the code beneath them, not AppKit's side. To try it: `port/play.sh`, Command-comma, Keys.

### What step 5 changes for the next steps

- **Step 6's Game menu** can show each item's first key from the same rows the pane uses, and follow a change at once, since every change goes through `bind`.
- **Step 7's Trackpad pane** is a third toolbar item in `port/settings.m`.

## Step 6 results (19 December 2026)

The menu bar now has a **Game** menu between the app's menu and View: Pause, Slow, Normal, Fast, Quick Save, Quick Load, Save…, Load…, Undo. Its code is `port/gamemenu.m`; what its items do, and their state, comes from `port/hotkeys.c`. Sources as above: (C) the translated code and data, (R) the runs.

### What it does

- **Each item runs its action from the list**, also when the action has no key and when "Use hotkeys" is off.
  - The speeds, Save…, Load… and Undo press the game's own buttons, as their keys do (route P).
  - Pause, Quick Save and Quick Load belong to the game's own table, which runs an action only when its key arrives (C, R). The menu runs the same object that the key's binding runs (its press action, called as `0x5AAF40` calls it), at the city's input step, where the presses run too.
- **State**, read each time the menu opens:
  - Pause reads Resume while the game is paused. The tick is on the speed in use, and stays there while paused.
  - An item is grey when a key or click couldn't do it now: outside the city, with a message or another screen in front, while a text field has the focus, or when its button can't be clicked. So Undo is grey until there is something to undo. Save… and Load… also work on the options' screen.
  - With the panels hidden (U), the speeds, Save…, Load… and Undo are grey, since their buttons are hidden too.
- **Keys shown**: the item's Command shortcut if it has one, or else its action's first key from the map. With "Use hotkeys" off, the game's keys as shipped.
- **Only the Command shortcuts are the menu's own keys.** AppKit takes any key that an item shows, so the items have theirs only while the menu is open. Held down, a shortcut acts once.
- **Command shortcuts by default**: Command-S Quick Save, Command-Shift-S Save…, Command-O Load…. Undo has none yet: section 4 proposed Command-Z, but you left Undo unbound (decision 8), so that is still yours to settle.
- **They are set in the Keys pane**, in a new last column, "Game menu", which only these nine actions have. Elsewhere a Command chord is still refused, and this column refuses a key without Command. It also refuses the chords of the Mac and of the port's other menus (section 4's list, and Control-Command-Q and Command-Option-Escape). A chord that another item has is asked about, as keys are. Reset, Clear, Restore Defaults and the dot for a changed row cover the shortcut too.
- **Stored** in `CaesarIV.ini` as lines of their own: `Mac Menu QuickSave` = `Command-S`, empty for none, `Default` as for keys. They aren't in the `Mac Key` lines because an action's two keys may both be taken, as Quick Save's are (Control-S and F10).
- **By letter, not by place**: a Command shortcut goes by the letter in the Mac's keyboard layout, as in other Mac apps. The other keys stay by their place on the keyboard.

### The checks (R)

In the saved city Caralis at 1280 × 800, as before. The test folders are `work/port/user-hk6-*` (ignored). The Command chords went through the pump and AppKit's own menu matching, as a typed one does. `pick` chooses an item through AppKit, unless it is grey.

| What | Result |
|---|---|
| Each item | Pause and Resume, Slow, Normal, Fast, Quick Save, Quick Load, Save…, Load… and Undo each did what its key does. Pause gives the same trace line as P (`press EEUIEMGPauseGame`), the speeds the same speed line. Quick Load loaded the quick save and the menu worked in the loaded city |
| Command-S, Command-Shift-S, Command-O | A quick save in the test's `Saved Games`; the save screen; the load screen |
| The tick | Follows the menu, a key (B, Slow) and a click on Normal |
| Keys shown | `bind PauseGame = J`: the menu shows J at once. Quick Save shows its shortcut, or Control-S once the shortcut is cleared |
| Grey | All nine on the main menu, the empire map, the save and load screens, the chat, and with the game's own message in front (Quick Load without a quick save). On the options all but Save… and Load…. Command-S on the empire map: "not now" |
| Undo | Grey; a well placed: not grey; Undo chosen: grey again. The same with Command-Z set |
| A plain key isn't the menu's | J and B, shown by Pause and Slow, asked of AppKit's menu matching: no. The first version failed this |
| Recording | Command-K for Quick Save works at once, and Command-S then does nothing. Command-K for Load… asks; cancelled and taken. Command-Q refused, Command-B refused as Slow's key, J refused as a shortcut, Command-T refused for Turn left |
| "Use hotkeys" off | The menu shows P for Pause and no key for the speeds; Pause and Slow still work from it |
| After a restart | The menu shows J, Command-L and Command-Z as set before, and Command-L opens the load screen. Restore Defaults brings back P, Command-S, Command-Shift-S and Command-O |
| `HEAPCHECK=1`, without the trace | All of the main run, with the quick load: no use after free or double free, to the end |
| The THREADS=1 build, which `play.sh` runs | Pause, Fast, Command-S, Undo, Quick Load, Command-O |
| Your own `CaesarIV.ini` | The same checksum before and after the last runs, and not written since your own game |

**Not checked:** the menu opened with the mouse, so how it looks; a shortcut held down; and typing in the search field of the open Settings window. `keyeq` asks AppKit the question such a key would raise.

The main run, with the load as before:

```
SIZE=1280x800 BEHIND=1 NO_DIALOGS=1 FPS=60 T=170 TRACE=hotkeys PORT_USER=work/port/user-hk6-a \
INPUT="(the load); 1200 menu; 1220 pick PauseGame; 1250 menu; …; 1500 key 83 command; 1560 key 83 command shift; …; 2165 keyeq 74; 2170 record QuickSave 3 Command-K; …; 2380 usekeys 0; …; 2610 pick QuickLoad; 2900 menu" port/run.sh
```

### Scripted input added (`port/main.m`)

- `key <vk> command` (with `shift`, `control`, `option`): a Command chord, for the menus.
- `menu` logs the Game menu as it would open now: titles, the tick, what is grey, the keys shown.
- `pick <action>` chooses an item, such as `pick 11/402` for Slow.
- `keyeq <vk>` says whether a plain key would set off a menu item.
- `record` and `typekey` take 3 for the Game menu's shortcut.

### What step 6 changes for the next steps

- **Step 8, by hand**: open the menu with the mouse, in a window and in full screen.

## Step 7 results (19 December 2026)

The Settings window has a third pane, **Trackpad**, where you choose what each gesture does. With nothing changed, the gestures do what they did before. The choices are in `port/trackpad.c`, the pane in `port/settings.m`. Sources as above: (C) the translated code and data, (R) the runs.

### What it does

| Gesture | Choices | Default | Name in `CaesarIV.ini` after `Mac Trackpad` |
|---|---|---|---|
| Slide with two fingers | Move the map; turn and tilt the view; nothing | Move the map | `Slide`: Move, Turn, Off |
| Slide while holding a key | Option, Control or Shift; turn and tilt the view, or move the map | Option, turn and tilt | `Slide Key`; `Key Slide`: Turn, Move |
| Pinch | Zoom; nothing | Zoom | `Pinch`: Zoom, Off |
| Twist | Turn the view; nothing | Turn | `Twist`: Turn, Off |
| Right-click and drag by holding a key | Option, Control, Shift; no key | Option | `Drag Key` |
| Double-tap with two fingers | Any action that isn't held; nothing | Nothing | `Smart Zoom`: an action's name, such as `PauseGame` or `11/828` |
| Force click | The same | Nothing | `Force Click` |
| Turning, tilting and zooming speed | 25% to 400%, in nine steps | 100% | `Turn Speed`, `Tilt Speed`, `Zoom Speed` |
| Reverse turning, reverse tilting | Yes or no | No | `Reverse Turn`, `Reverse Tilt`: 1, 0 |

- **Every change works at once** and is written through the game's settings store, as the keys are. Restore Defaults writes `Default`, for the reason given in "Step 5 results".
- **A slide that turns and tilts** does one of the two, settled in its first 4 points (since 19 December), whichever way it is chosen.
- **Speeds and directions** are for slides that turn and tilt, and the zooming speed for pinches. A twist always turns as far as the fingers do, and a drag with the key held is the game's own right-drag.
- **Directions** start from the game's "Invert Mouse Yaw" and "Invert Mouse Pitch", as before. The two boxes reverse them for the trackpad alone.
- **Over a list or a panel** a slide still scrolls, also when a slide is set to do nothing on the map.
- **The two gestures that run an action** offer the Keys pane's list in its groups, less the held actions (scrolling, zooming, Q E R F), which a gesture can't let go of. The action runs as its key would, with its panel or screen opened first, also with "Use hotkeys" off. When it can't run (another screen in front, a text field with the focus), nothing happens.
- **A force click is a click first.** The game has had the click by the time the Mac reports the force click.
- **"Trackpad controls" moved here** from the General pane. Unchecked, the other choices are grey. It is still also in the Caesar IV menu.
- The game's own actions now run their release part too when the menu or a gesture runs them: "Hide the panels" (U) acts when its key is let go (C, R).

### The checks (R)

In the saved city Caralis at 1280 × 800, as before. The test folders are `work/port/user-hk7-*` (ignored). Each choice was made through the pane's own control and its action, with the window hidden.

| What | Result |
|---|---|
| Defaults | A slide moved the map 50 points; with Option it tilted 20 degrees for 50 points |
| Slide, and slide with a key | Turn: turned 20 degrees, tilted 12. With Option set to Move: moved the map. Off: nothing. With Control or Shift as the key: that key turned the view, and Option then moved the map |
| Reverse, speeds | Turning and tilting each went the other way. 200% turned 40 degrees for the same slide; 50% tilted 6 instead of 12. Pinch by 1.2 at 200%: 1.43 |
| Pinch and twist off | Nothing; before that, a twist of 30 degrees turned 30 |
| Drag with a key | Option: turned 30 degrees. With Control as the key, Option-drag didn't turn, Control-drag did. No key: no turn |
| Double-tap | The well: opened its panel, then chose it. Pause and resume, also with "Use hotkeys" off. Hide the panels, and back. With the help in front: "not now" |
| Force click | Theater Access: opened the overlay menu, its sub-menu, then the overlay. Ratings: opened the advisors |
| Refused | A held action isn't in the menu. 900% as a speed |
| A list | With Slide off, a slide over the help text scrolled 3 lines |
| After a restart | All 13 lines were read back: no plain slide, Shift turned at 200% and reversed, double-tap paused. Restore Defaults brought back the defaults |
| Trackpad controls off (`TRACKPAD=0`) | The camera stayed as it was for a slide, a twist and an Option-drag, double-tap did nothing, and the pane was grey |
| `HEAPCHECK=1`, without the trace | All of the main run: no use after free or double free, to the end |
| The THREADS=1 build, which `play.sh` runs | Slides, a speed, double-tap, Restore Defaults |
| Pictures | `gestures`: the pane with choices changed, and grey; `settings`: General without its trackpad box |
| Your own `CaesarIV.ini` | The same checksum before and after |

**Not checked:** real fingers. AppKit can't make slides, pinches, twists, double-taps or force clicks, so the scripts start just after its events. Still to try on the MacBook:
- a double-tap (the Mac's "Smart zoom" must be on) and a force click, which the port hadn't listened for before;
- a slide with Shift held: the Mac may turn its up and down into sideways, as it does for a mouse wheel;
- how the speeds feel.

### Scripted input added (`port/main.m`)

- `gesture <name> = <value>` changes the pane's control: `gesture Slide = Turn`, `gesture Turn Speed = 200`, `gesture Smart Zoom = 11/828`.
- `gestures` writes a picture of the pane to `work/port/trackpad.png`; `gestures reset` presses Restore Defaults.
- `smartzoom` and `forceclick` act as a double-tap and a force click. `control 1` and `shift 1` hold those keys, as `option 1` does.
- `camera` logs where the view looks.
- The `trackpad` command switches a Mac setting that every run of the same program shares. Use `TRACKPAD=0` in runs side by side.

### What step 7 changes for the next steps

- **Step 8, by hand** has the three things above, the Game menu with the mouse, and the Keys pane's clicks.

## Decisions

Taken by you on 14 December 2026:

1. **Only the Mac's own interface.** The game's menus, screens and look stay as they are. Keys are mapped in the Settings window and the Game menu, nothing more.
2. **The map lives in `CaesarIV.ini`**, through the game's settings store (section 4). The fallback is a file of the port's own beside it, if step 0 finds the game drops entries it doesn't know.
3. **Defaults:** the game's own keys, plus the small set in section 4.
4. **Delete and Shift-Delete** start unbound if step 0 finds they remove soldiers without asking. Step 0 found they do, so they start unbound.
5. **A Game menu** with Command shortcuts is part of this plan (step 6).
6. **The Settings window** gets toolbar panes: General, Keys and Trackpad.

Taken by you on 15 December 2026, after step 2:

7. **Slow, Normal and Fast start unbound.** `-` and `=` step through the speeds, and the Game menu will have all three. Each can still be given a key in the Keys pane or `CaesarIV.ini`.

Taken by you on 15 December 2026, during step 3:

8. **Building has no default keys.** Roads, clear land, undo, the build menus and the buildings start unbound; section 4 had proposed X for roads, C for clear land and Z for undo. Each can still be given a key.

Taken by you on 17 December 2026, after step 4:

9. **The overlay menu keeps O**, as section 4 proposed.

Still to settle: whether the Game menu's Undo gets Command-Z. The other shortcuts are as section 4 proposed, and each can be changed in the Keys pane.

Chosen here unless you say otherwise: keys are stored by position, not by the letter printed on them; two keys per action; the scenario editor gets no new actions; extra mouse buttons and game controllers aren't in this plan.
