// Screens and the game's size: the sizes a Mac screen shows with its own pixels (the game's resolution list and the
// Settings window offer them), the size that fills it in full screen, and the game's own settings for size and full
// screen, read and written through the game's own settings store, which keeps them in CaesarIV.ini.
//
// Sizes are the panel's own pixels. On the MacBook a point is 2 of them. On a 4K display set to look like 2560 x 1440,
// macOS draws 5,120 x 2,880 and shrinks that onto 3,840 x 2,160, so a point is 1.5 of the panel's pixels there.
#import <AppKit/AppKit.h>
#include <pthread.h>
#include "port.h"

NSScreen *port_game_screen(void);              // main.m: the screen the game's window is on, or will open on
static CGDirectDisplayID display_of(NSScreen *s) { return [s.deviceDescription[@"NSScreenNumber"] unsignedIntValue]; }

// The panel's own size: the largest mode macOS marks native (kDisplayModeNativeFlag), else the current mode's pixels
static void panel_of(NSScreen *s, int *w, int *h) {
    CGDirectDisplayID d = display_of(s); *w = *h = 0;
    NSArray *modes = CFBridgingRelease(CGDisplayCopyAllDisplayModes(d, (__bridge CFDictionaryRef)@{ (id)kCGDisplayShowDuplicateLowResolutionModes: @YES }));
    for (id m in modes) { CGDisplayModeRef r = (__bridge CGDisplayModeRef)m; int mw = (int)CGDisplayModeGetPixelWidth(r), mh = (int)CGDisplayModeGetPixelHeight(r);
        if (CGDisplayModeGetIOFlags(r) & 0x02000000 && (long)mw * mh > (long)*w * *h) *w = mw, *h = mh; }
    if (!*w) { CGDisplayModeRef c = CGDisplayCopyDisplayMode(d); if (c) *w = (int)CGDisplayModeGetPixelWidth(c), *h = (int)CGDisplayModeGetPixelHeight(c), CGDisplayModeRelease(c); }
    if (!*w) *w = (int)(s.frame.size.width * s.backingScaleFactor), *h = (int)(s.frame.size.height * s.backingScaleFactor);
}
double port_pixels_per_point(NSScreen *s) {     // the panel's pixels in a point of the screen
    if (!s) return 1; int w, h; panel_of(s, &w, &h); double k = w / s.frame.size.width; return k > 0 ? k : 1;
}
void port_screen_panel(int *w, int *h) { panel_of(port_game_screen(), w, h); }
// The full screen area: the whole screen, less the band beside the notch, which macOS keeps out of full screen windows.
// The band is the menu bar's height (33 points on a 16-inch MacBook Pro), a point more than the notch's safe area; with
// the menu bar hidden on the desktop that height can't be read, so the size full screen really had is remembered.
static NSString *full_key(NSScreen *s) { return [NSString stringWithFormat:@"FullScreenSize %@ %.0fx%.0f", s.localizedName, s.frame.size.width, s.frame.size.height]; }
void port_full_screen_seen(NSSize points) {     // main.m, in full screen: the content's size
    NSScreen *s = port_game_screen(); if (fabs(points.width - s.frame.size.width) > 1) return;      // not the whole width: not a real full screen
    [NSUserDefaults.standardUserDefaults setObject:NSStringFromSize(points) forKey:full_key(s)];
}
void port_best_size(int *w, int *h) {
    NSScreen *s = port_game_screen(); double k = port_pixels_per_point(s); NSEdgeInsets i = s.safeAreaInsets;
    NSString *seen = [NSUserDefaults.standardUserDefaults stringForKey:full_key(s)]; NSSize z = seen ? NSSizeFromString(seen) : NSZeroSize;
    if (z.width > 0 && z.height > 0) { *w = (int)lround(z.width * k), *h = (int)lround(z.height * k); return; }
    double top = i.top > 0 ? fmax(i.top, NSMaxY(s.frame) - NSMaxY(s.visibleFrame)) : 0;      // no notch: full screen hides the menu bar
    *w = (int)lround((s.frame.size.width - i.left - i.right) * k), *h = (int)lround((s.frame.size.height - top - i.bottom) * k);
}
int port_screen_hz(void) { NSInteger r = port_game_screen().maximumFramesPerSecond; return r > 0 ? (int)r : 60; }

