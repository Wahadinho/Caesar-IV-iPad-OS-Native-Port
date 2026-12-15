// Caesar IV on the Mac: loads the game's data, binds its Windows imports to our functions, runs its own entry point
// on the main thread, and owns the window and its input.
#import <AppKit/AppKit.h>
#include <math.h>
#import <QuartzCore/QuartzCore.h>
#import <IOKit/ps/IOPowerSources.h>
#import <IOKit/ps/IOPSKeys.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <dlfcn.h>
#include <sys/ucontext.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include "port.h"
#include "pe_loader.h"
void eh32_standalone_init(void);
void port_d3d_init(void); void port_xml_init(void); void port_script_init(void);

// ---- logging
static FILE *logf_;
void port_log(const char *f, ...) {
    char b[4000]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    size_t n = strlen(b); while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
    fprintf(stderr, "[port] %s\n", b); if (logf_) fprintf(logf_, "%s\n", b), fflush(logf_);
}
int port_trace(const char *t) {                // the names are string constants, so each is looked up once: some are asked at every Direct3D call
    static const char *e = (const char *)1, *asked[64]; static int answer[64], n; int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    for (int i = 0; i < k; i++) if (asked[i] == t) return answer[i];
    if (e == (const char *)1) e = getenv("TRACE");
    int r = 0; if (e && !strcmp(e, "all")) r = 1; else if (e) for (const char *p = e; (p = strstr(p, t)); p++) if ((p == e || p[-1] == ',') && (!p[strlen(t)] || p[strlen(t)] == ',')) { r = 1; break; }
    if (pthread_main_np() && k < 64) asked[k] = t, answer[k] = r, __atomic_store_n(&n, k + 1, __ATOMIC_RELEASE);
    return r;
}
void port_backtrace(void) {                    // lifted functions keep their names, so the host's stack is the guest's
    void *f[400]; int n = backtrace(f, 400), shown = 0; char **s = backtrace_symbols(f, n);
    for (int i = 1; i < n && shown < 40; i++) { char *p = strstr(s[i], "sub_"); if (!p) p = strstr(s[i], "0x"), p = p ? strchr(p, ' ') : s[i]; fprintf(stderr, "    %s\n", p ? p : s[i]); shown++; }
    free(s);
}
static void crashed(int sig, siginfo_t *si, void *u) {
    static volatile int once; if (once++) _exit(9);
    uint64_t a = (uint64_t)si->si_addr, g = a - RECOMP_MEM_BASE;
    fprintf(stderr, "[port] signal %d at %p%s%08llX in sub_%08X (last import %s)\n  eax %08X ecx %08X edx %08X ebx %08X esp %08X ebp %08X esi %08X edi %08X\n", sig, si->si_addr, g >> 32 ? ", not guest: " : ", guest address ", g >> 32 ? 0 : g, g_cur_func, g_cur_import ? g_cur_import : "-", g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    // the backtrace below leaves this function out: it starts at the address the last call returned to
    ucontext_t *uc = u; uint64_t *x = uc->uc_mcontext->__ss.__x, pc = uc->uc_mcontext->__ss.__pc; Dl_info d; const char *n = dladdr((void *)pc, &d) && d.dli_sname ? d.dli_sname : "?";
    fprintf(stderr, "  %s thread, at %s + %llu\n", pthread_main_np() ? "main" : "another", n, n[0] == '?' ? pc : pc - (uint64_t)d.dli_saddr); for (int i = 0; i < 29; i++) fprintf(stderr, "  x%d %llX%s", i, x[i], i % 8 == 7 || i == 28 ? "\n" : "");
    port_backtrace(); extern int port_heapcheck(void); extern void port_heap_who_freed(uint32_t va); if (port_heapcheck()) for (int i = 0; i < 29; i++) port_heap_who_freed((uint32_t)x[i]); _exit(9);
}
void port_unimplemented(const char *n) {
    fprintf(stderr, "[port] %s is not written yet; arguments %08X %08X %08X %08X %08X %08X\n", n, A32(0), A32(1), A32(2), A32(3), A32(4), A32(5)); port_backtrace();
}

// ---- code addresses outside the shim range: a catch block's continuation, or one of the wrapper's own import thunks
static const struct { uint32_t slot; const char *name; } HOOK[] = {
#include "../tools/host/hooks.inc"
}, IMPORT[] = {
#include "../tools/host/imports.inc"
};
int port_is_hook(uint32_t va) { for (size_t i = 0; i < sizeof HOOK / sizeof *HOOK; i++) if (HOOK[i].slot == va) return 1; return 0; }
recomp_func_t port_lookup(uint32_t va) {
    for (size_t i = 0; i < sizeof HOOK / sizeof *HOOK; i++) if (HOOK[i].slot == va) { uint32_t s = hle_resolve(strchr(HOOK[i].name, '!') + 1); return s ? recomp_lookup_import(s) : NULL; }
    if (recomp_eh_jump_hook) recomp_eh_jump_hook(va);        // does not return if a live body continues there
    fprintf(stderr, "[port] call to %08X, which is no function, from sub_%08X\n", va, g_cur_func); port_backtrace();
    return NULL;
}

// ---- thread-local variables: fs:[2Ch] -> { block }, a copy of the game's .tls section (its index at D1A508 is 0)
void port_thread_tib(uint32_t tib) {
    static uint32_t main_block; uint32_t a = hle_va(hle_alloc(8)), b = hle_va(hle_alloc(256));
    if (!main_block) main_block = b; else memcpy(hle_ptr(b), hle_ptr(0xD2B000), 0x11);   // the main thread's comes before the image: load_game fills it
    MEM32(a) = b; MEM32(tib + 0x2C) = a;
}

// ---- the translated DLLs
static uint32_t dll_base[16];
uint32_t port_proc_address(uint32_t base, uint32_t name) {
    char ord[16]; const char *n = name < 0x10000 ? (snprintf(ord, sizeof ord, "#%u", name), ord) : hle_ptr(name);
    for (int i = 0; port_dlls[i].name; i++) if (dll_base[i] == base) for (const port_export_t *x = port_dlls[i].exports; x->name; x++) if (!strcmp(x->name, n)) return x->va;
    return 0;
}
static uint32_t dll_symbol(const char *dll, const char *n) {
    for (int i = 0; port_dlls[i].name; i++) if (!strcasecmp(port_dlls[i].name, dll)) for (const port_export_t *x = port_dlls[i].exports; x->name; x++) if (!strcmp(x->name, n)) return x->va;
    return 0;
}
uint32_t port_export(const char *n) { for (int i = 0; port_dlls[i].name; i++) { uint32_t v = dll_symbol(port_dlls[i].name, n); if (v) return v; } return 0; }
static uint32_t dll_import(const char *n) {              // the C runtime's variables are data, not functions
    static uint32_t d; if (strcmp(n, "_adjust_fdiv")) { uint32_t v = port_export(n); return v ? v : hle_resolve_or_stub(n); }       // translated DLLs also import each other
    if (!d) d = hle_va(hle_alloc(16)), MEM32(d) = 0; return d;
}
static void load_dlls(void) {
    for (int i = 0; port_dlls[i].name; i++) {
        pe_image img; char g[300]; if (recomp_pe_map(port_dlls[i].path, &img)) hle_fatal("cannot load %s", port_dlls[i].path);
        dll_base[i] = img.base; snprintf(g, sizeof g, "C:\\game\\%s.dll", port_dlls[i].name);
        hle_module_add(g, img.base, img.resource_rva, img.resource_size, 0); recomp_pe_bind(&img, dll_import);
        uint32_t a[3] = { img.base, 1, 1 }; uint32_t ok = hle_call_guest(img.entry, 3, a);
        port_log("%s at %08X, DllMain %s", port_dlls[i].name, img.base, ok ? "ok" : "FAILED");
    }
}

// ---- the game image: its sections lie in the file as they do in memory; the wrapper's code after them is left out
static void load_game(const char *path) {
    enum { BASE = 0x400000, GAME_END = 0xdcd000, SPAN = 0xefd000 };
    if (hle_vm_reserve(BASE, SPAN) != BASE) hle_fatal("0x400000 is taken");
    FILE *f = fopen(path, "rb"); if (!f) hle_fatal("cannot open %s", path);
    fread(hle_ptr(BASE), 1, GAME_END - BASE, f);
    fseek(f, 0xed5000, SEEK_SET); fread(hle_ptr(0x12d5000), 1, 0x3000, f);        // the resource directory in use
    fseek(f, 0xb41000, SEEK_SET); fread(hle_ptr(0xf41000), 1, 0x3000, f); fclose(f);
    memcpy(hle_ptr(MEM32(MEM32(g_fs_base + 0x2C))), hle_ptr(0xD2B000), 0x11);
    hle_module_add("C:\\game\\CaesarIV.exe", BASE, 0x12d5000 - BASE, 0x2360, 1);
    int own = 0, dll = 0, none = 0;
    for (size_t i = 0; i < sizeof IMPORT / sizeof *IMPORT; i++) {
        char d[64]; const char *n = strchr(IMPORT[i].name, '!'); snprintf(d, sizeof d, "%.*s", (int)(n - IMPORT[i].name), IMPORT[i].name); n++;
        uint32_t v = dll_symbol(d, n); if (v) dll++; else if ((v = hle_resolve(n))) own++; else { v = hle_resolve_or_stub(n); none++; if (port_trace("imports")) port_log("no %s", IMPORT[i].name); }
        MEM32(IMPORT[i].slot) = v;
    }
    port_log("imports: %d served here, %d by translated DLLs, %d not written yet", own, dll, none);
}

// ---- the window: one game pixel is one pixel of the screen, so on a Retina display the window is half as many points
int port_screen_w, port_screen_h;
static double scale(void); static void fit_window(void); static void keep_full(int on); static int in_full_screen(void); static int tests_windowed(void);
// screen.m: the screen's own sizes, the one that fills it in full screen, and the game's own settings
NSScreen *port_game_screen(void); double port_pixels_per_point(NSScreen *s); void port_screen_panel(int *w, int *h); int port_screen_sizes(int (*out)[2], int max); void port_best_size(int *w, int *h); void port_full_screen_seen(NSSize points);
int port_game_setting(const char *name, int *v); int port_set_game_setting(const char *name, int v); void port_game_size_now(int *w, int *h); void port_game_size_default(int *w, int *h);
@interface GameView : NSView @end
@implementation GameView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
@end
@interface GameWindow : NSWindow @end
@implementation GameWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
// Full screen resizes only a resizable window; a fixed one keeps its size, centred on black. So it is resizable while in
// full screen (the green button, the menu and the checkbox all come here), and fixed again once back in a window.
- (void)toggleFullScreen:(id)s { if (!(self.styleMask & NSWindowStyleMaskFullScreen)) self.styleMask |= NSWindowStyleMaskResizable; [super toggleFullScreen:s]; }
@end
static NSWindow *win; static GameView *view; static NSView *stage; static uint32_t win_h; static int closing; static NSScreen *start_screen;
// view: the game's own, which mtld3d draws in. Its back buffer follows the view's size in the window's pixels, so the view
// has as many of them as the game has. stage, which holds it, places and scales it: its frame is where the picture shows on
// the screen, its bounds the view's size.
static int want_full = -1, switching, logged;    // full screen: what the game's setting (at start) or the player asks for, -1 nothing yet; a switch under way; the picture's place logged since
static NSString *const NO_TRACKPAD = @"NoTrackpadControls";     // the menu's setting; TRACKPAD=0 or 1 overrules it
static int trackpad(void) { const char *t = getenv("TRACKPAD"); return t ? atoi(t) : ![NSUserDefaults.standardUserDefaults boolForKey:NO_TRACKPAD]; }
extern char port_root[];
static NSString *const BATTERY30 = @"ThirtyFramesOnBattery";   // the Settings window's, on unless the player unchecks it; BATTERY30=0 or 1 overrules it
static int battery30(void) { const char *t = getenv("BATTERY30"); return t ? atoi(t) : [NSUserDefaults.standardUserDefaults boolForKey:BATTERY30]; }
static int on_battery(void) {                   // ON_BATTERY=1 or 0 stands in for the power cable
    const char *t = getenv("ON_BATTERY"); if (t) return atoi(t);
    CFTypeRef i = IOPSCopyPowerSourcesInfo(); int on = i && CFEqual(IOPSGetProvidingPowerSourceType(i), CFSTR(kIOPMBatteryPowerKey)); if (i) CFRelease(i); return on;
}
double port_frame_limit(void) { return battery30() && on_battery() ? 30 : 60; }
static NSString *const REST = @"RestWhilePaused";              // the Settings window's, on unless the player unchecks it; REST_FPS=n overrules it (0: no resting)
double port_rest_rate(void) { const char *t = getenv("REST_FPS"); return t ? atof(t) : [NSUserDefaults.standardUserDefaults boolForKey:REST] ? 5 : 0; }
uint64_t port_input_ns;
int port_wait_event(double s) {                 // the game's thread is AppKit's: wait for an event without taking it, so input wakes a resting game at once
    if (!pthread_main_np()) { struct timespec t = { (time_t)s, (long)((s - (time_t)s) * 1e9) }; nanosleep(&t, NULL); return 0; }
    @autoreleasepool { return [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:s] inMode:NSDefaultRunLoopMode dequeue:NO] != nil; }
}
static NSString *const THINK_RATE = @"ThinkingRate";         // the Settings window's: the original's frame rate whose thinking we keep, 20, 30 (default) or 60; THINK_RATE overrules it
static int think_rate = -1;
int port_think_rate(void) {                     // pulses.c asks each frame
    if (think_rate < 0) { const char *t = getenv("THINK_RATE"); think_rate = t ? atoi(t) : (int)[NSUserDefaults.standardUserDefaults integerForKey:THINK_RATE]; }
    return think_rate;
}
int port_worker_cap(void) {                     // threads for port_parallel: the performance cores; 4 in Low Power Mode or when the Mac runs hot
    static int perf; if (!perf) { size_t z = sizeof perf; if (sysctlbyname("hw.perflevel0.logicalcpu", &perf, &z, NULL, 0) || perf < 1) perf = 4; }
    NSProcessInfo *p = NSProcessInfo.processInfo; return p.lowPowerModeEnabled || p.thermalState >= NSProcessInfoThermalStateSerious ? (perf < 4 ? perf : 4) : perf;
}
double port_seconds(void) { static double t0; double t = CACurrentMediaTime(); if (!t0) t0 = t; return t - t0; }     // since the start
// The Settings window, Command-comma: the port's own options, apart from the game's
static NSWindow *settings; static NSButton *trackpad_box, *battery_box, *rest_box, *full_box; static NSPopUpButton *think_menu, *size_menu; static NSTextField *size_note;
static const int THINK_RATES[] = { 20, 30, 60 };
static NSView *setting(NSButton *box, NSString *note) {      // a checkbox with a note under it
    NSTextField *t = [NSTextField wrappingLabelWithString:note]; t.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize]; t.textColor = NSColor.secondaryLabelColor; t.preferredMaxLayoutWidth = 300;
    NSStackView *n = [NSStackView stackViewWithViews:@[t]]; n.edgeInsets = NSEdgeInsetsMake(0, 20, 0, 0);
    NSStackView *v = [NSStackView stackViewWithViews:@[box, n]]; v.orientation = NSUserInterfaceLayoutOrientationVertical; v.alignment = NSLayoutAttributeLeading; v.spacing = 4; return v;
}
// The game's size: every size the screen shows with its own pixels; the game's setting has the tick, and the size that
// fills the screen in full screen says "best". Written to the game's settings, so it takes effect at the next start.
// The same items fill the Settings window's menu and View > Game Size; the item with the tick is returned.
static NSMenuItem *fill_sizes(NSMenu *m, id target, SEL action) {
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
    [size_menu selectItem:fill_sizes(size_menu.menu, size_menu.target, @selector(chooseSizeItem:))];
    port_game_size_now(&nw, &nh);
    size_note.stringValue = have && nw > 0 && (nw != cw || nh != ch) ? [NSString stringWithFormat:@"The game runs at %d × %d until it starts again. Sizes this screen shows with its own pixels; \"best\" fills it in full screen.", nw, nh]
        : @"A new size takes effect when the game starts again. Sizes this screen shows with its own pixels; \"best\" fills it in full screen.";
}
static void choose_size(int w, int h) {          // w = 0: the game's default
    if (!w) port_game_size_default(&w, &h);
    if (w > 0 && h > 0 && port_set_game_setting("Game Window Width", w) && port_set_game_setting("Game Window Height", h)) return;
    port_log("game size %d x %d: the game's settings aren't ready, not kept", w, h);
}
static void settings_state(void) {
    if (!settings) return;
    full_box.state = want_full > 0 ? NSControlStateValueOn : NSControlStateValueOff; full_box.enabled = win && !tests_windowed(); size_items();
    trackpad_box.state = trackpad() ? NSControlStateValueOn : NSControlStateValueOff; battery_box.state = battery30() ? NSControlStateValueOn : NSControlStateValueOff;
    rest_box.state = port_rest_rate() > 0 ? NSControlStateValueOn : NSControlStateValueOff;
    for (int i = 0; i < 3; i++) if (THINK_RATES[i] == port_think_rate()) [think_menu selectItemAtIndex:i];
}
static void make_settings(id target) {
    if (settings) return;
    full_box = [NSButton checkboxWithTitle:@"Full screen" target:target action:@selector(toggleFullScreen:)];
    size_menu = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO]; size_menu.target = target;      // its items carry the action
    NSStackView *size = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:@"Game size"], size_menu]];
    size_note = [NSTextField wrappingLabelWithString:@""]; size_note.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize]; size_note.textColor = NSColor.secondaryLabelColor; size_note.preferredMaxLayoutWidth = 320;
    NSStackView *sizing = [NSStackView stackViewWithViews:@[size, size_note]]; sizing.orientation = NSUserInterfaceLayoutOrientationVertical; sizing.alignment = NSLayoutAttributeLeading; sizing.spacing = 4;
    trackpad_box = [NSButton checkboxWithTitle:@"Trackpad controls" target:target action:@selector(switchTrackpad:)];
    battery_box = [NSButton checkboxWithTitle:@"30 frames a second on battery" target:target action:@selector(switchBattery30:)];
    rest_box = [NSButton checkboxWithTitle:@"Rest while paused" target:target action:@selector(switchRest:)];
    think_menu = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [think_menu addItemsWithTitles:@[@"20 frames a second", @"30 frames a second", @"60 frames a second"]]; think_menu.target = target; think_menu.action = @selector(switchThinkRate:);
    NSStackView *think = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:@"People think as the game did at"], think_menu]];
    NSTextField *tn = [NSTextField wrappingLabelWithString:@"How often the city's people decide what to do next. Less often gives more frames in big cities. Where a city is too big for that, thinking gets half of the time and its people think less often, but never less often than the game itself would."];
    tn.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize]; tn.textColor = NSColor.secondaryLabelColor; tn.preferredMaxLayoutWidth = 320;
    NSStackView *thinking = [NSStackView stackViewWithViews:@[think, tn]]; thinking.orientation = NSUserInterfaceLayoutOrientationVertical; thinking.alignment = NSLayoutAttributeLeading; thinking.spacing = 4;
    NSStackView *all = [NSStackView stackViewWithViews:@[setting(full_box, @"Also the green button, Control-Command-F and View > Enter Full Screen. The picture fills the screen below the camera notch. Kept in the game's settings."), sizing,
        setting(trackpad_box, @"Slide two fingers to move the map, pinch to zoom and twist to turn. Hold Option while sliding to tilt."),
        setting(battery_box, @"Uses less power and keeps the Mac cooler. While the map moves, the game still runs at 60. Unchecked, it always runs at 60."),
        setting(rest_box, @"While the game is paused and nothing moves for a second, the picture doesn't change, so the game draws only 5 frames a second. Any input wakes it at once."), thinking]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical; all.alignment = NSLayoutAttributeLeading; all.spacing = 16; all.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    settings = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 360, 160) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    settings.title = @"Settings"; settings.releasedWhenClosed = NO; settings.contentView = all; [settings setContentSize:all.fittingSize]; [settings center];
}
@interface GameDelegate : NSObject <NSWindowDelegate, NSApplicationDelegate, NSMenuDelegate> @end
@implementation GameDelegate
- (BOOL)windowShouldClose:(id)s { closing = 1; return NO; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)a { closing = 1; return NSTerminateCancel; }
- (void)switchTrackpad:(id)s { [NSUserDefaults.standardUserDefaults setBool:trackpad() forKey:NO_TRACKPAD]; settings_state(); }
- (void)switchBattery30:(id)s { [NSUserDefaults.standardUserDefaults setBool:!battery30() forKey:BATTERY30]; settings_state(); }
- (void)switchRest:(id)s { [NSUserDefaults.standardUserDefaults setBool:![NSUserDefaults.standardUserDefaults boolForKey:REST] forKey:REST]; settings_state(); }
- (void)switchThinkRate:(NSPopUpButton *)s { think_rate = THINK_RATES[s.indexOfSelectedItem]; [NSUserDefaults.standardUserDefaults setInteger:think_rate forKey:THINK_RATE]; settings_state(); }
- (void)showSettings:(id)s { make_settings(self); settings_state(); [settings makeKeyAndOrderFront:nil]; }
- (BOOL)validateMenuItem:(NSMenuItem *)i {
    if (i.action == @selector(switchTrackpad:)) i.state = trackpad() ? NSControlStateValueOn : NSControlStateValueOff;
    if (i.action == @selector(toggleFullScreen:)) { i.title = want_full > 0 ? @"Exit Full Screen" : @"Enter Full Screen"; return win && !tests_windowed(); }
    return YES;
}
// full screen: the menu, the Settings window's checkbox and Control-Command-F ask here; the green button goes to the window, and both end below
- (void)toggleFullScreen:(id)s { if (!win || tests_windowed()) return; want_full = !(want_full > 0); fit_window(); settings_state(); }
- (void)menuNeedsUpdate:(NSMenu *)m {          // View > Game Size, made afresh each time it opens
    NSMenuItem *t = fill_sizes(m, self, @selector(chooseSizeItem:)); t.state = NSControlStateValueOn;
    int cw = 0, ch = 0, nw, nh; port_game_size_now(&nw, &nh); [m addItem:NSMenuItem.separatorItem];
    NSString *note = port_game_setting("Game Window Width", &cw) && port_game_setting("Game Window Height", &ch) && nw > 0 && (nw != cw || nh != ch)
        ? [NSString stringWithFormat:@"Now %d × %d; a new size takes effect at the next start", nw, nh] : @"A new size takes effect at the next start";
    [m addItemWithTitle:note action:nil keyEquivalent:@""].enabled = NO;
}
// a size picked in View > Game Size or in the Settings window's menu
- (void)chooseSizeItem:(NSMenuItem *)i { id o = i.representedObject; if ([o isKindOfClass:NSArray.class]) choose_size([o[0] intValue], [o[1] intValue]); else choose_size(0, 0); settings_state(); }
- (void)windowWillEnterFullScreen:(NSNotification *)n { switching = 1; }
- (void)windowDidEnterFullScreen:(NSNotification *)n { switching = logged = 0; want_full = 1; keep_full(1); port_full_screen_seen(win.contentView.bounds.size); fit_window(); settings_state(); }
- (void)windowWillExitFullScreen:(NSNotification *)n { switching = 1; }
- (void)windowDidExitFullScreen:(NSNotification *)n { win.styleMask &= ~NSWindowStyleMaskResizable; switching = logged = 0; want_full = 0; keep_full(0); fit_window(); settings_state(); }
- (void)windowDidMove:(NSNotification *)n { static NSScreen *was; NSScreen *s = port_game_screen(); if (s == was) return; port_log("window on %s", s.localizedName.UTF8String); was = s; fit_window(); settings_state(); }
- (void)windowDidFailToEnterFullScreen:(NSWindow *)w { win.styleMask &= ~NSWindowStyleMaskResizable; switching = 0; want_full = 0; settings_state(); }
- (void)windowDidFailToExitFullScreen:(NSWindow *)w { switching = 0; want_full = 1; settings_state(); }
@end
static GameDelegate *delegate; static NSMenu *game_sizes;      // View > Game Size
void *port_view(uint32_t hwnd) {                  // the NSView for a guest window, made on first use
    if (win) return (__bridge void *)view;
    int l = 0, t = 0, r = port_screen_w, b = port_screen_h; hle_window_screen_rect(hwnd, &l, &t, &r, &b);
    if (r - l < 64 || b - t < 64) r = l + port_screen_w, b = t + port_screen_h;
    win_h = hwnd;
    NSRect on = port_game_screen().visibleFrame; double w = (r - l) / scale(), h = (b - t) / scale();       // centred on the screen the game's size list is made for
    win = [[GameWindow alloc] initWithContentRect:NSMakeRect(NSMidX(on) - w / 2, NSMidY(on) - h / 2, w, h) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
    win.delegate = delegate;
    win.title = @"Caesar IV"; win.releasedWhenClosed = NO; win.acceptsMouseMovedEvents = YES; win.backgroundColor = NSColor.blackColor;
    win.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;       // the green button, Control-Command-F
    view = [[GameView alloc] initWithFrame:NSMakeRect(0, 0, w, h)]; view.wantsLayer = YES; stage = [[NSView alloc] initWithFrame:view.frame]; stage.wantsLayer = YES; [stage addSubview:view];
    NSView *back = [[NSView alloc] initWithFrame:view.frame]; back.wantsLayer = YES; back.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack); win.contentView = back; [back addSubview:stage];
    [win makeFirstResponder:view]; if (getenv("BEHIND")) [win orderBack:nil]; else if (getenv("INPUT") || getenv("SHOT")) [win orderFrontRegardless]; else { [win makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; }
    port_log("window %d x %d for hwnd %08X, on %s (started on %s), green button %s, window number %ld", r - l, b - t, hwnd, port_game_screen().localizedName.UTF8String, start_screen.localizedName.UTF8String, [win standardWindowButton:NSWindowZoomButton].enabled ? "on" : "off", (long)win.windowNumber);
    return (__bridge void *)view;
}
double port_refresh(void) { NSInteger r = port_game_screen().maximumFramesPerSecond; return r > 0 ? (double)r : 60; }
// The screen most of the window lies on. Not win.screen: while a Space changes on one display, that reports the other
// display for a moment, and the window would be refitted for a screen it isn't on.
static NSScreen *screen_of(NSWindow *w) {
    NSScreen *best = nil; double most = 0; NSRect f = w.frame;
    for (NSScreen *s in NSScreen.screens) { NSRect i = NSIntersectionRect(f, s.frame); if (i.size.width * i.size.height > most) most = i.size.width * i.size.height, best = s; }
    return best ?: w.screen;
}
NSScreen *port_game_screen(void) { return (win ? screen_of(win) : nil) ?: start_screen ?: NSScreen.mainScreen; }
static double scale(void) { return port_pixels_per_point(port_game_screen()); }       // the panel's pixels in a point: a game pixel is one of them
static int quiet(void) { return getenv("INPUT") || getenv("SHOT"); }          // a test: don't take the keyboard from the user
// The picture. In a window, pixel for pixel with the screen's panel, or smaller where the window wouldn't fit on the
// screen; in full screen, as large as the screen takes below the notch, keeping its shape, and pixel for pixel when it
// fits within a pixel. Sizes are whole pixels of the window's backing.
static int in_full_screen(void) { return win && (win.styleMask & NSWindowStyleMaskFullScreen); }
static int tests_windowed(void) { return getenv("WINDOWED") || getenv("BEHIND"); }       // test runs never take the screen
static int near(double a, double b) { return fabs(a - b) < 0.01; }
static void place(NSScreen *s, int centred) {    // centred on s, or moved just enough to lie inside it, so a larger window doesn't spill onto another screen and take its scale
    NSRect on = s.visibleFrame, f = win.frame; NSPoint o = centred ? NSMakePoint(round(NSMidX(on) - f.size.width / 2), round(NSMidY(on) - f.size.height / 2)) : f.origin;
    o.x = fmax(on.origin.x, fmin(o.x, NSMaxX(on) - f.size.width)), o.y = fmax(on.origin.y, fmin(o.y, NSMaxY(on) - f.size.height));
    if (!NSEqualPoints(o, f.origin)) [win setFrameOrigin:o];
}
static void fit_window(void) {
    static int was_w, was_h; int l, t, r, b; if (!win || !hle_window_screen_rect(win_h, &l, &t, &r, &b) || r - l < 64 || b - t < 64) return;
    if (want_full >= 0 && !switching && win.visible && want_full != in_full_screen()) { switching = 1; [win toggleFullScreen:nil]; }
    NSScreen *on = port_game_screen();      // the screen it is fitted for, and kept on
    double k = port_pixels_per_point(on), bs = win.backingScaleFactor > 0 ? win.backingScaleFactor : 2, gw = (r - l) / k, gh = (b - t) / k; NSSize c;   // gw, gh: pixel for pixel, in points
    int changed = r - l != was_w || b - t != was_h; was_w = r - l, was_h = b - t;
    NSSize own = NSMakeSize((r - l) / bs, (b - t) / bs);         // the game's view: as many of the window's pixels as the game has, since mtld3d's back buffer follows them
    if (!NSEqualSizes(view.frame.size, own)) {       // mtld3d measures the view through stage's scaling at once, so that goes first
        stage.bounds = NSMakeRect(0, 0, stage.frame.size.width, stage.frame.size.height); view.frame = NSMakeRect(0, 0, own.width, own.height);
    }
    if (in_full_screen() || switching) c = win.contentView.bounds.size;
    else {
        NSSize most = [NSWindow contentRectForFrameRect:on.visibleFrame styleMask:win.styleMask].size;
        double f = fmin(1, fmin(most.width / gw, most.height / gh)); c = NSMakeSize(round(gw * f * bs) / bs, round(gh * f * bs) / bs);
        NSSize now = win.contentView.bounds.size; if (!near(now.width, c.width) || !near(now.height, c.height)) { [win setContentSize:c]; place(on, changed); }
    }
    double f = fmin(c.width / gw, c.height / gh); if (fabs(f - 1) * fmax(r - l, b - t) < 1) f = 1;
    NSSize sz = NSMakeSize(round(gw * f * bs) / bs, round(gh * f * bs) / bs);
    NSRect v = NSMakeRect(round((c.width - sz.width) / 2 * bs) / bs, round((c.height - sz.height) / 2 * bs) / bs, sz.width, sz.height), o = stage.frame;
    if (near(o.origin.x, v.origin.x) && near(o.origin.y, v.origin.y) && near(o.size.width, v.size.width) && near(o.size.height, v.size.height) && near(stage.bounds.size.width, view.frame.size.width) && near(stage.bounds.size.height, view.frame.size.height) && logged) return;
    stage.frame = v; stage.bounds = NSMakeRect(0, 0, view.frame.size.width, view.frame.size.height);
    if (!switching) logged = 1, port_log("picture %d x %d %s, %.0f x %.0f pixels on the screen%s", r - l, b - t, in_full_screen() ? "in full screen" : "in a window", sz.width * k, sz.height * k, f == 1 ? ", pixel for pixel" : ", scaled");
}
void port_fullscreen(int on) { want_full = on && !tests_windowed(); fit_window(); }
static void keep_full(int on) { if (!port_set_game_setting("Full Screen Mode", on)) port_log("full screen %d: the game's settings aren't ready, not kept", on); }
// game pixels per point of the picture: the view's own, or the panel's before it has a size
static double ratio_x(void) { int l = 0, t = 0, r = 0, b = 0; hle_window_screen_rect(win_h, &l, &t, &r, &b); double w = view.bounds.size.width; return w > 0 && r > l ? (r - l) / w : scale(); }
static double ratio_y(void) { int l = 0, t = 0, r = 0, b = 0; hle_window_screen_rect(win_h, &l, &t, &r, &b); double h = view.bounds.size.height; return h > 0 && b > t ? (b - t) / h : scale(); }

// ---- input: Mac events become the messages Windows would send
static const uint8_t VK[128] = {                  // Mac key code -> virtual key (US layout positions)
    [0]='A',[1]='S',[2]='D',[3]='F',[4]='H',[5]='G',[6]='Z',[7]='X',[8]='C',[9]='V',[11]='B',[12]='Q',[13]='W',[14]='E',[15]='R',[16]='Y',[17]='T',[18]='1',[19]='2',[20]='3',[21]='4',[22]='6',[23]='5',
    [24]=0xBB,[25]='9',[26]='7',[27]=0xBD,[28]='8',[29]='0',[30]=0xDD,[31]='O',[32]='U',[33]=0xDB,[34]='I',[35]='P',[36]=0x0D,[37]='L',[38]='J',[39]=0xDE,[40]='K',[41]=0xBA,[42]=0xDC,[43]=0xBC,[44]=0xBF,[45]='N',[46]='M',[47]=0xBE,
    [48]=9,[49]=32,[50]=0xC0,[51]=8,[53]=27,[65]=0x6E,[67]=0x6A,[69]=0x6B,[75]=0x6F,[76]=0x0D,[78]=0x6D,[82]=0x60,[83]=0x61,[84]=0x62,[85]=0x63,[86]=0x64,[87]=0x65,[88]=0x66,[89]=0x67,[91]=0x68,[92]=0x69,
    [96]=0x74,[97]=0x75,[98]=0x76,[99]=0x72,[100]=0x77,[101]=0x78,[103]=0x7A,[109]=0x79,[111]=0x7B,[114]=0x2D,[115]=0x24,[116]=0x21,[117]=0x2E,[118]=0x73,[119]=0x23,[120]=0x71,[121]=0x22,[122]=0x70,[123]=0x25,[124]=0x27,[125]=0x28,[126]=0x26 };
static const uint8_t SC[256] = {                  // virtual key -> PC scan code
    [27]=1,['1']=2,['2']=3,['3']=4,['4']=5,['5']=6,['6']=7,['7']=8,['8']=9,['9']=10,['0']=11,[0xBD]=12,[0xBB]=13,[8]=14,[9]=15,['Q']=16,['W']=17,['E']=18,['R']=19,['T']=20,['Y']=21,['U']=22,['I']=23,['O']=24,['P']=25,[0xDB]=26,[0xDD]=27,[13]=28,[0xA2]=29,
    ['A']=30,['S']=31,['D']=32,['F']=33,['G']=34,['H']=35,['J']=36,['K']=37,['L']=38,[0xBA]=39,[0xDE]=40,[0xC0]=41,[0xA0]=42,[0xDC]=43,['Z']=44,['X']=45,['C']=46,['V']=47,['B']=48,['N']=49,['M']=50,[0xBC]=51,[0xBE]=52,[0xBF]=53,[0xA1]=54,[0x6A]=55,[0xA4]=56,[32]=57,
    [0x70]=59,[0x71]=60,[0x72]=61,[0x73]=62,[0x74]=63,[0x75]=64,[0x76]=65,[0x77]=66,[0x78]=67,[0x79]=68,[0x24]=71,[0x26]=72,[0x21]=73,[0x6D]=74,[0x25]=75,[0x27]=77,[0x6B]=78,[0x23]=79,[0x28]=80,[0x22]=81,[0x2D]=82,[0x2E]=83,[0x7A]=87,[0x7B]=88 };
static void mouse(uint32_t msg, NSEvent *e) {
    NSPoint p = [view convertPoint:e.locationInWindow fromView:nil]; int l = 0, t = 0, r, b; hle_window_screen_rect(win_h, &l, &t, &r, &b);
    hle_input_mouse(msg, l + (int)floor(p.x * ratio_x()), t + (int)floor(p.y * ratio_y()));       // through the picture, wherever and however large it is
}
static void flags(NSEvent *e) {
    static NSUInteger was; NSUInteger now = e.modifierFlags; static const struct { NSUInteger m; uint8_t vk; } M[] = { { NSEventModifierFlagShift, 0xA0 }, { NSEventModifierFlagControl, 0xA2 }, { NSEventModifierFlagOption, 0xA4 } };
    for (int i = 0; i < 3; i++) if ((was ^ now) & M[i].m) { hle_input_key((now & M[i].m) != 0, M[i].vk, SC[M[i].vk]); static const uint8_t G[] = { 0x10, 0x11, 0x12 }; hle_input_key_state(G[i], (now & M[i].m) != 0); }
    was = now;
}
static void scrolled(int begins, int fingers, int option, double dx, double dy) {          // in points; a mouse wheel's notch is 30. Fingers on a trackpad slide, a mouse's wheel turns
    if (fingers && trackpad()) { port_slide(begins, option, dx, dy, stage.frame.size.height); return; }
    static double acc; acc += dy * 4; int n = (int)acc; if (n) { hle_input_wheel(n); acc -= n; }
}
// tests: INPUT="frame move x y; frame click x y; frame rclick x y; frame down x y; frame up x y (rdown, rup for the right button); frame key vk [control] [shift] [option]; frame hold vk; frame release vk; frame do action (as its key would run it); frame type text; frame fps n; frame option 1; frame battery 1 (pretend to be on battery); frame battery30 (the setting); frame settings (a picture of its window); frame bind PauseGame = K, Pause (as the Keys pane will)", in game pixels (< in a text is backspace). They are posted as Mac events
// and take the same way as the user's, which are ignored meanwhile; the time stamp tells them apart. "trackpad" is the menu's command. "slide dx dy", "glide dx dy" (after a slide), "pinch ratio", "twist degrees" and "wheel notches" act where the
// pointer is, over 20 frames; AppKit has no way to make such events, so these start one step later.
extern uint32_t port_frames; enum { SCRIPTED = 4242 }; static NSEventModifierFlags held;
static void post_mouse(NSEventType ty, int x, int y) { [NSApp postEvent:[NSEvent mouseEventWithType:ty location:[view convertPoint:NSMakePoint((x + 0.5) / ratio_x(), (y + 0.5) / ratio_y()) toView:nil] modifierFlags:held timestamp:SCRIPTED windowNumber:win.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1] atStart:NO]; }
static void post_flags(NSEventModifierFlags f) { [NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint modifierFlags:f timestamp:SCRIPTED windowNumber:win.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:58] atStart:NO]; }
static void post_key(int vk, int down) { unsigned short c = 0; while (c < 127 && VK[c] != vk) c++; [NSApp postEvent:[NSEvent keyEventWithType:down ? NSEventTypeKeyDown : NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:SCRIPTED windowNumber:win.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:c] atStart:NO]; }
static void scripted(const char *s) {
    static size_t at; static int up, x, y, kind; int n; unsigned f; char w[16]; static char action[64];     // kind: 0 key, 1 left, 2 right, 3 an action
    static NSEventModifierFlags key_mods;     // held with the key, and let go with it
    enum { FRAMES = 20 }; static int left, glides; static double gx, gy, ratio, degrees; static uint32_t last;
    if (left) {
        if (port_frames == last) return; last = port_frames; double shown = stage.frame.size.width / view.bounds.size.width, kx = ratio_x() / shown * FRAMES, ky = ratio_y() / shown * FRAMES; if (gx || gy) scrolled(left == FRAMES && !glides, 1, held != 0, gx / kx, gy / ky);      // game pixels to points on the screen
        if (trackpad()) port_pinch(pow(ratio, 1.0 / FRAMES)), port_twist(degrees / FRAMES); left--; return;
    }
    if (up && port_frames > (uint32_t)up) { if (kind == 3) port_hotkeys_do(action, 0); else if (kind) post_mouse(kind == 1 ? NSEventTypeLeftMouseUp : NSEventTypeRightMouseUp, x, y); else { post_key(x, 0); if (key_mods) post_flags(held), key_mods = 0; } up = 0; return; }
    if (up || !s[at] || sscanf(s + at, " %u %15[^ ;]%n", &f, w, &n) < 2 || port_frames < f) return;
    if (!strcmp(w, "key")) {
        int used = 0; sscanf(s + at + n, "%d%n", &x, &used); key_mods = 0;
        for (const char *p = s + at + n + used; *p && *p != ';'; p++) if (p[-1] == ' ') key_mods |= !strncmp(p, "control", 7) ? NSEventModifierFlagControl : !strncmp(p, "shift", 5) ? NSEventModifierFlagShift : !strncmp(p, "option", 6) ? NSEventModifierFlagOption : 0;
        if (key_mods) post_flags(held | key_mods);
        post_key(x, 1); kind = 0; up = (int)port_frames + 4;
    }
    else if (!strcmp(w, "hold") || !strcmp(w, "release")) post_key(atoi(s + at + n), w[0] == 'h');     // a key held down until its release
    else if (!strcmp(w, "do")) {              // "do 11/402": the action, as its key would run it, let go 4 frames later
        const char *b = s + at + n; while (*b == ' ') b++; const char *e = strchr(b, ';'); snprintf(action, sizeof action, "%.*s", (int)(e ? e - b : (long)strlen(b)), b);
        for (size_t l = strlen(action); l && action[l - 1] == ' '; ) action[--l] = 0;
        port_hotkeys_do(action, 1); kind = 3; up = (int)port_frames + 4;
    }
    else if (!strcmp(w, "bind")) {            // "bind Editor QuickSave = F5": the action, then its keys
        char b[300]; const char *e = strchr(s + at + n, ';'); snprintf(b, sizeof b, "%.*s", (int)(e ? e - (s + at + n) : (long)strlen(s + at + n)), s + at + n);
        char *eq = strchr(b, '='), *name = b; if (eq) { *eq = 0; for (char *t = eq - 1; t >= b && *t == ' '; t--) *t = 0; while (*name == ' ') name++; port_hotkeys_bind(name, eq + 1); }
    }
    else if (!strcmp(w, "type")) for (const char *c = s + at + n + 1; *c && *c != ';'; c++) { int v = *c == '<' ? 8 : toupper(*c); post_key(v, 1); post_key(v, 0); }
    else if (!strcmp(w, "fps")) setenv("FPS", s + at + n + 1, 1);
    else if (!strcmp(w, "slide") || !strcmp(w, "glide") || !strcmp(w, "pinch") || !strcmp(w, "twist")) { gx = gy = degrees = 0, ratio = 1, left = FRAMES, glides = w[0] == 'g'; if (w[0] == 's' || glides) sscanf(s + at + n, "%lf %lf", &gx, &gy); else sscanf(s + at + n, "%lf", w[0] == 'p' ? &ratio : &degrees); }
    else if (!strcmp(w, "trackpad")) [NSApp sendAction:@selector(switchTrackpad:) to:nil from:nil];      // the menu's command: on to off, and back
    else if (!strcmp(w, "battery30")) [NSApp sendAction:@selector(switchBattery30:) to:nil from:nil];  // the Settings window's checkbox
    else if (!strcmp(w, "battery")) setenv("ON_BATTERY", s + at + n + 1, 1);
    else if (!strcmp(w, "full")) [NSApp sendAction:@selector(toggleFullScreen:) to:delegate from:nil];      // the menu's command (not with BEHIND or WINDOWED)
    else if (!strcmp(w, "green")) [[win standardWindowButton:NSWindowZoomButton] performClick:nil];          // the window's green button
    else if (!strcmp(w, "ctrlcmdf")) for (int d = 1; d >= 0; d--) [NSApp postEvent:[NSEvent keyEventWithType:d ? NSEventTypeKeyDown : NSEventTypeKeyUp location:NSZeroPoint modifierFlags:NSEventModifierFlagControl | NSEventModifierFlagCommand timestamp:SCRIPTED windowNumber:win.windowNumber context:nil characters:@"f" charactersIgnoringModifiers:@"f" isARepeat:NO keyCode:3] atStart:NO];
    else if (!strcmp(w, "screen")) { int i = atoi(s + at + n); NSArray *all = NSScreen.screens; if (i >= 0 && i < (int)all.count) { NSRect v = [all[i] visibleFrame]; [win setFrameTopLeftPoint:NSMakePoint(v.origin.x + 20, NSMaxY(v) - 20)]; } }   // as if dragged onto screen i (0 has the menu bar)
    else if (!strcmp(w, "viewsize") || !strcmp(w, "popsize")) {     // picked in View > Game Size, or in the Settings window's menu: "viewsize 1920 1200", "popsize default"
        int sw = 0, sh = 0; sscanf(s + at + n, "%d %d", &sw, &sh); NSMenu *m = game_sizes; if (w[0] == 'v') [delegate menuNeedsUpdate:m]; else { make_settings(delegate); settings_state(); m = size_menu.menu; }
        for (NSInteger i = 0; i < m.numberOfItems; i++) { id o = [m itemAtIndex:i].representedObject; if (sw ? [o isEqual:@[@(sw), @(sh)]] : [o isEqual:@"default"]) { if (w[0] == 'p') [size_menu selectItemAtIndex:i]; [m performActionForItemAtIndex:i]; } }
    }
    else if (!strcmp(w, "size")) { int sw = 0, sh = 0; sscanf(s + at + n, "%d %d", &sw, &sh); choose_size(sw, sh); }    // as the Settings window's menu; "size default" is the game's own
    else if (!strcmp(w, "settings")) {          // a picture of the Settings window, without showing it
        make_settings(delegate); settings_state(); NSView *v = settings.contentView;
        for (NSMenuItem *i in size_menu.itemArray) if (!i.separatorItem) port_log("size menu: %s%s", i == size_menu.selectedItem ? "[tick] " : "", i.title.UTF8String);
        [delegate menuNeedsUpdate:game_sizes]; for (NSMenuItem *i in game_sizes.itemArray) if (!i.separatorItem) port_log("View > Game Size: %s%s%s", i.state ? "[tick] " : "", i.title.UTF8String, i.enabled ? "" : " (not a choice)"); [v layoutSubtreeIfNeeded]; NSBitmapImageRep *r = [v bitmapImageRepForCachingDisplayInRect:v.bounds]; [v cacheDisplayInRect:v.bounds toBitmapImageRep:r];
        [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithFormat:@"%s/work/port/settings.png", port_root] atomically:YES];
    }
    else if (!strcmp(w, "wheel")) scrolled(0, 0, 0, 0, atof(s + at + n) * 30);
    else if (!strcmp(w, "option")) { held = atoi(s + at + n) ? NSEventModifierFlagOption : 0; post_flags(held); }
    else if (!strcmp(w, "up")) { sscanf(s + at + n, "%d %d", &x, &y); post_mouse(NSEventTypeLeftMouseDragged, x, y); kind = 1; up = (int)port_frames + 4; }
    else if (!strcmp(w, "rdown")) { sscanf(s + at + n, "%d %d", &x, &y); post_mouse(NSEventTypeMouseMoved, x, y); post_mouse(NSEventTypeRightMouseDown, x, y); }
    else if (!strcmp(w, "rup")) { sscanf(s + at + n, "%d %d", &x, &y); post_mouse(NSEventTypeRightMouseDragged, x, y); kind = 2; up = (int)port_frames + 4; }
    else if (!strcmp(w, "down")) { sscanf(s + at + n, "%d %d", &x, &y); post_mouse(NSEventTypeMouseMoved, x, y); post_mouse(NSEventTypeLeftMouseDown, x, y); }
    else { sscanf(s + at + n, "%d %d", &x, &y); post_mouse(NSEventTypeMouseMoved, x, y); if (strcmp(w, "move")) { kind = w[0] == 'r' ? 2 : 1; post_mouse(kind == 1 ? NSEventTypeLeftMouseDown : NSEventTypeRightMouseDown, x, y); up = (int)port_frames + 4; } }
    port_log("input at frame %u: %s, %.2f s", port_frames, w, port_seconds()); const char *q = strchr(s + at, ';'); at = q ? (size_t)(q + 1 - s) : strlen(s);
}
static void pump(void) {
    static BOOL turning;
    if (!pthread_main_np()) return;
    @autoreleasepool {
        fit_window(); port_hotkeys_frame(); const char *script = getenv("INPUT"); if (script && win) scripted(script);
        for (NSEvent *e; (e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]); ) {
            if (script && e.timestamp != SCRIPTED) { if (e.type == NSEventTypeAppKitDefined || e.type == NSEventTypeSystemDefined) [NSApp sendEvent:e]; continue; }
            if (settings && e.window == settings) { [NSApp sendEvent:e]; continue; }     // keys there are the window's, not the game's
            BOOL in = win && e.window == win && NSPointInRect([view convertPoint:e.locationInWindow fromView:nil], view.bounds);
            if (e.type != NSEventTypeAppKitDefined && e.type != NSEventTypeSystemDefined && e.type != NSEventTypeApplicationDefined) port_input_ns = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
            switch (e.type) {
            case NSEventTypeMouseMoved: case NSEventTypeLeftMouseDragged: case NSEventTypeRightMouseDragged: case NSEventTypeOtherMouseDragged: if (win && e.window == win) mouse(0x200, e); break;
            case NSEventTypeLeftMouseDown: if (in) { turning = trackpad() && e.modifierFlags & NSEventModifierFlagOption; mouse(turning ? 0x204 : 0x201, e); } break;   // Option-drag is a right-drag
            case NSEventTypeLeftMouseUp: if (win && e.window == win) mouse(turning ? 0x205 : 0x202, e), turning = 0; break;
            case NSEventTypeRightMouseDown: if (in) mouse(0x204, e); break;
            case NSEventTypeRightMouseUp: if (win && e.window == win) mouse(0x205, e); break;
            case NSEventTypeOtherMouseDown: if (in) mouse(0x207, e); break;
            case NSEventTypeOtherMouseUp: if (win && e.window == win) mouse(0x208, e); break;
            case NSEventTypeScrollWheel: if (in || !(e.phase || e.momentumPhase) || !trackpad()) scrolled(e.phase == NSEventPhaseBegan, e.phase || e.momentumPhase, (e.modifierFlags & NSEventModifierFlagOption) != 0, e.scrollingDeltaX, e.hasPreciseScrollingDeltas ? e.scrollingDeltaY : e.scrollingDeltaY * 30); break;
            case NSEventTypeMagnify: if (in && trackpad()) port_pinch(1 + e.magnification); break;
            case NSEventTypeRotate: if (in && trackpad()) port_twist(e.rotation); break;
            case NSEventTypeKeyDown: case NSEventTypeKeyUp: {
                if (e.modifierFlags & NSEventModifierFlagCommand) break;      // Cmd-Q and friends are the Mac's
                uint8_t v = e.keyCode < 128 ? VK[e.keyCode] : 0; if (v && !port_hotkeys_key(e.type == NSEventTypeKeyDown, v, e.isARepeat)) hle_input_key(e.type == NSEventTypeKeyDown, v, SC[v]);   // unless the port's hotkeys take it
                continue; }                                                   // not to AppKit: it would beep
            case NSEventTypeFlagsChanged: flags(e); break;
            default: break;
            }
            [NSApp sendEvent:e];
        }
    }
    port_lists();
    static BOOL active; if (active && !NSApp.active) port_hotkeys_let_go(); active = NSApp.active;      // a key let go in another app never comes back up here
    if (closing) { closing = 0; uint32_t h = win_h ? win_h : hle_first_hwnd(); if (h) hle_post_message(h, 0x10, 0, 0); }
    const char *shot = getenv("QUIT_AFTER"); static double t0; double now = CACurrentMediaTime(); if (!t0) t0 = now;
    if (shot && now - t0 > atof(shot)) { port_log("QUIT_AFTER reached"); hle_exit(0); }
}
void port_pump(void) { pump(); }

