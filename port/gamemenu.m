// The Game menu, between the app's menu and View (docs/hotkeys-plan.md, step 6): pause, the speeds, saving, loading, undo.
// Each item runs its action from hotkeys.c's list, the way its key does, and shows its Command shortcut or else its first key.
// Only the Command shortcuts are keys of the menu itself, and the delegate tells AppKit which those are. The others act
// through the game as always. AppKit would take any key an item shows, so the items have theirs only while the menu is
// open: typing in the Settings window never sets one off.
#import <AppKit/AppKit.h>
#include "port.h"

static const struct { const char *title, *action; } ITEMS[] = {      // an empty one is a line between
    { "Pause", "PauseGame" }, { "Slow", "11/402" }, { "Normal", "11/401" }, { "Fast", "11/403" }, { 0 },
    { "Quick Save", "QuickSave" }, { "Quick Load", "QuickLoad" }, { "Save…", "28/7" }, { "Load…", "28/5" }, { 0 },
    { "Undo", "11/538" } };
enum { N_ITEMS = sizeof ITEMS / sizeof *ITEMS };
static NSMenu *menu; static const char *typed;      // the item whose shortcut was typed

@interface GameMenu : NSObject <NSMenuDelegate> @end
@implementation GameMenu
- (void)menuNeedsUpdate:(NSMenu *)m {          // each time it opens
    for (int i = 0; i < N_ITEMS; i++) {
        if (!ITEMS[i].action) continue;
        NSMenuItem *it = [m itemAtIndex:i]; struct port_menu_state st; port_hotkeys_menu(ITEMS[i].action, &st);
        BOOL pause = i == 0; it.enabled = st.can; it.state = st.on && !pause ? NSControlStateValueOn : NSControlStateValueOff;
        it.title = pause && st.on ? @"Resume" : @(ITEMS[i].title);
        it.keyEquivalent = st.key ? [NSString stringWithCharacters:&st.key length:1] : @"";
        it.keyEquivalentModifierMask = (st.mods & 1 ? NSEventModifierFlagShift : 0) | (st.mods & 2 ? NSEventModifierFlagControl : 0) | (st.mods & 4 ? NSEventModifierFlagOption : 0) | (st.mods & 8 ? NSEventModifierFlagCommand : 0);
    }
}
- (void)menuDidClose:(NSMenu *)m { for (NSMenuItem *it in m.itemArray) it.keyEquivalent = @""; }
- (BOOL)menuHasKeyEquivalent:(NSMenu *)m forEvent:(NSEvent *)e target:(id *)target action:(SEL *)action {
    NSEventModifierFlags f = e.modifierFlags; if (!(f & NSEventModifierFlagCommand)) return NO;
    NSString *c = [e charactersByApplyingModifiers:NSEventModifierFlagCommand].lowercaseString; if (c.length != 1) return NO;      // the letter in the Mac's layout, Shift or not
    const char *a = port_hotkeys_menu_match([c characterAtIndex:0], (f & NSEventModifierFlagShift ? 1 : 0) | (f & NSEventModifierFlagControl ? 2 : 0) | (f & NSEventModifierFlagOption ? 4 : 0));
    if (!a) return NO;
    typed = e.isARepeat ? NULL : a; *target = self; *action = @selector(runTyped:); return YES;      // held down, it saves once
}
- (void)runTyped:(id)s { const char *a = typed; typed = NULL; if (a && !port_hotkeys_menu_run(a) && !getenv("INPUT")) NSBeep(); }
- (void)pick:(NSMenuItem *)i { port_hotkeys_menu_run(ITEMS[i.tag].action); }
@end
NSMenu *port_game_menu(void) {
    static GameMenu *delegate; if (menu) return menu;
    delegate = [GameMenu new]; menu = [[NSMenu alloc] initWithTitle:@"Game"]; menu.autoenablesItems = NO; menu.delegate = delegate;
    for (int i = 0; i < N_ITEMS; i++) {
        if (!ITEMS[i].action) { [menu addItem:NSMenuItem.separatorItem]; continue; }
        NSMenuItem *it = [menu addItemWithTitle:@(ITEMS[i].title) action:@selector(pick:) keyEquivalent:@""]; it.target = delegate; it.tag = i; it.enabled = NO;
    }
    return menu;
}

// ---- tests (INPUT in main.m)
static NSString *shown_key(NSMenuItem *i) {
    if (!i.keyEquivalent.length) return @"no key";
    unichar c = [i.keyEquivalent characterAtIndex:0]; NSEventModifierFlags m = i.keyEquivalentModifierMask;
    return [NSString stringWithFormat:@"%@%@%@%@%@", m & NSEventModifierFlagControl ? @"Control-" : @"", m & NSEventModifierFlagOption ? @"Option-" : @"", m & NSEventModifierFlagShift ? @"Shift-" : @"", m & NSEventModifierFlagCommand ? @"Command-" : @"",
        c >= 0xF704 && c <= 0xF70F ? [NSString stringWithFormat:@"F%d", c - 0xF703] : c < 0x21 || c > 0x7E ? [NSString stringWithFormat:@"U+%04X", c] : i.keyEquivalent.uppercaseString];
}
void port_game_menu_log(void) {                // "menu": as it would open now
    [(GameMenu *)menu.delegate menuNeedsUpdate:menu];
    NSMutableArray *all = [NSMutableArray new]; for (NSMenuItem *i in menu.itemArray) if (!i.separatorItem) [all addObject:[NSString stringWithFormat:@"%@%@%@ (%@)", i.state ? @"[tick] " : @"", i.title, i.enabled ? @"" : @" [grey]", shown_key(i)]];
    port_log("Game menu: %s", [all componentsJoinedByString:@"; "].UTF8String); [(GameMenu *)menu.delegate menuDidClose:menu];
}
void port_game_menu_pick(const char *action) { // "pick 11/402": the item chosen with the mouse, unless it is grey
    [(GameMenu *)menu.delegate menuNeedsUpdate:menu]; [(GameMenu *)menu.delegate menuDidClose:menu];
    for (int i = 0; i < N_ITEMS; i++) if (ITEMS[i].action && !strcasecmp(ITEMS[i].action, action)) {
        NSMenuItem *it = [menu itemAtIndex:i]; port_log("Game menu: %s%s", it.title.UTF8String, it.enabled ? " chosen" : " is grey, so it can't be chosen");
        if (it.enabled) [menu performActionForItemAtIndex:i]; return;
    }
    port_log("Game menu: no item for %s", action);
}
