// Caesar IV Installer: asks for the player's own copy of the game, makes Caesar IV.app from it on their Mac and puts that in Applications.
// The work is done by build.sh, which make.sh packs into Resources/source with all it needs except Apple's command line tools.
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <glob.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#define ICON_ONLY
#import "../tools/icon.m"
static NSString *env(const char *n) { const char *v = getenv(n); return v && *v ? @(v) : nil; }
static BOOL exists(NSString *p) { return [NSFileManager.defaultManager fileExistsAtPath:p]; }

@interface Page : NSView @property (copy) void (^dropped)(NSArray<NSURL *> *files); @end      // the window's content: the game can be dropped anywhere on it
@implementation Page
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)d { return self.dropped ? NSDragOperationCopy : NSDragOperationNone; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)d {
    NSArray *u = [d.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }]; if (!u.count || !self.dropped) return NO;
    dispatch_async(dispatch_get_main_queue(), ^{ if (self.dropped) self.dropped(u); }); return YES;
}
@end

@interface Installer : NSObject <NSApplicationDelegate> @end
@implementation Installer {
    NSWindow *win; Page *page; NSImageView *picture; NSTextField *title, *text; NSProgressIndicator *bar; NSButton *main_button, *other_button;
    NSString *work, *apps, *app, *game, *dll, *problem_log; pid_t running; BOOL stopping, quitting, drawn; NSTimer *timer; id activity; NSMutableArray *presses; int shots;
}
// ---- the window: one page, whose words and buttons change
- (void)say:(NSString *)t text:(NSString *)b main:(NSString *)m action:(SEL)ma other:(NSString *)o action:(SEL)oa {
    title.stringValue = t; text.stringValue = b; bar.hidden = win.level == NSNormalWindowLevel;      // pinned, it waits for Apple's tools
    main_button.hidden = !m; main_button.title = m ?: @""; main_button.action = ma; main_button.keyEquivalent = @"\r"; other_button.hidden = !o; other_button.title = o ?: @""; other_button.action = oa;
    for (NSButton *k in @[ main_button, other_button ]) { [k sizeToFit]; NSRect f = k.frame; f.size.width = MAX(f.size.width + 12, 96); f.origin.x = (k == main_button || main_button.hidden ? 560 - 20 : main_button.frame.origin.x - 8) - f.size.width; f.origin.y = 16; k.frame = f; }
    [self shot:t];
}
- (void)shot:(NSString *)name {      // tests only: a picture of each page, and buttons pressed by name
    NSString *to = env("INSTALLER_SHOTS"); if (!to) return;
    [page layoutSubtreeIfNeeded]; NSBitmapImageRep *r = [page bitmapImageRepForCachingDisplayInRect:page.bounds]; [page cacheDisplayInRect:page.bounds toBitmapImageRep:r];
    [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[to stringByAppendingPathComponent:[NSString stringWithFormat:@"%02d.png", shots++]] atomically:YES];
    fprintf(stderr, "page %02d: %s | %s | [%s] [%s]\n", shots - 1, name.UTF8String, text.stringValue.UTF8String, main_button.hidden ? "" : main_button.title.UTF8String, other_button.hidden ? "" : other_button.title.UTF8String);
    for (NSButton *k in @[ main_button, other_button ]) if (!k.hidden && [presses.firstObject isEqual:k.title]) { [presses removeObjectAtIndex:0]; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [k performClick:nil]; }); break; }
}
- (NSTextField *)label:(NSRect)f font:(NSFont *)font { NSTextField *l = [NSTextField wrappingLabelWithString:@""]; l.frame = f; l.font = font; l.selectable = NO; [page addSubview:l]; return l; }
- (NSButton *)button { NSButton *b = [NSButton buttonWithTitle:@"" target:self action:nil]; [page addSubview:b]; return b; }
- (void)makeWindow {
    win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 560, 240) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
    win.title = @"Caesar IV Installer"; win.releasedWhenClosed = NO; page = [[Page alloc] initWithFrame:NSMakeRect(0, 0, 560, 240)]; win.contentView = page; [page registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    picture = [[NSImageView alloc] initWithFrame:NSMakeRect(20, 92, 128, 128)]; picture.image = NSApp.applicationIconImage; picture.imageScaling = NSImageScaleProportionallyUpOrDown; [picture unregisterDraggedTypes]; [page addSubview:picture];
    title = [self label:NSMakeRect(164, 186, 376, 30) font:[NSFont systemFontOfSize:20 weight:NSFontWeightSemibold]]; text = [self label:NSMakeRect(164, 86, 376, 94) font:[NSFont systemFontOfSize:13]];
    bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(164, 66, 376, 20)]; bar.indeterminate = NO; bar.maxValue = 1; [page addSubview:bar]; main_button = [self button]; other_button = [self button];
    [win center]; if (env("INSTALLER_SHOTS")) [win orderBack:nil]; else [win makeKeyAndOrderFront:nil];
}
// ---- running a program: in a group of its own, so that build.sh and all it starts can be stopped together. What it says goes to a file
- (NSString *)said { return [NSString stringWithContentsOfFile:[work stringByAppendingPathComponent:@"installer.log"] encoding:NSUTF8StringEncoding error:nil] ?: @""; }
- (void)run:(NSArray<NSString *> *)args with:(NSDictionary *)more then:(void (^)(int status))then {
    NSMutableDictionary *e = [NSProcessInfo.processInfo.environment mutableCopy]; for (NSString *k in @[ @"DEV", @"CHECK", @"DLL" ]) [e removeObjectForKey:k]; [e addEntriesFromDictionary:more];
    char *argv[16] = { 0 }, **envp = calloc(e.count + 1, sizeof *envp); int n = 0; for (NSString *a in args) argv[n++] = strdup(a.UTF8String); n = 0; for (NSString *k in e) envp[n++] = strdup([NSString stringWithFormat:@"%@=%@", k, e[k]].UTF8String);
    posix_spawnattr_t at; posix_spawnattr_init(&at); posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP); posix_spawnattr_setpgroup(&at, 0);
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa); posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, [work stringByAppendingPathComponent:@"installer.log"].fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0644); posix_spawn_file_actions_adddup2(&fa, 1, 2);
    pid_t p = 0; int bad = posix_spawn(&p, argv[0], &fa, &at, argv, envp); posix_spawnattr_destroy(&at); posix_spawn_file_actions_destroy(&fa); for (int i = 0; argv[i]; i++) free(argv[i]); for (int i = 0; envp[i]; i++) free(envp[i]); free(envp);
    if (bad) { then(127); return; }
    running = p; dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        int st = 0; while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
        dispatch_async(dispatch_get_main_queue(), ^{ self->running = 0; then(WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st)); });
    });
}
- (void)build:(NSDictionary *)more then:(void (^)(int status))then {
    NSMutableDictionary *e = [@{ @"AGAIN": @"Choose Try Again" } mutableCopy]; if (dll) e[@"DLL"] = dll; [e addEntriesFromDictionary:more];
    NSMutableArray *a = [@[ @"/bin/bash", [work stringByAppendingPathComponent:@"build.sh"], apps ] mutableCopy]; if (game) [a addObject:game]; [self run:a with:e then:then];
}
// ---- the pages
- (BOOL)installed { return exists([app stringByAppendingPathComponent:@"Contents/Resources/original/game/CaesarIV.exe"]); }
- (void)start {
    page.dropped = nil; problem_log = nil;
    [self run:@[ @"/bin/sh", @"-c", @"xcode-select -p && xcrun clang --version && python3 -c pass" ] with:@{} then:^(int st) { if (st) [self needTools]; else [self ask]; }];      // needs no window of Apple's
}
- (void)needTools {
    [self pin:YES]; [self say:@"Continue in Apple's window" text:@"Choose Install there, and agree to the licence. Making the app takes Apple's command line tools, which are not on this Mac yet.\n\nWaiting for them. Can't see Apple's window?" main:@"Show Apple's Window" action:@selector(installTools:) other:@"Quit" action:@selector(quit:)];
    [self installTools:nil]; [self waitForTools];
}
- (void)waitForTools {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        [self run:@[ @"/bin/sh", @"-c", @"xcode-select -p && xcrun clang --version && python3 -c pass" ] with:@{} then:^(int st) { if (st) { [self waitForTools]; return; } [self pin:NO]; if (!env("INSTALLER_SHOTS")) [self->win makeKeyAndOrderFront:nil]; [self ask]; }];
    });
}
// Apple's window opens in the middle of the screen, where ours is, and has no icon in the Dock. So ours goes to the bottom and stays above all other
// windows while it waits, and Apple's comes to the front
- (void)pin:(BOOL)on {
    win.level = on ? NSFloatingWindowLevel : NSNormalWindowLevel; if (env("INSTALLER_SHOTS")) win.alphaValue = !on;      // tests stay out of sight
    bar.hidden = !on; bar.indeterminate = on; if (on) [bar startAnimation:nil]; else [bar stopAnimation:nil];
}
static NSString *const APPLES = @"com.apple.dt.CommandLineTools.installondemand";
- (void)showApples:(int)tries {
    NSRunningApplication *a = [NSRunningApplication runningApplicationsWithBundleIdentifier:APPLES].firstObject;
    if (a.finishedLaunching) { [NSApp yieldActivationToApplicationWithBundleIdentifier:APPLES]; [a activateFromApplication:NSRunningApplication.currentApplication options:NSApplicationActivateAllWindows]; }
    else if (tries) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 4), dispatch_get_main_queue(), ^{ [self showApples:tries - 1]; });
}
- (void)installTools:(id)s {
    NSRect f = (win.screen ?: NSScreen.mainScreen).visibleFrame; [win setFrameOrigin:NSMakePoint(NSMidX(f) - win.frame.size.width / 2, NSMinY(f) + 20)];
    if (env("INSTALLER_SHOTS")) { fprintf(stderr, "would open Apple's window; ours is at %s of %s\n", NSStringFromRect(win.frame).UTF8String, NSStringFromRect(f).UTF8String); return; }
    if (![NSRunningApplication runningApplicationsWithBundleIdentifier:APPLES].count) {
        pid_t p; char *a[] = { "/usr/bin/xcode-select", "--install", 0 }; extern char **environ; if (!posix_spawn(&p, a[0], 0, 0, a, environ)) dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ waitpid(p, 0, 0); });
    }
    [self showApples:40];
}
- (void)listen { __weak Installer *me = self; page.dropped = ^(NSArray<NSURL *> *f) { [me use:f]; }; }
- (void)ask {
    [self listen];
    if (game) { [self check]; return; }      // it was dropped on the installer's icon
    if (self.installed) { picture.image = [NSWorkspace.sharedWorkspace iconForFile:app]; [self say:@"Caesar IV is installed" text:@"The installer can update it. Your saved games and settings stay, and it doesn't need your copy of the game again." main:@"Update" action:@selector(make:) other:@"Quit" action:@selector(quit:)]; }
    else [self say:@"Choose your copy of Caesar IV" text:@"This makes a Mac app from your own copy of the game, which is only read. Choose a disk image or a setup program with the game, or the folder it is installed in. You can also drag it here." main:@"Choose Game…" action:@selector(choose:) other:@"Quit" action:@selector(quit:)];
}
- (void)choose:(id)s {
    NSOpenPanel *p = [NSOpenPanel openPanel]; p.canChooseDirectories = YES; p.prompt = @"Choose"; p.message = @"Choose a disk image or a setup program with Caesar IV, or the folder it is installed in."; NSString *pick = env("INSTALLER_CHOOSE"); if (pick) p.directoryURL = [NSURL fileURLWithPath:pick];      // tests only: where it opens
NSMutableArray *t = [@[ UTTypeFolder, UTTypeDiskImage, UTTypeArchive ] mutableCopy]; for (NSString *x in @[ @"exe", @"iso", @"img", @"cdr", @"msi" ]) { UTType *u = [UTType typeWithFilenameExtension:x]; if (u) [t addObject:u]; } p.allowedContentTypes = t;
    [p beginSheetModalForWindow:win completionHandler:^(NSModalResponse r) { if (r == NSModalResponseOK) [self use:p.URLs]; }];
}
- (void)chooseDLL:(id)s {
    NSOpenPanel *p = [NSOpenPanel openPanel]; p.prompt = @"Choose"; p.message = @"Choose d3dx9_29.dll."; UTType *t = [UTType typeWithFilenameExtension:@"dll"]; if (t) p.allowedContentTypes = @[ t ];
    [p beginSheetModalForWindow:win completionHandler:^(NSModalResponse r) { if (r == NSModalResponseOK) { self->dll = p.URL.path; [self check]; } }];
}
- (void)use:(NSArray<NSURL *> *)files {      // build.sh finds the game in whatever it is
    if (timer) return;
    for (NSURL *u in files) if ([u.lastPathComponent.lowercaseString isEqual:@"d3dx9_29.dll"]) dll = u.path; else game = u.path;
    if (page.dropped) [self check];
}
- (void)check {      // build.sh itself says whether the game is the right one and everything is there
    if (!game && !self.installed) { [self ask]; return; }
    page.dropped = nil; [self build:@{ @"CHECK": @"1" } then:^(int st) {
        [self listen];
        if (st) [self problem:st]; else [self make:nil];
    }];
}
- (void)make:(id)s {
    stopping = NO; drawn = NO; page.dropped = nil; unlink([work stringByAppendingPathComponent:@"work/build/original/game"].fileSystemRepresentation);      // build.sh links the game it found there
    [self say:@"Making Caesar IV" text:@"" main:nil action:nil other:@"Stop" action:@selector(stop:)]; bar.doubleValue = 0; bar.hidden = NO;
    activity = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiated reason:@"Making Caesar IV"]; timer = [NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(progress:) userInfo:nil repeats:YES];
    [self build:@{} then:^(int st) {
        [self->timer invalidate]; self->timer = nil; [NSProcessInfo.processInfo endActivity:self->activity]; self->activity = nil;
        if (self->quitting) { [NSApp replyToApplicationShouldTerminate:YES]; return; }
        if (self->stopping) { self->game = nil; [self ask]; } else if (st) [self problem:st]; else [self done];
    }]; [self progress:nil];
}
- (int)count:(const char *)what {
    int n = 0; for (int i = 0; i < 2; i++) { glob_t g; char p[1200]; snprintf(p, sizeof p, "%s/work/lift/%s%s", work.fileSystemRepresentation, i ? "dll/*/" : strcmp(what, "c") ? "" : "gen2/", strcmp(what, "c") ? "mt/recomp_0*.o" : "recomp_0*.c"); if (!glob(p, GLOB_NOSORT, 0, &g)) n += g.gl_pathc; globfree(&g); } return n;
}
- (void)progress:(id)s {      // each part's share is about what it takes
    NSString *log = self.said; BOOL (^did)(NSString *) = ^BOOL(NSString *w) { return [log containsString:[@"  done " stringByAppendingString:w]]; };
    BOOL found = did(@"finding the game's functions"), lifted = did(@"translating the game to C"), dx = did(@"translating the library d3dx9_29"), compiled = did(@"compiling the game"); double f = 0.02 + 0.15 * found + 0.12 * lifted + 0.32 * dx; NSString *t;
    NSString *art = [work stringByAppendingPathComponent:@"work/build/original/game/Data/Graphics/interface/backgrounds/splash_1_1.tga"];
    if (!drawn && exists(art)) {      // from here on, the game's own icon
        drawn = YES; NSBitmapImageRep *r = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:art]]; NSImage *i = [[NSImage alloc] initWithSize:NSMakeSize(128, 128)]; if (r) { [i addRepresentation:draw_icon(r, 256)]; picture.image = i; }
    }
    if ([log containsString:@"Unpacking "] && !did(@"unpacking the game")) { f = 0; t = [NSString stringWithFormat:@"Unpacking %@…", game.lastPathComponent]; }
    else if ([log containsString:@"Downloading d3dx9_29.dll"] && !did(@"downloading d3dx9_29.dll")) {
        double mb = [NSFileManager.defaultManager attributesOfItemAtPath:[work stringByAppendingPathComponent:@"work/build/directx/directx_redist.exe"] error:nil].fileSize / 1e6; f = 0.02 * MIN(1, mb / 53); t = [NSString stringWithFormat:mb > 53 ? @"Downloading a file from Microsoft: %.0f MB" : @"Downloading a file from Microsoft: %.0f of 53 MB", mb];
    } else if (!found) t = @"Finding the game's code…"; else if (!lifted) t = @"Translating the game…"; else if (!dx) t = @"Translating its graphics code…";
    else { int c = [self count:"c"], o = MIN([self count:"o"], c); f = 0.61 + (c ? 0.34 * o / c : 0); t = compiled ? @"Putting the app together…" : [NSString stringWithFormat:@"Compiling: %d of %d parts", o, c]; if (compiled) f = 0.96; }
    if (stopping) t = @"Stopping…"; bar.doubleValue = MAX(bar.doubleValue, f); t = [NSString stringWithFormat:@"%@\n\nYou can use the Mac meanwhile.", t];
    if (![t isEqual:text.stringValue]) { BOOL count = [[t componentsSeparatedByString:@":"][0] isEqual:[text.stringValue componentsSeparatedByString:@":"][0]]; text.stringValue = t; if (!count) [self shot:title.stringValue]; }
}
- (void)stop:(id)s { if (running) { stopping = YES; kill(-running, SIGTERM); [self progress:nil]; } }
- (void)problem:(int)st {
    if (st == 4) {      // build.sh found no d3dx9_29.dll and could not download it
        [self listen]; [self say:@"One more file is needed" text:[NSString stringWithFormat:@"%@Microsoft's d3dx9_29.dll could not be downloaded, and the game needs it. Check the internet connection and try again, or choose the file: on the Windows PC where the game is installed, it is in C:\\Windows\\SysWOW64.", dll ? @"That was another version of the file. " : @""] main:@"Try Again" action:@selector(again:) other:@"Choose File…" action:@selector(chooseDLL:)]; return;
    }
    NSString *l = self.said; NSRange r = [l rangeOfString:@"Stopped: " options:NSBackwardsSearch]; BOOL log = !r.length; NSString *t = r.length ? [l substringFromIndex:NSMaxRange(r)] : @"The installer's log says more."; t = [t stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    problem_log = @"installer.log"; r = [t rangeOfString:@"work/build/[A-Za-z0-9_]+\\.log" options:NSRegularExpressionSearch]; if (r.length) { log = YES; problem_log = [t substringWithRange:r]; t = [t stringByReplacingOccurrencesOfString:[NSString stringWithFormat:@" The whole log is %@.", problem_log] withString:@""]; }
    t = [[[t substringToIndex:MIN(1, t.length)] uppercaseString] stringByAppendingString:[t substringFromIndex:MIN(1, t.length)]]; [self listen];
    [self say:@"The installer stopped" text:t main:@"Try Again" action:@selector(again:) other:log ? @"Show Log" : game ? @"Choose Another Copy…" : @"Quit" action:log ? @selector(showLog:) : game ? @selector(choose:) : @selector(quit:)];
}
- (void)again:(id)s { [self check]; }
- (void)showLog:(id)s { [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:[work stringByAppendingPathComponent:problem_log]]]; }
- (void)done {
    if ([work.lastPathComponent isEqual:@"Caesar IV Installer"]) [NSFileManager.defaultManager removeItemAtPath:work error:nil];      // 2 GB that only a build needs
    picture.image = [[NSImage alloc] initWithContentsOfFile:[app stringByAppendingPathComponent:@"Contents/Resources/Caesar IV.icns"]]; [self say:@"Caesar IV is ready" text:@"It is in your Applications folder, and opens like any other app. You don't need this installer any more, except for updating." main:@"Open Caesar IV" action:@selector(play:) other:@"Show in Finder" action:@selector(show:)];
}
- (void)play:(id)s { [NSWorkspace.sharedWorkspace openApplicationAtURL:[NSURL fileURLWithPath:app] configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:^(NSRunningApplication *a, NSError *x) { dispatch_async(dispatch_get_main_queue(), ^{ [NSApp terminate:nil]; }); }]; }
- (void)show:(id)s { [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:app] ]]; }
- (void)quit:(id)s { [NSApp terminate:nil]; }
- (void)licences:(id)s { [NSWorkspace.sharedWorkspace openURL:[NSBundle.mainBundle URLForResource:@"Licences" withExtension:@"txt"]]; }
// ---- the app
- (void)application:(NSApplication *)a openURLs:(NSArray<NSURL *> *)u { if (!timer) [self use:u]; }      // not while it works on another
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)a {
    if (!timer) return NSTerminateNow;
    NSAlert *q = [NSAlert new]; q.messageText = @"Stop making Caesar IV?"; q.informativeText = @"The installer goes on from there the next time you open it."; [q addButtonWithTitle:@"Keep Going"]; [q addButtonWithTitle:@"Stop and Quit"];
    if ([q runModal] == NSAlertFirstButtonReturn) { [win makeKeyAndOrderFront:nil]; return NSTerminateCancel; }
    if (!timer) return NSTerminateNow;
    quitting = YES; [self stop:nil]; return NSTerminateLater;
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    NSFileManager *f = NSFileManager.defaultManager; apps = env("INSTALL_TO"); presses = [[env("INSTALLER_PRESS") componentsSeparatedByString:@","] mutableCopy];      // tests only
    if (!apps) apps = [f isWritableFileAtPath:@"/Applications"] ? @"/Applications" : [NSSearchPathForDirectoriesInDomains(NSApplicationDirectory, NSUserDomainMask, YES)[0] stringByStandardizingPath];
    app = [apps stringByAppendingPathComponent:@"Caesar IV.app"]; work = [NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES)[0] stringByAppendingPathComponent:@"Caesar IV Installer"];
    [self makeWindow]; [f createDirectoryAtPath:work withIntermediateDirectories:YES attributes:nil error:nil];
    // build.sh works in a copy: nothing may be written inside this app. What an earlier run of the installer made stays in work/
    [self run:@[ @"/bin/sh", @"-c", @"rsync -a --delete --exclude /work --exclude /installer.log \"$1/\" \"$2/\" && cd \"$2\" && xattr -dr com.apple.quarantine build.sh tools port third_party carried", @"sh", [NSBundle.mainBundle pathForResource:@"source" ofType:nil] ?: @"", work ] with:@{} then:^(int st) { if (st) [self problem:st]; else [self start]; }];
}
@end
int main(void) { @autoreleasepool {
    NSApplication *a = NSApplication.sharedApplication; a.activationPolicy = NSApplicationActivationPolicyRegular; static Installer *me; me = [Installer new]; a.delegate = me;
    NSMenu *all = [NSMenu new], *m = [NSMenu new]; [all addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = m;
    [m addItemWithTitle:@"About Caesar IV Installer" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""]; [m addItemWithTitle:@"Licences" action:@selector(licences:) keyEquivalent:@""]; [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:@"Hide Caesar IV Installer" action:@selector(hide:) keyEquivalent:@"h"]; [m addItemWithTitle:@"Quit Caesar IV Installer" action:@selector(terminate:) keyEquivalent:@"q"]; a.mainMenu = all; [a run];
} return 0; }
