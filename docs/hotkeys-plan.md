# Plan: a full, optional hotkey map

Proposed 14 December 2026. Your decisions of the same day are in "Decisions" at the end. Each step still needs your go-ahead. No code was written for it.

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
- up to three modifier slots. 0x7FFF means none. 0xE0 and 0xE1 look like Control and Shift: Control-S is QuickSave and Shift-Delete kills the selected units;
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
| `` ` `` (held) | EnableMouseMovement | By its name, lets the mouse move the camera (to be checked) |
| Return, keypad Enter | DisplayChat | Chat, in online games |
| Delete, Shift-Delete | KillAllUnits, KillAllSelectedUnits | To be checked; see "Decisions", 4 |

On the empire map, Esc opens the options, F2 goes back to the city and F4 opens the chief advisor. The scenario editor has its own Esc, zoom, scroll, Home, save, load and Control keys. F9 and Print Screen take a picture on every screen.

### Known to the game but bound to no key (C)

- **AdminReport, PeopleReport, ResourcesReport**: the three report panels (`TReportButton`). These are ready for keys with no new code beyond the table.
- **TogglePerspective** (`EEUIEMGTogglePerspective`) and **ToggleUI** (`TToggleUIRender`, which by its name stops drawing the whole interface). Step 0 checks what each does.
- **FollowUnitNoWatchZoom**: the fourth way of following a walker.
- Nine developer views and counters (`ToggleDevMipmapView` and others). Not offered.

### Keys outside the table (C, to be confirmed in step 0)

- The classes `EEUIEHKSelectGroup`, `EEUIEHKCreateGroup`, `EEUIEHKAddSelectionToGroup` and `EEUIEHKUnitSelection` suggest keys for groups of soldiers, wired in the code rather than in the table, probably the digits.
- Text fields (a save's name, the governor's name, chat) take letters through Windows' character messages, not through the table.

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
2. **A key bound to a P, C or O action** on the screen in front is not passed to the game. The action is queued and runs at the city's next input step, on the game's thread. That step is the hook `port/trackpad.c` already has on `EEUIFMainGame`'s input read, where the trackpad moves the camera. A held action runs every frame until the key comes up.
3. **Everything else** passes to the game as today, where the rewritten table decides.

While a text field has the focus, nothing is caught: every key goes to the game as typed.

### The routes weighed

**T: the game's own table, rewritten.**
- **How:** after the game loads the table, the port replaces the bindings in memory with yours. It does so again on every change in the Settings window. Mac key codes become DirectInput codes; Control and Shift become 0xE0 and 0xE1 (and Option probably 0xE2).
- **Fallback, if the bindings in memory prove hard to replace:** the port writes its own `dbuihotkey.dat` into the save folder. The game reads it in place of its own, since the save folder lies over the game's folder and reads look there first (P). A change then waits for the next start.
- **Risk: low**, once the bindings' layout in memory is known. A wrong layout means wrong keys or a crash at a key press. It is guarded the way `trackpad.c` is: if the game isn't the version we know, the port keeps the game's own table and logs it.
- **Gains:** each key's meaning on each screen, held keys and typing all work as the game does them.
- **Test:** `INPUT="... key 80"` presses P. The log names the binding the game found. After a remap, the old key does nothing and the new one works.

**P: pressing the game's control.**
- **How:** the port finds the live control by its form and number, from the game's control table. It checks the control is shown and enabled. Then it calls the function a mouse click on it calls, which runs the control's events from `dbuicontrolevents.dat`. For a building, the port presses its menu's button, then the building's button a frame later.
- **Risk: medium.** One function has to be found for all buttons, plus whatever radio buttons and check boxes need (step 0). Pressing a button that isn't shown might confuse the game, so the port presses only what a player could click: shown, enabled, with its panel open. Locked buildings stay locked.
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

- `key <vk> [control] [shift] [option]`: a key with modifiers. Today `key` sends none.
- `hold <vk>` and `release <vk>`: a held key, for the camera.
- `do <action>`: runs an action through the dispatcher, as a key bound to it would.
- `bind <action> <key>`: changes the test's map through the same code the Keys pane uses.
- `keys`: a picture of the Keys pane, like `settings`.
- `TRACE=hotkeys`: logs each key, the action found, its route, and what changed: the game speed, the screen in front, the build tool and building type, the open panel, the overlay, the camera.

Tests set `PORT_USER` and `FPS=60`, as other scripted runs do. Each test then has its own `CaesarIV.ini`, so your map, saves and window size are never touched.

## 4. Storage and defaults

### Where the map is kept

**Decided: in the game's settings file, `CaesarIV.ini`**, through the game's own settings store, the way full screen and the game's size are kept today (`port/screen.m`).

- **The game itself never reads keys from that file**: its code reads them only from `dbuihotkey.dat`. So the port reads the map from the store when the game loads its table, and builds the game's table from it (route T). For the actions the game doesn't know (routes P, C and O), the port alone reads it.
- **One entry per action you changed**, in the file's own "name, tab, value" form, readable by hand. For example `Mac Key PauseGame` with `P, Pause`, or `Mac Key QuickSave` with `Control-S`. An action you cleared has an empty value. One you never touched has no entry and follows the defaults, including new defaults in later versions of the port. Actions the game knows use its name; the others use their form and control number, or the port's own name.
- **`Mac Keys`** with 0 turns the whole map off: the game's own table as shipped, and nothing caught by the port. `HOTKEYS=0` or `1` overrules it, as `TRACKPAD` does.
- **Keys are kept by position**, named as on a US keyboard, which is how the port sends keys to the game today. So W A S D stay together on any keyboard layout. The pane shows the letter of the layout in use.
- **The Trackpad pane's choices** are part of the map, kept the same way. The port's other options (trackpad controls on or off, 30 frames on battery, resting, the thinking rate) stay in NSUserDefaults, where they are now.
- **Written through the store, never into the file directly.** The game writes the whole file from its store whenever it saves its settings, so a direct edit would be undone. A change in the Settings window goes into the store, which writes the file, and the port rebuilds the game's table at once.

**Why the ini:** one place for the game's settings and its keys; it travels with the save folder, and with a player's folder when the installer comes; tests get their own with `PORT_USER`, so they never touch your map; and it is a text file you can read.

**To be checked in step 0 (item 5):**
- that the game keeps entries it doesn't know when it saves the file. A few odd entries in it, such as `Load` with `Game Name`, suggest it keeps whatever it read, but that isn't checked;
- what the game's own "Restore Defaults" button does to them;
- how to add a new name to the store and set a text value. So far the port only sets numbers, under names the game made itself.

**Fallback,** if the game drops entries it doesn't know: the port keeps the map in a file of its own beside it, `CaesarIV Keys.ini`, in the same form. It keeps the same advantages, as two files instead of one.

Export and import of a map as a file would be easy to add later. It isn't proposed now.

### Defaults (decided: the small set)

- **All the game's own keys stay**, so habits from Windows still work.
- **Second keys that a MacBook has**, for the game's keys it lacks: slower `-`, faster `=`.
- **A small set for the most used new actions**, on keys the game leaves free in the city: B C E F G H J K M N O Q R T V X Y Z, `-` `=` `;` `'` `/` `\`, and the digits if step 0 finds the soldiers' groups don't use them.