// Every size the screen shows with its own pixels, smallest first: its modes no larger than the panel, and the full
// screen area, which is no mode where there is a notch. Under 800 x 600 the game's screens don't fit.
static int by_size(const void *a, const void *b) { const int *x = a, *y = b; return x[0] != y[0] ? x[0] - y[0] : x[1] - y[1]; }
int port_screen_sizes(int (*out)[2], int max) {
    NSScreen *s = port_game_screen(); int pw, ph; __block int n = 0; panel_of(s, &pw, &ph);
    void (^add)(int, int) = ^(int w, int h) {
        if (w < 800 || h < 600 || w > pw || h > ph || n >= max) return;
        for (int i = 0; i < n; i++) if (out[i][0] == w && out[i][1] == h) return;
        out[n][0] = w, out[n][1] = h, n++;
    };
    NSArray *modes = CFBridgingRelease(CGDisplayCopyAllDisplayModes(display_of(s), (__bridge CFDictionaryRef)@{ (id)kCGDisplayShowDuplicateLowResolutionModes: @YES }));
    for (id m in modes) { CGDisplayModeRef r = (__bridge CGDisplayModeRef)m; if (CGDisplayModeIsUsableForDesktopGUI(r)) add((int)CGDisplayModeGetPixelWidth(r), (int)CGDisplayModeGetPixelHeight(r)); }
    int bw, bh; port_best_size(&bw, &bh); add(bw, bh);
    qsort(out, (size_t)n, sizeof *out, by_size);
    return n;
}

// ---- the game's settings store (0x4988C0 gives it): GetInt 0x80EA60 (key, &value) -> found, SetInt 0x80E9A0 (key, value),
// Save 0x562B60 writes CaesarIV.ini. The keys are the game's own string objects. At start the game copies the store into
// what it runs with (0x8C7AB0), so a value set here takes effect at the next start, as one chosen in its own Settings
// screen does, and its own saves keep it. What it runs with now: width 0xD1D314, height 0xD1D310. Its defaults, which
// "Reset Defaults" and a settings file without the keys give: width 0xD1D080, height 0xD1D07C, full screen 0xD1D0E6.
enum { STORE = 0x4988C0, GET_INT = 0x80EA60, SET_INT = 0x80E9A0, SAVE = 0x562B60 };
static const struct { const char *name; uint32_t key; } KEYS[] = { { "Game Window Width", 0xD1CECC }, { "Game Window Height", 0xD1CEC8 }, { "Full Screen Mode", 0xD1CEF0 } };
uint32_t port_call_this(uint32_t fn, uint32_t self, int n, const uint32_t *a) {     // a __thiscall (or a __cdecl without arguments); the callee pops its arguments
    uint32_t esp0 = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, a[i]);
    PUSH32(g_esp, RECOMP_RETADDR); g_ecx = self;
    recomp_resolve(fn)();
    if (g_esp != esp0) hle_fatal("settings: %08X left the stack at %08X, not %08X", fn, g_esp, esp0);
    return g_eax;
}
static uint32_t key_of(const char *name) { for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) if (!strcmp(KEYS[i].name, name)) return KEYS[i].key; hle_fatal("no setting %s", name); return 0; }
static int ready(void) { return pthread_main_np() && MEM32(0xD1CECC) && MEM32(0xD1CEF0); }    // the game's thread, after its static constructors made the keys
int port_game_setting(const char *name, int *v) {
    if (!ready()) return 0;
    uint32_t box = hle_va(hle_alloc(4)); MEM32(box) = 0; uint32_t a[2] = { key_of(name), box };
    int found = (port_call_this(GET_INT, port_call_this(STORE, 0, 0, NULL), 2, a) & 0xFF) != 0; *v = (int)MEM32(box); hle_free(hle_ptr(box));
    return found;
}
int port_set_game_setting(const char *name, int v) {    // into the store, then CaesarIV.ini; 0 if the game isn't ready for it
    if (!ready()) return 0;
    int was; if (port_game_setting(name, &was) && was == v) return 1;
    uint32_t a[2] = { key_of(name), (uint32_t)v }; port_call_this(SET_INT, port_call_this(STORE, 0, 0, NULL), 2, a);
    port_call_this(SAVE, port_call_this(STORE, 0, 0, NULL), 0, NULL);
    port_log("game setting \"%s\" %d (was %d), written to CaesarIV.ini", name, v, was);
    return 1;
}
void port_game_size_now(int *w, int *h) { *w = (int)MEM32(0xD1D314), *h = (int)MEM32(0xD1D310); }
void port_game_size_default(int *w, int *h) { *w = (int)MEM32(0xD1D080), *h = (int)MEM32(0xD1D07C); }

