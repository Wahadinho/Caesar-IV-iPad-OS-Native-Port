// The Settings window, Command-comma: the port's own options, apart from the game's, in two panes chosen in its toolbar.
// General: full screen, the game's size, the trackpad, power. Keys: every action of the key map (docs/hotkeys-plan.md),
// its keys recorded by typing them. The window lives on AppKit's thread, which is also the game's (main.m's pump hands
// its events to AppKit), so the Keys pane reads and changes the map in hotkeys.c directly.
#import <AppKit/AppKit.h>
#include "port.h"
extern char port_root[];

static NSWindow *settings; static NSView *general, *keys; static NSString *pane = @"General";
static NSButton *trackpad_box, *battery_box, *rest_box, *full_box; static NSPopUpButton *think_menu, *size_menu; static NSTextField *size_note;
static const int THINK_RATES[] = { 20, 30, 60 };

// ---- General
static NSTextField *note(NSString *s, CGFloat width) {
    NSTextField *t = [NSTextField wrappingLabelWithString:s]; t.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize]; t.textColor = NSColor.secondaryLabelColor; t.preferredMaxLayoutWidth = width; return t;
}
static NSView *setting(NSButton *box, NSString *text) {      // a checkbox with a note under it
    NSStackView *n = [NSStackView stackViewWithViews:@[note(text, 300)]]; n.edgeInsets = NSEdgeInsetsMake(0, 20, 0, 0);
    NSStackView *v = [NSStackView stackViewWithViews:@[box, n]]; v.orientation = NSUserInterfaceLayoutOrientationVertical; v.alignment = NSLayoutAttributeLeading; v.spacing = 4; return v;
}
// The game's size: every size the screen shows with its own pixels; the game's setting has the tick, and the size that
// fills the screen in full screen says "best". Written to the game's settings, so it takes effect at the next start.
// The same items fill the General pane's menu and View > Game Size; the item with the tick is returned.
NSMenuItem *port_fill_sizes(NSMenu *m, id target, SEL action) {
    [m removeAllItems]; NSMenuItem *ticked = nil;
    int s[97][2], n = port_screen_sizes(s, 96), bw, bh, cw = 0, ch = 0, dw, dh; port_best_size(&bw, &bh);
    int have = port_game_setting("Game Window Width", &cw) && port_game_setting("Game Window Height", &ch), at = n;
    for (int i = 0; i < n; i++) if (s[i][0] == cw && s[i][1] == ch) at = -1;
    if (have && at == n) { while (at > 0 && (s[at - 1][0] > cw || (s[at - 1][0] == cw && s[at - 1][1] > ch))) s[at][0] = s[at - 1][0], s[at][1] = s[at - 1][1], at--; s[at][0] = cw, s[at][1] = ch, n++; }   // a size of its own, kept in order
    for (int i = 0; i < n; i++) {
        NSMenuItem *it = [m addItemWithTitle:[NSString stringWithFormat:@"%d × %d%@", s[i][0], s[i][1], s[i][0] == bw && s[i][1] == bh ? @"  — best" : @""] action:action keyEquivalent:@""];
        it.target = target; it.representedObject = @[@(s[i][0]), @(s[i][1])]; if (have && s[i][0] == cw && s[i][1] == ch) ticked = it;
    }
    [m addItem:NSMenuItem.separatorItem]; port_game_size_default(&dw, &dh);
    NSMenuItem *d = [m addItemWithTitle:dw > 0 && dh > 0 ? [NSString stringWithFormat:@"Game's default size (%d × %d)", dw, dh] : @"Game's default size" action:action keyEquivalent:@""]; d.target = target; d.representedObject = @"default";
    return ticked;
}
static void size_items(void) {
    int cw = 0, ch = 0, nw, nh, have = port_game_setting("Game Window Width", &cw) && port_game_setting("Game Window Height", &ch);
    [size_menu selectItem:port_fill_sizes(size_menu.menu, size_menu.target, @selector(chooseSizeItem:))];
    port_game_size_now(&nw, &nh);
    size_note.stringValue = have && nw > 0 && (nw != cw || nh != ch) ? [NSString stringWithFormat:@"The game runs at %d × %d until it starts again. Sizes this screen shows with its own pixels; \"best\" fills it in full screen.", nw, nh]
        : @"A new size takes effect when the game starts again. Sizes this screen shows with its own pixels; \"best\" fills it in full screen.";
}
void port_choose_size(int w, int h) {          // w = 0: the game's default
    if (!w) port_game_size_default(&w, &h);
    if (w > 0 && h > 0 && port_set_game_setting("Game Window Width", w) && port_set_game_setting("Game Window Height", h)) return;
    port_log("game size %d x %d: the game's settings aren't ready, not kept", w, h);
}
static NSView *make_general(id target) {
    full_box = [NSButton checkboxWithTitle:@"Full screen" target:target action:@selector(toggleFullScreen:)];
    size_menu = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO]; size_menu.target = target;      // its items carry the action
    NSStackView *size = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:@"Game size"], size_menu]];
    size_note = note(@"", 320);
    NSStackView *sizing = [NSStackView stackViewWithViews:@[size, size_note]]; sizing.orientation = NSUserInterfaceLayoutOrientationVertical; sizing.alignment = NSLayoutAttributeLeading; sizing.spacing = 4;
    trackpad_box = [NSButton checkboxWithTitle:@"Trackpad controls" target:target action:@selector(switchTrackpad:)];
    battery_box = [NSButton checkboxWithTitle:@"30 frames a second on battery" target:target action:@selector(switchBattery30:)];
    rest_box = [NSButton checkboxWithTitle:@"Rest while paused" target:target action:@selector(switchRest:)];
    think_menu = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [think_menu addItemsWithTitles:@[@"20 frames a second", @"30 frames a second", @"60 frames a second"]]; think_menu.target = target; think_menu.action = @selector(switchThinkRate:);
    NSStackView *think = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:@"People think as the game did at"], think_menu]];
    NSTextField *tn = note(@"How often the city's people decide what to do next. Less often gives more frames in big cities. Where a city is too big for that, thinking gets half of the time and its people think less often, but never less often than the game itself would.", 320);
    NSStackView *thinking = [NSStackView stackViewWithViews:@[think, tn]]; thinking.orientation = NSUserInterfaceLayoutOrientationVertical; thinking.alignment = NSLayoutAttributeLeading; thinking.spacing = 4;
    NSStackView *all = [NSStackView stackViewWithViews:@[setting(full_box, @"Also the green button, Control-Command-F and View > Enter Full Screen. The picture fills the screen below the camera notch. Kept in the game's settings."), sizing,
        setting(trackpad_box, @"Slide two fingers to move the map, pinch to zoom and twist to turn. Hold Option while sliding to tilt."),
        setting(battery_box, @"Uses less power and keeps the Mac cooler. While the map moves, the game still runs at 60. Unchecked, it always runs at 60."),
        setting(rest_box, @"While the game is paused and nothing moves for a second, the picture doesn't change, so the game draws only 5 frames a second. Any input wakes it at once."), thinking]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical; all.alignment = NSLayoutAttributeLeading; all.spacing = 16; all.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    for (NSView *a in all.arrangedSubviews) [a.trailingAnchor constraintLessThanOrEqualToAnchor:all.trailingAnchor constant:-20].active = YES;     // a leading stack keeps no right margin of its own
    return all;
}