// ---- user32 calls that also change the Mac window; the originals are the next ones registered under the name
uint32_t hle_resolve_nth(const char *name, int nth);
static void next_shim(const char *n) { uint32_t v = hle_resolve_nth(n, 1); if (!v) hle_fatal("no second %s", n); recomp_lookup_import(v)(); }
static void u_ShowWindow(void) { uint32_t h = A32(0), show = A32(1); next_shim("ShowWindow"); if (show && !hle_window_parent(h) && !win) port_view(h); if (win && h == win_h) { if (show) [win orderFront:nil]; else [win orderOut:nil]; } }
static void u_ShowCursor(void) { next_shim("ShowCursor"); static int hidden; int want = !hle_cursor_shown(); if (want != hidden) { hidden = want; want ? [NSCursor hide] : [NSCursor unhide]; } }
static void u_MessageBoxA(void) {
    char t[2000], c[200]; snprintf(t, sizeof t, "%s", ASTR(1) ? ASTR(1) : ""); snprintf(c, sizeof c, "%s", ASTR(2) ? ASTR(2) : "Caesar IV");
    port_log("MessageBox: %s: %s", c, t);
    uint32_t type = A32(3) & 15, r = type == 4 ? 6 : type == 3 ? 6 : 1;
    if (!getenv("NO_DIALOGS")) @autoreleasepool { NSAlert *a = [NSAlert new]; a.messageText = @(c); a.informativeText = @(t) ?: @""; [a addButtonWithTitle:type >= 3 ? @"Yes" : @"OK"]; if (type) [a addButtonWithTitle:type >= 3 ? @"No" : @"Cancel"]; if ([a runModal] != NSAlertFirstButtonReturn) r = type >= 3 ? 7 : 2; }
    RET(r, 4);
}
static void u_LoadLibraryA(void) {                          // a translated library under any extension; Miles plug-ins without a translation are absent
    const char *n = ASTR(0) ? ASTR(0) : "", *b = n; for (const char *p = n; *p; p++) if (*p == '\\' || *p == '/') b = p + 1; const char *e = strrchr(b, '.'); size_t z = e ? (size_t)(e - b) : strlen(b);
    for (int i = 0; port_dlls[i].name; i++) if (strlen(port_dlls[i].name) == z && !strncasecmp(port_dlls[i].name, b, z)) RET(dll_base[i], 1);
    if (e && (!strcasecmp(e, ".asi") || !strcasecmp(e, ".m3d") || !strcasecmp(e, ".flt"))) { hle_set_last_error(126); RET(0, 1); }
    next_shim("LoadLibraryA");
}
const win32hle_shim port_user[] = { { "LoadLibraryA", u_LoadLibraryA }, { "ShowWindow", u_ShowWindow }, { "ShowCursor", u_ShowCursor }, { "MessageBoxA", u_MessageBoxA }, { 0, 0 } };