| Action | Proposed key |
|---|---|
| Slow, Normal, Fast | 1, 2, 3, if step 0 finds them free; otherwise chosen with you then |
| Turn left, right (held) | Q, E |
| Tilt up, down (held) | R, F |
| Roads | X |
| Clear land | C |
| Undo | Z |
| Overlay menu | O |

Every other action starts unbound.

**One exception to keeping the game's keys:** Delete (KillAllUnits) and Shift-Delete (KillAllSelectedUnits) start unbound if step 0 finds they remove soldiers without asking. Delete is fn-Backspace on the MacBook, easy to hit by mistake. Both stay mappable.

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
- Changed rows are marked. Right-clicking a row offers "Reset to Default" and "Clear". **"Restore Defaults"** at the bottom resets all, after asking.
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

**Step 0. Research, reading only (1 to 2 days, E).** To be found and written down as named addresses, the way `trackpad.c` names its own:

1. **The bindings in memory:** where the game keeps them after loading, their layout, and whether it reads the file only once. Also how a key press finds a binding (screen, modifiers, held keys), and whether bindings are skipped while a text field has the focus.
2. **The keys outside the table:** the soldiers' groups, and what TogglePerspective, ToggleUI, EnableMouseMovement and KillAllUnits do.
3. **Pressing a control:** how a click finds its form and control, and what it calls on a button, a radio button (the speed buttons) and a check box. Also how to find a live control from its form and number, and whether it is shown and enabled.
4. **The state that the dispatcher and the checks read:** the screen in front, an open dialog (`trackpad.c` reads one already), a text field with the focus, the game speed, the build tool and its building type, the open build panel, the overlay shown.
5. **The settings store, for the map:** whether the game keeps entries it doesn't know when it writes `CaesarIV.ini`, and what its "Restore Defaults" does to them. Also how to add a new name to the store and get and set a text value.