// ---- Keys
enum { MAX_ROWS = 600 };
static struct port_key_row rows[MAX_ROWS]; static int n_rows;
static NSOutlineView *list; static NSSearchField *search; static NSButton *use_box; static NSTextField *status, *use_note;
static int rec_action = -1, rec_slot; static unsigned rec_modifier, rec_other;   // the key cell recording; a modifier pressed alone so far
@interface KeyItem : NSObject @property int row; @property NSMutableArray<KeyItem *> *kids; @end
@implementation KeyItem @end
static NSMutableArray<KeyItem *> *tree;
static void say(NSString *s) { status.stringValue = s ? s : @""; if (s.length) port_log("settings: Keys pane: %s", s.UTF8String); }
static NSString *str(const char *s) { return [NSString stringWithUTF8String:s] ?: @""; }
static BOOL matches(int r, NSString *q) {
    if (!q.length) return YES;
    NSStringCompareOptions o = NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch;
    if ([str(rows[r].title) rangeOfString:q options:o].location != NSNotFound) return YES;
    for (int k = 0; k < 3; k++) if (rows[r].keys[k][0] && [str(rows[r].keys[k]) compare:q options:o] == NSOrderedSame) return YES;     // a key's name, whole: "F" finds F, not Fast
    return NO;
}
static void build_tree(void) {                 // the rows as groups, actions and a menu's own, less those the search leaves out
    n_rows = port_hotkeys_pane(rows, MAX_ROWS); tree = [NSMutableArray new];
    NSString *q = [search.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    KeyItem *group = nil, *parent = nil;
    for (int r = 0; r < n_rows; r++) {
        KeyItem *it = [KeyItem new]; it.row = r; it.kids = [NSMutableArray new];
        if (rows[r].action < 0) { group = it; parent = nil; [tree addObject:it]; continue; }
        if (rows[r].depth == 0) { parent = it; [group.kids addObject:it]; } else [parent.kids addObject:it];
    }
    if (!q.length) return;
    for (KeyItem *g in tree.copy) {
        BOOL whole = matches(g.row, q);        // a group's own name keeps all of it
        for (KeyItem *a in g.kids.copy) {
            BOOL keep = whole || matches(a.row, q);
            for (KeyItem *c in a.kids.copy) if (!whole && !keep && !matches(c.row, q)) [a.kids removeObject:c];
            if (!keep && !a.kids.count) [g.kids removeObject:a];
        }
        if (!g.kids.count) [tree removeObject:g];
    }
}
static void refresh(void) {                    // after any change: the list again, keeping what was open
    if (!list) return;
    NSMutableSet *open = [NSMutableSet new]; for (NSInteger i = 0; i < list.numberOfRows; i++) { KeyItem *it = [list itemAtRow:i]; if ([list isItemExpanded:it]) [open addObject:str(rows[it.row].action < 0 ? rows[it.row].title : rows[it.row].name)]; }
    BOOL first = !tree; build_tree(); [list reloadData];
    BOOL searching = search.stringValue.length > 0;
    for (KeyItem *g in tree) {
        if (first || searching || [open containsObject:str(rows[g.row].title)]) [list expandItem:g];
        for (KeyItem *a in g.kids) if (searching || [open containsObject:str(rows[a.row].name)]) [list expandItem:a];
    }
    use_box.state = port_hotkeys_enabled() ? NSControlStateValueOn : NSControlStateValueOff; use_box.enabled = port_hotkeys_ready();
    use_note.stringValue = !port_hotkeys_ready() ? @"The game's keys aren't loaded yet." : getenv("HOTKEYS") ? @"HOTKEYS, set for this run, overrules this box." :
        @"Unchecked, the game's own keys work as shipped, and none of these.";
}
static int recorded(int action, int slot, NSString *key, int command, int answer);
@interface KeysController : NSObject <NSOutlineViewDataSource, NSOutlineViewDelegate, NSSearchFieldDelegate, NSMenuDelegate> @end
static KeysController *controller;
@implementation KeysController
- (NSInteger)outlineView:(NSOutlineView *)v numberOfChildrenOfItem:(KeyItem *)it { return it ? it.kids.count : tree.count; }
- (id)outlineView:(NSOutlineView *)v child:(NSInteger)i ofItem:(KeyItem *)it { return it ? it.kids[i] : tree[i]; }
- (BOOL)outlineView:(NSOutlineView *)v isItemExpandable:(KeyItem *)it { return it.kids.count > 0; }
- (BOOL)outlineView:(NSOutlineView *)v isGroupItem:(KeyItem *)it { return rows[it.row].action < 0; }
- (BOOL)outlineView:(NSOutlineView *)v shouldSelectItem:(KeyItem *)it { return rows[it.row].action >= 0; }
- (NSView *)outlineView:(NSOutlineView *)v viewForTableColumn:(NSTableColumn *)col item:(KeyItem *)it {
    const struct port_key_row *r = &rows[it.row];
    if (r->action < 0) {                       // a group's title, across the columns
        if (col && col != v.tableColumns[0]) return nil;
        NSTextField *t = [NSTextField labelWithString:str(r->title)]; t.font = [NSFont boldSystemFontOfSize:NSFont.systemFontSize]; return t;
    }
    if (col == v.tableColumns[0]) {
        NSString *t = str(r->title); if (r->locked) t = [t stringByAppendingString:@" — locked in this scenario"];
        NSTextField *f = [NSTextField labelWithString:r->changed ? [@"• " stringByAppendingString:t] : t]; f.lineBreakMode = NSLineBreakByTruncatingTail;
        f.textColor = r->locked ? NSColor.secondaryLabelColor : NSColor.labelColor; f.toolTip = r->changed ? @"Changed from its default" : nil; return f;
    }
    int slot = col == v.tableColumns[1] ? 0 : col == v.tableColumns[2] ? 1 : 2; if (slot == 2 && !r->menu) return nil;      // only the Game menu's items have a shortcut there
    int recording = rec_action == r->action && rec_slot == slot;
    NSString *k = recording ? @"Type a key…" : r->keys[slot][0] ? str(r->keys[slot]) : @"—";
    NSButton *b = [NSButton buttonWithTitle:k target:self action:@selector(record:)]; b.bezelStyle = NSBezelStyleRecessed; b.showsBorderOnlyWhileMouseInside = !recording;
    b.tag = r->action * 3 + slot; [b setButtonType:NSButtonTypePushOnPushOff]; b.state = recording ? NSControlStateValueOn : NSControlStateValueOff;
    b.toolTip = slot == 2 ? @"The Game menu's shortcut. Click, then type a key with Command. Esc cancels." : @"Click, then type the key. Esc cancels.";
    NSButton *x = [NSButton buttonWithTitle:@"×" target:self action:@selector(clear:)]; x.bordered = NO; x.tag = b.tag; x.hidden = !r->keys[slot][0] || recording; x.toolTip = @"No key";
    NSStackView *s = [NSStackView stackViewWithViews:@[b, x]]; s.spacing = 2; return s;
}
- (void)record:(NSButton *)b {
    int action = (int)b.tag / 3, slot = (int)b.tag % 3;
    if (rec_action == action && rec_slot == slot) { rec_action = -1; say(nil); refresh(); return; }
    if (!port_hotkeys_ready()) { say(@"The game's keys aren't loaded yet."); refresh(); return; }
    rec_action = action, rec_slot = slot, rec_modifier = rec_other = 0; say(slot == 2 ? @"Type the key with Command. Esc cancels." : @"Type the key, with Control, Shift or Option if you like. Esc cancels."); refresh();
}
- (void)clear:(NSButton *)b { char who[200]; rec_action = -1; port_hotkeys_record((int)b.tag / 3, (int)b.tag % 3, "", 0, who, sizeof who); say(nil); refresh(); }
- (void)controlTextDidChange:(NSNotification *)n { refresh(); }
- (void)useKeys:(NSButton *)b { port_hotkeys_enable(b.state == NSControlStateValueOn); refresh(); }
- (void)menuNeedsUpdate:(NSMenu *)m {          // right-click on a row
    [m removeAllItems]; KeyItem *it = list.clickedRow >= 0 ? [list itemAtRow:list.clickedRow] : nil;
    if (!it || rows[it.row].action < 0) return;
    [m addItemWithTitle:@"Reset to Default" action:@selector(resetRow:) keyEquivalent:@""].target = self; m.itemArray.lastObject.tag = rows[it.row].action;
    [m addItemWithTitle:@"Clear" action:@selector(clearRow:) keyEquivalent:@""].target = self; m.itemArray.lastObject.tag = rows[it.row].action;
}
- (void)resetRow:(NSMenuItem *)i { port_hotkeys_reset((int)i.tag); refresh(); }
- (void)clearRow:(NSMenuItem *)i { char who[200]; for (int r = 0; r < n_rows; r++) if (rows[r].action == i.tag && rows[r].menu) { port_hotkeys_record((int)i.tag, 2, "", 0, who, sizeof who); break; } port_hotkeys_record((int)i.tag, 1, "", 0, who, sizeof who); port_hotkeys_record((int)i.tag, 0, "", 0, who, sizeof who); refresh(); }
- (void)restoreAll:(id)s {
    NSAlert *a = [NSAlert new]; a.messageText = @"Restore every key to its default?"; a.informativeText = @"Every action gets its default keys back, and the keys you changed are forgotten.";
    [a addButtonWithTitle:@"Restore Defaults"]; [a addButtonWithTitle:@"Cancel"];
    [a beginSheetModalForWindow:settings completionHandler:^(NSModalResponse r) { if (r == NSAlertFirstButtonReturn) { port_hotkeys_restore_all(); say(@"Every key is back to its default."); refresh(); } }];
}
@end
static NSView *make_keys(void) {
    controller = [KeysController new];
    use_box = [NSButton checkboxWithTitle:@"Use hotkeys" target:controller action:@selector(useKeys:)]; use_note = note(@"", 520);
    search = [NSSearchField new]; search.placeholderString = @"Action or key"; search.delegate = controller; [search.widthAnchor constraintEqualToConstant:220].active = YES;
    NSStackView *top = [NSStackView stackViewWithViews:@[use_box, [NSView new], search]]; top.distribution = NSStackViewDistributionFill;
    list = [NSOutlineView new]; list.dataSource = controller; list.delegate = controller; list.headerView = [NSTableHeaderView new];
    list.rowSizeStyle = NSTableViewRowSizeStyleDefault; list.style = NSTableViewStyleFullWidth; list.usesAlternatingRowBackgroundColors = YES; list.floatsGroupRows = NO;
    NSString *titles[4] = { @"Action", @"Key", @"Second key", @"Game menu" }; CGFloat widths[4] = { 300, 125, 125, 200 };
    for (int i = 0; i < 4; i++) { NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:titles[i]]; c.title = titles[i]; c.width = widths[i]; [list addTableColumn:c]; }
    list.outlineTableColumn = list.tableColumns[0];
    list.menu = [NSMenu new]; list.menu.delegate = controller;
    NSScrollView *scroll = [NSScrollView new]; scroll.documentView = list; scroll.hasVerticalScroller = YES; scroll.borderType = NSBezelBorder;
    [scroll.widthAnchor constraintEqualToConstant:780].active = YES; [scroll.heightAnchor constraintEqualToConstant:420].active = YES;
    status = note(@"", 520); status.textColor = NSColor.labelColor;
    NSButton *restore = [NSButton buttonWithTitle:@"Restore Defaults…" target:controller action:@selector(restoreAll:)];
    NSStackView *bottom = [NSStackView stackViewWithViews:@[status, [NSView new], restore]];
    NSTextField *help = note(@"Click a key to record a new one: type it, with Control, Shift or Option if you like; a modifier pressed and let go alone is taken as it is. Esc cancels. The Game menu's items can also have a shortcut with Command, in the last column. Right-click a row to reset or clear it. Keys are kept by their place on the keyboard, and kept in the game's settings.", 760);
    NSStackView *all = [NSStackView stackViewWithViews:@[top, use_note, scroll, help, bottom]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical; all.alignment = NSLayoutAttributeLeading; all.spacing = 8; all.edgeInsets = NSEdgeInsetsMake(16, 20, 16, 20);
    for (NSView *v in @[top, bottom]) [v.widthAnchor constraintEqualToAnchor:scroll.widthAnchor].active = YES;
    refresh(); return all;
}
// A recorded key: refused if it is a Command chord or a key the game doesn't have; when another action on the same screen has
// it, asked (answer -1, a sheet) or answered (0 keep, 1 take, from a script). The recorder and INPUT's "record" both end here.
static int recorded(int action, int slot, NSString *key, int command, int answer) {
    rec_action = -1; char who[200] = "";
    if (command && slot != 2) { say(@"Command chords belong to the menu bar, so they can't be keys here. The Game menu's items take one in the last column."); refresh(); return 0; }
    if (!command && slot == 2 && key) { say(@"A shortcut in the Game menu needs Command."); refresh(); return 0; }
    if (command && key) key = [@"Command-" stringByAppendingString:key];
    if (!key) { say(@"The game has no such key."); refresh(); return 0; }
    int r = port_hotkeys_record(action, slot, key.UTF8String, answer, who, sizeof who);
    if (r == 0) say([NSString stringWithFormat:@"Not changed: %s.", who]);
    else if (r == 1) say(nil);
    else if (answer < 0 && settings.visible) {
        NSAlert *a = [NSAlert new]; a.messageText = [NSString stringWithFormat:@"%@ is already the key of “%s”.", key, who];
        a.informativeText = slot == 2 ? @"Each shortcut can belong to one item of the Game menu. Take it from that one? It then has none." : @"An action on the same screen can have each key only once. Take the key from it? It then has one key fewer."; [a addButtonWithTitle:@"Take It"]; [a addButtonWithTitle:@"Cancel"];
        [a beginSheetModalForWindow:settings completionHandler:^(NSModalResponse m) { char w[200]; port_hotkeys_record(action, slot, key.UTF8String, m == NSAlertFirstButtonReturn, w, sizeof w); refresh(); }];
    } else if (answer < 0) say([NSString stringWithFormat:@"%@ is already the key of “%s”: would ask whether to take it.", key, who]);
    refresh(); return r;
}
static int scripted;                            // INPUT's "typekey": the recorder gets events while the window stays hidden
int port_settings_key_event(NSEvent *e) {      // main.m's pump, for the Settings window's events: 1 if the recorder took it
    if (rec_action < 0 || (!settings.visible && !scripted)) return 0;
    unsigned f = (unsigned)e.modifierFlags; int ctrl = (f & NSEventModifierFlagControl) != 0, shift = (f & NSEventModifierFlagShift) != 0, opt = (f & NSEventModifierFlagOption) != 0;
    if (e.type == NSEventTypeKeyDown) {
        rec_other = 1; if (e.isARepeat) return 1;
        if (e.keyCode == 53 && !(f & (NSEventModifierFlagControl | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagCommand))) { rec_action = -1; say(@"Not changed."); refresh(); return 1; }
        unsigned vk = port_vk_of(e.keyCode);
        if (f & NSEventModifierFlagCommand) {  // a menu's shortcut goes by the letter in the Mac's layout, not by the key's place
            NSString *c = [e charactersByApplyingModifiers:NSEventModifierFlagCommand].uppercaseString; unichar u = c.length == 1 ? [c characterAtIndex:0] : 0; if ((u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9')) vk = u;
        }
        char name[48]; const char *k = port_hotkeys_name_key(vk, ctrl, shift, opt, name, sizeof name);
        recorded(rec_action, rec_slot, k ? str(k) : nil, (f & NSEventModifierFlagCommand) != 0, -1); return 1;
    }
    if (e.type == NSEventTypeKeyUp) return 1;
    if (e.type == NSEventTypeFlagsChanged) {   // a modifier alone: down with nothing else, then up
        static const struct { unsigned short code; unsigned dik; } MOD[] = { { 59, 0x1D }, { 62, 0x9D }, { 56, 0x2A }, { 60, 0x36 }, { 58, 0x38 }, { 61, 0xB8 } };
        unsigned dik = 0; for (int i = 0; i < 6; i++) if (MOD[i].code == e.keyCode) dik = MOD[i].dik;
        int down = ctrl + shift + opt;
        if (dik && down == 1 && !rec_modifier) rec_modifier = dik, rec_other = 0;
        else if (!down && rec_modifier && !rec_other) { char name[48]; const char *k = port_hotkeys_name_modifier(rec_modifier, name, sizeof name); rec_modifier = 0; recorded(rec_action, rec_slot, k ? str(k) : nil, 0, -1); }
        else if (!down) rec_modifier = 0;
        else if (down > 1) rec_other = 1;
        return 1;
    }
    return 0;
}

// ---- the window
@interface SettingsToolbar : NSObject <NSToolbarDelegate> @end
@implementation SettingsToolbar
- (NSArray *)toolbarDefaultItemIdentifiers:(NSToolbar *)t { return @[@"General", @"Keys"]; }
- (NSArray *)toolbarAllowedItemIdentifiers:(NSToolbar *)t { return @[@"General", @"Keys"]; }
- (NSArray *)toolbarSelectableItemIdentifiers:(NSToolbar *)t { return @[@"General", @"Keys"]; }
- (NSToolbarItem *)toolbar:(NSToolbar *)t itemForItemIdentifier:(NSString *)i willBeInsertedIntoToolbar:(BOOL)f {
    NSToolbarItem *it = [[NSToolbarItem alloc] initWithItemIdentifier:i]; it.label = i; it.target = self; it.action = @selector(choose:);
    it.image = [NSImage imageWithSystemSymbolName:[i isEqual:@"Keys"] ? @"keyboard" : @"gearshape" accessibilityDescription:i]; return it;
}
- (void)choose:(NSToolbarItem *)i { port_settings_pane(i.itemIdentifier.UTF8String); }
@end
static SettingsToolbar *bar;
static void make_settings(id target) {
    if (settings) return;
    general = make_general(target); keys = make_keys(); bar = [SettingsToolbar new];
    settings = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 360, 160) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    settings.releasedWhenClosed = NO; settings.toolbarStyle = NSWindowToolbarStylePreference;
    NSToolbar *t = [[NSToolbar alloc] initWithIdentifier:@"Settings"]; t.delegate = bar; t.displayMode = NSToolbarDisplayModeIconAndLabel; settings.toolbar = t;
    port_settings_pane("General"); [settings center];
}
void port_settings_pane(const char *name) {    // General or Keys
    if (!settings) return;
    pane = !strcmp(name, "Keys") ? @"Keys" : @"General"; NSView *v = [pane isEqual:@"Keys"] ? keys : general;
    if (settings.contentView == v) return;
    rec_action = -1; settings.contentView = v; settings.toolbar.selectedItemIdentifier = pane; settings.title = pane;
    if ([pane isEqual:@"Keys"]) refresh(); else port_settings_state();
    NSRect f = settings.frame; [v layoutSubtreeIfNeeded]; NSSize s = v.fittingSize; [settings setContentSize:s];          // the frame grows by the toolbar too
    NSRect g = settings.frame; g.origin = NSMakePoint(f.origin.x, NSMaxY(f) - g.size.height); [settings setFrame:g display:YES animate:settings.visible];      // its top stays put
}
void port_settings_state(void) {
    if (!settings) return;
    int can = 0, full = port_full_screen_state(&can);
    full_box.state = full ? NSControlStateValueOn : NSControlStateValueOff; full_box.enabled = can; size_items();
    trackpad_box.state = port_trackpad_on() ? NSControlStateValueOn : NSControlStateValueOff; battery_box.state = port_battery30_on() ? NSControlStateValueOn : NSControlStateValueOff;
    rest_box.state = port_rest_rate() > 0 ? NSControlStateValueOn : NSControlStateValueOff;
    for (int i = 0; i < 3; i++) if (THINK_RATES[i] == port_think_rate()) [think_menu selectItemAtIndex:i];
    if (keys && settings.contentView == keys) refresh();
}
void port_settings_show(id target) { make_settings(target); port_settings_state(); [settings makeKeyAndOrderFront:nil]; }
NSWindow *port_settings_window(void) { return settings; }
NSMenu *port_settings_size_menu(id target) { make_settings(target); port_settings_state(); return size_menu.menu; }
void port_settings_log_sizes(id target) { make_settings(target); port_settings_state(); for (NSMenuItem *i in size_menu.itemArray) if (!i.separatorItem) port_log("size menu: %s%s", i == size_menu.selectedItem ? "[tick] " : "", i.title.UTF8String); }
int port_settings_think_rate_at(int i) { return i >= 0 && i < 3 ? THINK_RATES[i] : 30; }

// ---- tests (INPUT in main.m): pictures of a pane, and the Keys pane's changes as its controls make them
void port_settings_picture(id target, const char *which, const char *search_for) {      // work/port/settings.png or keys.png, without showing the window
    make_settings(target); port_settings_pane(which); port_settings_state();
    if (!strcmp(which, "Keys")) { search.stringValue = search_for ? str(search_for) : @""; refresh(); }
    NSView *v = settings.contentView.superview ?: settings.contentView; [v layoutSubtreeIfNeeded];       // the window's frame: its toolbar too
    NSBitmapImageRep *r = [v bitmapImageRepForCachingDisplayInRect:v.bounds]; [v cacheDisplayInRect:v.bounds toBitmapImageRep:r];
    NSBitmapImageRep *out = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:r.pixelsWide pixelsHigh:r.pixelsHigh bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];          // on the window's own background, in its light or dark appearance
    [NSGraphicsContext saveGraphicsState]; NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:out];
    [settings.effectiveAppearance performAsCurrentDrawingAppearance:^{ [NSColor.windowBackgroundColor setFill]; NSRectFill(NSMakeRect(0, 0, r.pixelsWide, r.pixelsHigh)); }];
    [r drawInRect:NSMakeRect(0, 0, r.pixelsWide, r.pixelsHigh) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    [NSGraphicsContext restoreGraphicsState]; r = out;
    NSString *path = [NSString stringWithFormat:@"%s/work/port/%s.png", port_root, !strcmp(which, "Keys") ? "keys" : "settings"];
    [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
    port_log("settings: picture of the %s pane%s%s in %s", which, search_for && *search_for ? ", searching for " : "", search_for ? search_for : "", path.UTF8String);
    if (!strcmp(which, "Keys")) {              // what the list holds, for the test's log
        int actions = 0, changed = 0, locked = 0; for (int r = 0; r < n_rows; r++) if (rows[r].action >= 0) { actions++; changed += rows[r].changed; if (rows[r].locked) locked++, port_log("settings: Keys pane: locked: %s (%s)", rows[r].title, rows[r].name); }
        port_log("settings: Keys pane: %d rows, %d actions, %d changed, %d locked; %s", n_rows, actions, changed, locked, port_hotkeys_enabled() ? "hotkeys on" : "hotkeys off");
    }
    if (search_for) { search.stringValue = @""; refresh(); }
}
// "record PauseGame 1 K take": the action, its first (1) or second (2) key or its Game menu shortcut (3), the key as named in CaesarIV.ini ("Control-S",
// "Left Control", "Command-K" for a Command chord), and the answer if another action has it (take or keep; none: as if asked).
// "restore" is Restore Defaults, answered yes; "usekeys 0" the box; "resetkey PauseGame" and "clearkey PauseGame 1" the row's menu.
void port_settings_script(id target, const char *word, const char *rest) {
    make_settings(target); char a[64] = "", k[64] = "", ans[16] = ""; int slot = 1;
    if (!strcmp(word, "record")) {
        sscanf(rest, "%63s %d %63s %15s", a, &slot, k, ans); for (char *u = k; *u; u++) if (*u == '_') *u = ' ';     // "Left_Control" for a name with a space
        int action = port_hotkeys_find(a), command = !strncasecmp(k, "Command-", 8);
        if (action < 0) { port_log("settings: record %s: no such action", a); return; }
        recorded(action, slot - 1, str(command ? k + 8 : k), command, !strcmp(ans, "take") ? 1 : !strcmp(ans, "keep") ? 0 : -1);
    } else if (!strcmp(word, "typekey")) {     // "typekey PauseGame 2 40 control": the key cell clicked, then a Mac key (its key code) typed, as the recorder gets it;
        char m[4][16] = { "" }; int code;       // "typekey UnconstrainDrag 2 mod 62": a modifier key pressed and let go alone
        sscanf(rest, "%63s %d %15s %15s %15s %15s", a, &slot, m[0], m[1], m[2], m[3]); int action = port_hotkeys_find(a);
        if (action < 0) { port_log("settings: typekey %s: no such action", a); return; }
        rec_action = action, rec_slot = slot - 1, rec_modifier = rec_other = 0; scripted = 1;
        NSEventModifierFlags f = 0; int mod = !strcmp(m[0], "mod"); code = atoi(m[mod]);
        for (int i = 1 + mod; i < 4; i++) f |= !strcmp(m[i], "control") ? NSEventModifierFlagControl : !strcmp(m[i], "shift") ? NSEventModifierFlagShift : !strcmp(m[i], "option") ? NSEventModifierFlagOption : !strcmp(m[i], "command") ? NSEventModifierFlagCommand : 0;
        if (mod) {
            NSEventModifierFlags held = code == 59 || code == 62 ? NSEventModifierFlagControl : code == 56 || code == 60 ? NSEventModifierFlagShift : NSEventModifierFlagOption;
            for (int down = 1; down >= 0; down--) port_settings_key_event([NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint modifierFlags:down ? held : 0 timestamp:0 windowNumber:0 context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:(unsigned short)code]);
        } else port_settings_key_event([NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:f timestamp:0 windowNumber:0 context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:(unsigned short)code]);
        scripted = 0; rec_action = -1;
    } else if (!strcmp(word, "restore")) { port_hotkeys_restore_all(); refresh(); }
    else if (!strcmp(word, "usekeys")) { port_hotkeys_enable(atoi(rest)); refresh(); }
    else if (!strcmp(word, "resetkey")) { sscanf(rest, "%63s", a); port_hotkeys_reset(port_hotkeys_find(a)); refresh(); }
    else if (!strcmp(word, "clearkey")) { char w[200]; sscanf(rest, "%63s %d", a, &slot); port_hotkeys_record(port_hotkeys_find(a), slot - 1, "", 0, w, sizeof w); refresh(); }
}