// ---- start
static void on_exit_(int code) { port_log("exit %d", code); }
char port_root[1024];
int main(int argc, char **argv) {
    realpath(".", port_root);
    setvbuf(stdout, 0, _IOLBF, 0); logf_ = fopen(getenv("PORT_LOG") ?: "work/port/port.log", "w");     // PORT_LOG: tests beside a game being played
    @autoreleasepool {
        port_seconds(); [NSUserDefaults.standardUserDefaults registerDefaults:@{ BATTERY30: @YES, THINK_RATE: @30, REST: @YES }];
        [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        delegate = [GameDelegate new]; NSApp.delegate = delegate;
        NSMenu *bar = [NSMenu new], *m = [NSMenu new]; NSMenuItem *it = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""]; [m addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","]; [m addItemWithTitle:@"Trackpad Controls" action:@selector(switchTrackpad:) keyEquivalent:@""]; [m addItem:NSMenuItem.separatorItem]; [m addItemWithTitle:@"Quit Caesar IV" action:@selector(terminate:) keyEquivalent:@"q"]; it.submenu = m;
        NSMenu *vm = [[NSMenu alloc] initWithTitle:@"View"]; NSMenuItem *fs = [vm addItemWithTitle:@"Enter Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
        fs.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagCommand; fs.target = delegate;
        game_sizes = [[NSMenu alloc] initWithTitle:@"Game Size"]; game_sizes.delegate = delegate; game_sizes.autoenablesItems = NO; [vm addItemWithTitle:@"Game Size" action:nil keyEquivalent:@""].submenu = game_sizes; [bar addItemWithTitle:@"View" action:nil keyEquivalent:@""].submenu = vm;
        NSApp.mainMenu = bar;
        [NSApp finishLaunching];
    }
    struct sigaction sa = { 0 }; sa.sa_sigaction = crashed; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; static char alt[1 << 20]; stack_t ss = { alt, sizeof alt, 0 }; sigaltstack(&ss, 0);
    int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT }; for (int i = 0; i < 6; i++) sigaction(sigs[i], &sa, 0);
    hle_mem_init(); win32hle_trace = port_trace("calls");
    start_screen = NSScreen.mainScreen; const char *ps = getenv("PORT_SCREEN"); if (ps && atoi(ps) >= 0 && atoi(ps) < (int)NSScreen.screens.count) start_screen = NSScreen.screens[atoi(ps)];   // a test's choice; 0 has the menu bar
    port_screen_panel(&port_screen_w, &port_screen_h); if (port_screen_w < 800) port_screen_w = 1280, port_screen_h = 800;      // the panel of the screen the game opens on
    const char *sz = getenv("SIZE"); if (sz) sscanf(sz, "%dx%d", &port_screen_w, &port_screen_h);
    const win32hle_shim *ours[] = { port_user, port_wide, port_misc, port_crt, port_gdi, port_audio, port_dinput, port_trackpad, port_hotkeys, port_animtables, port_skeleton_shims, port_pulse_shims, port_draw_shims }, *theirs[] = { win32hle_dinput, win32hle_dsound, win32hle_kernel32, win32hle_kernel32_ext, win32hle_kernel32_crt, win32hle_module, win32hle_user32, win32hle_winmm, win32hle_ole32, win32hle_advapi32, win32hle_wsock32 };
    for (size_t i = 0; i < sizeof ours / sizeof *ours; i++) win32hle_register(ours[i]);
    for (size_t i = 0; i < sizeof theirs / sizeof *theirs; i++) win32hle_register(theirs[i]);
    port_d3d_init(); port_xml_init(); port_script_init(); hle_dsound_register_com(); eh32_standalone_init();
    const char *user = getenv("PORT_USER") ? getenv("PORT_USER") : "work/port/user";   // tests give their own: settings and saves apart from the player's
    hle_set_drive('c', "original"); mkdir(user, 0755); hle_set_overlay("original", user);   // the game's own files are never written
    char cwd[1024]; realpath("original/game", cwd); char args[500] = "\"C:\\game\\CaesarIV.exe\""; for (int i = 1; i < argc; i++) strlcat(args, " ", sizeof args), strlcat(args, argv[i], sizeof args);
    hle_set_command_line(strdup(args)); hle_set_screen_size(port_screen_w, port_screen_h); hle_set_pump_hook(pump); hle_on_exit = on_exit_; hle_mark_main_thread();
    mach_enter();
    load_dlls(); load_game("work/lift/C4l.exe"); port_trackpad_init(); port_hotkeys_init(); port_animtables_init(); port_skeletons_init(); port_pulses_init(); port_draw_init(); port_walk_init(); chdir(cwd);
    if (getenv("WORKERS") && (!strcmp(getenv("WORKERS"), "test") || !strcmp(getenv("WORKERS"), "guard"))) port_workers_test();
    hle_call_guest(0x6AC89F, 0, NULL);            // the game's C runtime start, which calls WinMain
    port_log("the entry point returned"); return 0;
}