*Check:* a `TRACE=hotkeys` that only logs. Each press of one of the game's keys names the binding the game found. Each click names the form and control under it, and what a press would be called with. Run in a test city, the game's keys pressed one by one and one button of each kind clicked. Behaviour doesn't change: the run's pictures match those of a run without the trace. For item 5, a test run (`PORT_USER`) sets a `Mac Key` entry through the store, changes a setting in the game's own Settings screen and presses its "Restore Defaults". The test's `CaesarIV.ini` shows what became of the entry.

**Step 1. The action list and the dispatcher, no new keys (1 to 2 days).** `port/hotkeys.c` holds:

- the list of actions: route T actions written in the code, route P actions built from the game's control table at start;
- the map, from the defaults and the `Mac Key` entries in the game's settings store;
- the game's table, rewritten from the map;
- the new scripted input.

*Check:* with the defaults, every game key does what it did, and the step 0 run gives the same log and pictures. With a test's `CaesarIV.ini` moving Pause from P to K, P does nothing and K pauses. With `Mac Keys` at 0, the game's table is untouched.

**Step 2. Speed and camera (1 day).** Slow, Normal, Fast and Pause by pressing the buttons; turning and tilting held, through the camera functions; the `-` and `=` second keys.

*Check:* each speed key gives the same log line and the same picture of the speed buttons as a click on them. The game speed reads 25, 100 or 300 (the settings file's values), or 0 when paused. Checked at 1280 × 800 and at a second size. Holding Q for a second turns by the set rate. Tilting stops at the game's limits. Both work while the game is paused.

**Step 3. Building (2 to 3 days).** The 16 build buttons and each building.

*Check:* a coverage run in a test city presses every build key in turn, with Esc between them. The log shows the build tool and building type each time, and names any key that did nothing. Locked buildings log "locked" and change nothing. A picture shows the building's outline under the pointer. Placing with a click after the key works and costs the same as through the menu.

**Step 4. Overlays, advisors, reports, panels and saving (2 days).**

*Check:* the same coverage run for these. The log shows the overlay, form or panel in front after each key, and Esc closes it as after a click. Quick save writes a save in the test's folder.

**Step 5. The Keys pane, and the Settings window's move into panes (2 to 3 days).**

*Check:*
- Pictures of each pane (`keys`).
- `bind` through the recorder's code: a remapped key works at once, without a restart. A conflict asks, and a Command chord is refused.
- "Restore Defaults" brings back the defaults and removes every `Mac Key` entry.
- The map survives a restart and a save of the game's own settings.
- Your own `CaesarIV.ini` is the same before and after the test runs.

**Step 6. The Game menu (1 day).**

*Check:* each item does what its key does, with the same log line. The menu shows the keys from the map and follows a remap at once. The tick follows the speed, whether changed by key, menu or click. Command-S quick saves into the test's folder. Items are greyed out on the empire map and with a dialog open. Typing a letter in the Settings window's search field sets off nothing.

**Step 7. The Trackpad pane (1 day).**

*Check:* scripted slides, pinches and twists under each choice. Smart zoom and force click are scripted the way `slide` is, since AppKit can't make gesture events. Then a check by hand on the MacBook.

**Step 8. By hand.** You play a session with only the MacBook's keyboard and trackpad. The actions you missed or found clumsy decide the final defaults.

**In all: about 11 to 14 working days (E).** Steps 2 to 4 depend on step 0's answer for route P. If no press function can be found, those steps use P′ and take about a day longer each, for the visibility checks and moving the pointer back.

## Decisions

Taken by you on 14 December 2026:

1. **Only the Mac's own interface.** The game's menus, screens and look stay as they are. Keys are mapped in the Settings window and the Game menu, nothing more.
2. **The map lives in `CaesarIV.ini`**, through the game's settings store (section 4). The fallback is a file of the port's own beside it, if step 0 finds the game drops entries it doesn't know.
3. **Defaults:** the game's own keys, plus the small set in section 4.
4. **Delete and Shift-Delete** start unbound if step 0 finds they remove soldiers without asking.
5. **A Game menu** with Command shortcuts is part of this plan (step 6).
6. **The Settings window** gets toolbar panes: General, Keys and Trackpad.

Still to settle when we get there: the digits for the speeds (after step 0), and the Game menu's Command shortcuts as proposed in section 4.

Chosen here unless you say otherwise: keys are stored by position, not by the letter printed on them; two keys per action; the scenario editor gets no new actions; extra mouse buttons and game controllers aren't in this plan.