// ---- what a start needs in CaesarIV.ini, put there before the game reads it:
// - A graphics level. On a first start ("Use default graphics quality" not 0) the game asks Windows (WMI) for the speed of the processor and the memory,
//   picks a level of 0 to 4 and applies its table of that level's settings. Here nobody answers, so every setting becomes 0, draw distances too, and the
//   first mission crashes: 0x8705B0 then reads past its list. The table also holds a size, 1024 x 768, so giving the game a level isn't enough. LEVEL is
//   what the game writes for level 2, the one the port was played at.
// - In full screen, a size this display has. For any other the game takes the next larger one, but draws the city only as large as the one it asked for.
// So a new player gets full screen, the game's own default, at the size that fills the display.
static const struct { const char *name; int v; } LEVEL[] = { { "Use default graphics quality", 0 }, { "Attachment Clipping Distance", 600 }, { "Display Sky Detail", 1 }, { "Figure Clipping Distance", 600 },
    { "LOD Index Modifier", 5 }, { "MasterParticleDensity", 50 }, { "PostGlareEnabled", 0 }, { "Rear Clipping Plane", 1200 }, { "Wait for VSync", 0 }, { "Water Shader Detail", 0 } };
void port_start_settings(const char *user) { @autoreleasepool {
    NSString *mine = [@(user) stringByAppendingPathComponent:@"game/CaesarIV.ini"]; NSData *d = [NSData dataWithContentsOfFile:mine] ?: [NSData dataWithContentsOfFile:@"original/game/CaesarIV.ini"];
    NSString *t = d ? [[NSString alloc] initWithData:d encoding:NSUTF16StringEncoding] : @""; if (!t) { port_log("settings: CaesarIV.ini can't be read, left as it is"); return; }
    NSMutableArray<NSString *> *lines = [NSMutableArray new]; for (NSString *l in [t componentsSeparatedByString:@"\r\n"]) if (l.length) [lines addObject:l];
    NSUInteger (^at)(NSString *) = ^(NSString *k) { return [lines indexOfObjectPassingTest:^BOOL(NSString *l, NSUInteger i, BOOL *stop) { return [l hasPrefix:[k stringByAppendingString:@"\t"]]; }]; };
    int (^get)(NSString *, int) = ^(NSString *k, int none) { NSUInteger i = at(k); return i == NSNotFound ? none : [lines[i] substringFromIndex:k.length + 1].intValue; };
    __block int changed = 0;
    void (^set)(NSString *, int) = ^(NSString *k, int v) {
        NSUInteger i = at(k); NSString *l = [NSString stringWithFormat:@"%@\t%d", k, v]; if (i == NSNotFound) [lines addObject:l]; else lines[i] = l;
        changed = 1; port_log("settings: \"%s\" %d for this start", k.UTF8String, v);
    };
    if (get(@"Use default graphics quality", 1) || !get(@"Rear Clipping Plane", 1)) for (size_t i = 0; i < sizeof LEVEL / sizeof *LEVEL; i++) set(@(LEVEL[i].name), LEVEL[i].v);     // 0: from such a start
    if (get(@"Master Quality", -1) < 0) set(@"Master Quality", 2);
    if (get(@"Shadow Support", -1) < 0) set(@"Shadow Support", 1);
    if (get(@"Full Screen Mode", 1)) {
        int sizes[128][2], n = port_screen_sizes(sizes, 128), w = get(@"Game Window Width", 0), h = get(@"Game Window Height", 0), has = 0;
        for (int i = 0; i < n; i++) has |= sizes[i][0] == w && sizes[i][1] == h;
        if (!has) { port_best_size(&w, &h); set(@"Game Window Width", w); set(@"Game Window Height", h); }
    }
    if (!changed) return;
    NSMutableData *out = [NSMutableData dataWithBytes:"\xFF\xFE" length:2]; [out appendData:[[[lines componentsJoinedByString:@"\r\n"] stringByAppendingString:@"\r\n"] dataUsingEncoding:NSUTF16LittleEndianStringEncoding]];
    [NSFileManager.defaultManager createDirectoryAtPath:mine.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    if (![out writeToFile:mine atomically:YES]) port_log("settings: can't write %s", mine.UTF8String);
} }
