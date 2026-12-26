#include <mach/mach.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#include <math.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <dlfcn.h>
#include <sys/ucontext.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include "port.h"
#include "pe_loader.h"
void ios_show_launcher(UIWindow *win, NSString *gameDir, void (^onPlay)(void));
extern char port_root[], port_made[];
void port_start_settings(const char *user);

void eh32_standalone_init(void);
void port_d3d_init(void);
void port_xml_init(void);
void port_script_init(void);

static FILE *logf_;
void port_log(const char *f, ...) {
    char b[4000]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    size_t n = strlen(b); while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
    fprintf(stderr, "[port] %s\n", b);
    if (logf_) { fprintf(logf_, "%s\n", b); fflush(logf_); }
}

int port_trace(const char *t) {
    static const char *e = (const char *)1, *asked[64]; static int answer[64], n;
    int k = __atomic_load_n(&n, __ATOMIC_ACQUIRE);
    for (int i = 0; i < k; i++) if (asked[i] == t) return answer[i];
    if (e == (const char *)1) e = getenv("TRACE");
    int r = 0;
    if (e && !strcmp(e, "all")) r = 1;
    else if (e) for (const char *p = e; (p = strstr(p, t)); p++)
        if ((p == e || p[-1] == ',') && (!p[strlen(t)] || p[strlen(t)] == ',')) { r = 1; break; }
    if (pthread_main_np() && k < 64) { asked[k] = t; answer[k] = r; __atomic_store_n(&n, k + 1, __ATOMIC_RELEASE); }
    return r;
}

void port_backtrace(void) {
    void *f[400]; int n = backtrace(f, 400), shown = 0; char **s = backtrace_symbols(f, n);
    for (int i = 1; i < n && shown < 40; i++) {
        char *p = strstr(s[i], "sub_");
        if (!p) { p = strstr(s[i], "0x"); p = p ? strchr(p, ' ') : s[i]; }
        fprintf(stderr, "    %s\n", p ? p : s[i]); shown++;
    }
    free(s);
}

static void crashed(int sig, siginfo_t *si, void *u) {
    static volatile int once; if (once++) _exit(9);
    uint64_t a = (uint64_t)si->si_addr, g = a - (uint64_t)(uintptr_t)g_mem_base;
    fprintf(stderr, "[port] signal %d at %p%s%08llX in sub_%08X (last import %s)\n",
            sig, si->si_addr, g >> 32 ? ", not guest: " : ", guest address ",
            g >> 32 ? 0 : g, g_cur_func, g_cur_import ? g_cur_import : "-");
    port_backtrace(); _exit(9);
}

void port_unimplemented(const char *n) {
    fprintf(stderr, "[port] %s unimplemented; args %08X %08X %08X %08X\n", n, A32(0), A32(1), A32(2), A32(3));
}

static const struct { uint32_t slot; const char *name; } HOOK[] = {
#include "../tools/host/hooks.inc"
}, IMPORT[] = {
#include "../tools/host/imports.inc"
};

int port_is_hook(uint32_t va) {
    for (size_t i = 0; i < sizeof HOOK / sizeof *HOOK; i++) if (HOOK[i].slot == va) return 1;
    return 0;
}

recomp_func_t port_lookup(uint32_t va) {
    for (size_t i = 0; i < sizeof HOOK / sizeof *HOOK; i++)
        if (HOOK[i].slot == va) {
            uint32_t s = hle_resolve(strchr(HOOK[i].name, '!') + 1);
            return s ? recomp_lookup_import(s) : NULL;
        }
    if (recomp_eh_jump_hook) recomp_eh_jump_hook(va);
    fprintf(stderr, "[port] call to %08X (no function) from sub_%08X\n", va, g_cur_func);
    return NULL;
}

void port_thread_tib(uint32_t tib) {
    static uint32_t main_block;
    uint32_t a = hle_va(hle_alloc(8)), b = hle_va(hle_alloc(256));
    if (!main_block) main_block = b;
    else memcpy(hle_ptr(b), hle_ptr(0xD2B000), 0x11);
    MEM32(a) = b; MEM32(tib + 0x2C) = a;
}

static uint32_t dll_base[16];
uint32_t port_proc_address(uint32_t base, uint32_t name) {
    char ord[16];
    const char *n = name < 0x10000 ? (snprintf(ord, sizeof ord, "#%u", name), ord) : hle_ptr(name);
    for (int i = 0; port_dlls[i].name; i++)
        if (dll_base[i] == base)
            for (const port_export_t *x = port_dlls[i].exports; x->name; x++)
                if (!strcmp(x->name, n)) return x->va;
    return 0;
}

static uint32_t dll_symbol(const char *dll, const char *n) {
    for (int i = 0; port_dlls[i].name; i++)
        if (!strcasecmp(port_dlls[i].name, dll))
            for (const port_export_t *x = port_dlls[i].exports; x->name; x++)
                if (!strcmp(x->name, n)) return x->va;
    return 0;
}

uint32_t port_export(const char *n) {
    for (int i = 0; port_dlls[i].name; i++) {
        uint32_t v = dll_symbol(port_dlls[i].name, n);
        if (v) return v;
    }
    return 0;
}

static uint32_t dll_import(const char *n) {
    static uint32_t d;
    if (strcmp(n, "_adjust_fdiv")) {
        uint32_t v = port_export(n);
        return v ? v : hle_resolve_or_stub(n);
    }
    if (!d) { d = hle_va(hle_alloc(16)); MEM32(d) = 0; }
    return d;
}

static void make_c4l_copy(const char *src_exe, const char *dst_exe) {
    FILE *in = fopen(src_exe, "rb");
    if (!in) hle_fatal("cannot open %s", src_exe);
    fseek(in, 0, SEEK_END);
    long sz = ftell(in);
    fseek(in, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) hle_fatal("out of memory reading %s", src_exe);
    fread(buf, 1, (size_t)sz, in);
    fclose(in);
    if (sz > 0x400) {
        uint32_t pe_off = *(uint32_t *)(buf + 0x3C);
        if (pe_off + 24 < (uint32_t)sz) {
            uint16_t nsec = *(uint16_t *)(buf + pe_off + 6);
            uint16_t opt_sz = *(uint16_t *)(buf + pe_off + 20);
            uint32_t sec_off = pe_off + 24 + opt_sz;
            for (uint16_t i = 0; i < nsec && sec_off + 40 <= (uint32_t)sz; i++, sec_off += 40) {
                uint32_t chars = *(uint32_t *)(buf + sec_off + 36);
                if (chars & 0x20) {
                    uint32_t raw_sz = *(uint32_t *)(buf + sec_off + 16);
                    uint32_t raw_ptr = *(uint32_t *)(buf + sec_off + 20);
                    if (raw_ptr + raw_sz <= (uint32_t)sz) memset(buf + raw_ptr, 0, raw_sz);
                }
            }
        }
    }
    FILE *out = fopen(dst_exe, "wb");
    if (!out) hle_fatal("cannot write %s", dst_exe);
    fwrite(buf, 1, (size_t)sz, out);
    fclose(out);
    free(buf);
}

static char docs_folder[1024];
void recomp_pe_relocate(uint32_t base, uint32_t reloc_rva, uint32_t reloc_size, int32_t delta);
static uint32_t prepare_rebased_dll(const char *src_dll, const char *dst_dll, uint32_t new_base) {
    FILE *in = fopen(src_dll, "rb");
    if (!in) hle_fatal("cannot open %s", src_dll);
    fseek(in, 0, SEEK_END); long sz = ftell(in); fseek(in, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    fread(buf, 1, (size_t)sz, in); fclose(in);
    uint32_t old_base = new_base;
    if (sz > 0x100) {
        uint32_t pe_off = *(uint32_t *)(buf + 0x3C);
        if (pe_off + 56 < (uint32_t)sz) {
            old_base = *(uint32_t *)(buf + pe_off + 52);
            *(uint32_t *)(buf + pe_off + 52) = new_base;
        }
    }
    FILE *out = fopen(dst_dll, "wb");
    fwrite(buf, 1, (size_t)sz, out); fclose(out); free(buf);
    return old_base;
}

static int find_icase_in_dir(const char *dir, const char *target, char *out, size_t out_sz) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcasecmp(e->d_name, target)) {
            snprintf(out, out_sz, "%s/%s", dir, e->d_name);
            closedir(d);
            return 1;
        }
    }
    closedir(d);
    return 0;
}

static void load_dlls(void) {
    for (int i = 0; port_dlls[i].name; i++) {
        pe_image img; char g[300], path[1024];
        const char *bn = strrchr(port_dlls[i].path, '/');
        bn = bn ? bn + 1 : port_dlls[i].path;
        char gdir[1024], mdir[1024];
        snprintf(gdir, sizeof gdir, "%s/game", docs_folder);
        snprintf(mdir, sizeof mdir, "%s/game/Miles", docs_folder);
        if (!find_icase_in_dir(gdir, bn, path, sizeof path) &&
            !find_icase_in_dir(mdir, bn, path, sizeof path) &&
            !(!strncasecmp(bn, "mssmp3", 6) && (find_icase_in_dir(mdir, "mssmp3.asi", path, sizeof path) || find_icase_in_dir(gdir, "mssmp3.asi", path, sizeof path)))) {
            NSString *resPath = [[NSBundle mainBundle] pathForResource:@(bn) ofType:nil];
            if (resPath && [[NSFileManager defaultManager] fileExistsAtPath:resPath]) {
                strlcpy(path, resPath.UTF8String, sizeof path);
            } else {
                snprintf(path, sizeof path, "%s/%s", gdir, bn);
            }
        }
        uint32_t orig_base = 0, target_base = 0;
        if (!strcasecmp(port_dlls[i].name, "d3dx9_29")) target_base = 0x51000000u;
        else if (!strcasecmp(port_dlls[i].name, "mssmp3")) target_base = 0x22000000u;
        if (target_base) {
            char tmp_dll[1024];
            snprintf(tmp_dll, sizeof tmp_dll, "%s/%s.dll", port_made, port_dlls[i].name);
            orig_base = prepare_rebased_dll(path, tmp_dll, target_base);
            strlcpy(path, tmp_dll, sizeof path);
        }
        if (recomp_pe_map(path, &img)) hle_fatal("cannot load %s", path);
        if (orig_base && orig_base != img.base) {
            uint8_t *hdr = hle_ptr(img.base);
            uint32_t pe_off = *(uint32_t *)(hdr + 0x3C);
            uint32_t rel_rva = *(uint32_t *)(hdr + pe_off + 160);
            uint32_t rel_sz  = *(uint32_t *)(hdr + pe_off + 164);
            recomp_pe_relocate(img.base, rel_rva, rel_sz, (int32_t)(img.base - orig_base));
        }
        dll_base[i] = img.base;
        snprintf(g, sizeof g, "C:\\game\\%s.dll", port_dlls[i].name);
        hle_module_add(g, img.base, img.resource_rva, img.resource_size, 0);
        recomp_pe_bind(&img, dll_import);
        uint32_t a[3] = { img.base, 1, 1 };
        uint32_t ok = hle_call_guest(img.entry, 3, a);
        port_log("%s at %08X, DllMain %s", port_dlls[i].name, img.base, ok ? "ok" : "FAILED");
    }
}

static void load_game(const char *path) {
    enum { BASE = 0x400000, GAME_END = 0xdcd000, SPAN = 0xefd000 };
    if (hle_vm_reserve(BASE, SPAN) != BASE) hle_fatal("0x400000 is taken");
    FILE *f = fopen(path, "rb"); if (!f) hle_fatal("cannot open %s", path);
    fread(hle_ptr(BASE), 1, GAME_END - BASE, f);
    fseek(f, 0xed5000, SEEK_SET); fread(hle_ptr(0x12d5000), 1, 0x3000, f);
    fseek(f, 0xb41000, SEEK_SET); fread(hle_ptr(0xf41000), 1, 0x3000, f);
    fclose(f);
    memcpy(hle_ptr(MEM32(MEM32(g_fs_base + 0x2C))), hle_ptr(0xD2B000), 0x11);
    hle_module_add("C:\\game\\CaesarIV.exe", BASE, 0x12d5000 - BASE, 0x2360, 1);
    int own = 0, dll = 0, none = 0;
    for (size_t i = 0; i < sizeof IMPORT / sizeof *IMPORT; i++) {
        char d[64]; const char *n = strchr(IMPORT[i].name, '!');
        snprintf(d, sizeof d, "%.*s", (int)(n - IMPORT[i].name), IMPORT[i].name); n++;
        uint32_t v = dll_symbol(d, n);
        if (v) dll++;
        else if ((v = hle_resolve(n))) own++;
        else { v = hle_resolve_or_stub(n); none++; }
        MEM32(IMPORT[i].slot) = v;
    }
    port_log("imports: %d own, %d dll, %d stub", own, dll, none);
}

int port_screen_w, port_screen_h;
char port_root[1024], port_made[1024];
static char user_folder[1024];
uint64_t port_input_ns;
static uint32_t win_h;
static int closing;

int c4_fps_cap_setting(void) {
    NSInteger v = [NSUserDefaults.standardUserDefaults integerForKey:@"c4_fps_cap"];
    return (v == 30 || v == 40 || v == 60) ? (int)v : 60;
}
void c4_save_fps_cap_setting(int v) {
    if (v != 30 && v != 40 && v != 60) v = 60;
    [NSUserDefaults.standardUserDefaults setInteger:v forKey:@"c4_fps_cap"];
    [NSUserDefaults.standardUserDefaults synchronize];
}
int c4_upscaler_setting(void) {
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    if (![ud objectForKey:@"c4_upscaler"]) return 0; /* 0=Off, 1=CAS 2x, 2=MFX 1.5x, 3=MFX 2x */
    NSInteger v = [ud integerForKey:@"c4_upscaler"];
    return (v >= 0 && v <= 3) ? (int)v : 0;
}
void c4_save_upscaler_setting(int v) {
    if (v < 0 || v > 3) v = 0;
    [NSUserDefaults.standardUserDefaults setInteger:v forKey:@"c4_upscaler"];
    [NSUserDefaults.standardUserDefaults synchronize];
}
int c4_shadow_map_setting(void) {
    NSInteger v = [NSUserDefaults.standardUserDefaults integerForKey:@"c4_shadow_map"];
    return (v == 1024) ? 1024 : 512;
}
void c4_save_shadow_map_setting(int v) {
    v = (v == 1024) ? 1024 : 512;
    [NSUserDefaults.standardUserDefaults setInteger:v forKey:@"c4_shadow_map"];
    [NSUserDefaults.standardUserDefaults synchronize];
}
int c4_debug_log_setting(void) {
    return [NSUserDefaults.standardUserDefaults boolForKey:@"c4_debug_log"] ? 1 : 0;
}
void c4_save_debug_log_setting(int on) {
    [NSUserDefaults.standardUserDefaults setBool:(on != 0) forKey:@"c4_debug_log"];
    [NSUserDefaults.standardUserDefaults synchronize];
}
double port_frame_limit(void) { return (double)c4_fps_cap_setting(); }
double port_rest_rate(void) { return 5.0; }
int port_think_rate(void) { return 30; }
int port_trackpad_on(void) { return 1; }
int port_battery30_on(void) { return c4_fps_cap_setting() > 30 ? 1 : 0; }
int port_full_screen_state(int *can) { *can = 1; return 1; }
unsigned port_vk_of(unsigned keycode) { (void)keycode; return 0; }
void port_mac_action(const char *name) { (void)name; }
void port_fullscreen(int on) { (void)on; }

int port_worker_cap(void) {
    static int perf;
    if (!perf) { size_t z = sizeof perf; if (sysctlbyname("hw.perflevel0.logicalcpu", &perf, &z, NULL, 0) || perf < 1) perf = 4; }
    return NSProcessInfo.processInfo.lowPowerModeEnabled ? 2 : (perf < 4 ? perf : 4);
}

double port_seconds(void) {
    static double t0; double t = CACurrentMediaTime(); if (!t0) t0 = t; return t - t0;
}

int port_wait_event(double s) {
    if (s <= 0) return 0;
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, s, true);
    return 0;
}

@interface GameMetalView : UIView
@property (nonatomic, assign) CGFloat c4TargetScale;
@end
@implementation GameMetalView
+ (Class)layerClass { return [CAMetalLayer class]; }
- (void)didMoveToWindow {
    [super didMoveToWindow];
    if (self.c4TargetScale > 0.0) {
        self.contentScaleFactor = self.c4TargetScale;
        self.layer.contentsScale = self.c4TargetScale;
    }
}
- (void)layoutSubviews {
    [super layoutSubviews];
    if (self.c4TargetScale > 0.0) {
        self.contentScaleFactor = self.c4TargetScale;
        self.layer.contentsScale = self.c4TargetScale;
    }
}
@end


@interface C4KeyboardField : UITextField
@property (nonatomic, copy) void (^onDeleteBackward)(void);
@end

@implementation C4KeyboardField
- (void)deleteBackward {
    if (self.onDeleteBackward) {
        self.onDeleteBackward();
        return;
    }
    [super deleteBackward];
}
@end


@interface C4KeyboardOverlayWindow : UIWindow
@property (nonatomic, weak) UIView *interactiveControl;
@end

@implementation C4KeyboardOverlayWindow

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    UIView *hit = [super hitTest:point withEvent:event];
    UIView *control = self.interactiveControl;

    if (!hit || !control) return nil;

    // Samo TABVLA i njeni podpogledi primaju dodir.
    if (hit == control || [hit isDescendantOfView:control])
        return hit;

    // Ne vraćamo UIView iz drugog UIWindow-a.
    // nil omogućava UIKit-u da dodir obradi niži prozor igre.
    return nil;
}

@end

@interface GameViewController : UIViewController <UIGestureRecognizerDelegate, UITextFieldDelegate, UIPencilInteractionDelegate>
@property (nonatomic, strong) GameMetalView *metalView;
@property (nonatomic, strong) C4KeyboardField *keyboardField;
- (void)ensureKeyboardOverlay;
- (void)updateKeyboardFocus;
@end

static UIWindow *g_win;
static C4KeyboardOverlayWindow *g_keyboardWindow;
static BOOL g_c4KeyboardVisible = NO;
static GameViewController *g_vc;
static GameMetalView *g_view;
static BOOL g_buildMouseUpPending;
static CGPoint g_buildMouseUpPoint;
static CFTimeInterval g_buildMouseDownTime;
static CFTimeInterval g_buildMouseUpDeadline;


static void send_game_mouse(uint32_t msg, CGPoint pt) {
    if (!g_view) return;
    int l = 0, t = 0, r = port_screen_w, b = port_screen_h;
    int have_rect = win_h ? hle_window_screen_rect(win_h, &l, &t, &r, &b) : 0;
    double vw = g_view.bounds.size.width > 0 ? g_view.bounds.size.width : 1.0;
    double vh = g_view.bounds.size.height > 0 ? g_view.bounds.size.height : 1.0;
    int gx = l + (int)floor(pt.x * ((r - l) / vw));
    int gy = t + (int)floor(pt.y * ((b - t) / vh));
    static unsigned move_log_count;
    if (msg == 0x200 && port_build_tool_kind() == 1 && (++move_log_count % 8) == 1)
        port_log("C4_MOVE pt=(%.1f,%.1f) view=(%.1f,%.1f) rect=(%d,%d,%d,%d) game=(%d,%d) rect_ok=%d",
                 pt.x, pt.y, vw, vh, l, t, r, b, gx, gy, have_rect);
    port_input_ns = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    hle_input_mouse(msg, gx, gy);
}

static void send_tap_key(uint8_t vk, uint8_t sc) {
    hle_input_key(1, vk, sc);
    hle_input_key(0, vk, sc);
}


static BOOL c4_send_text_character(unichar ch) {
    uint8_t vk = 0, scan = 0;
    BOOL shift = NO;

    if (ch >= 'a' && ch <= 'z') {
        vk = (uint8_t)(ch - ('a' - 'A'));
    } else if (ch >= 'A' && ch <= 'Z') {
        vk = (uint8_t)ch;
        shift = YES;
    }

    if (vk >= 'A' && vk <= 'Z') {
        static const char *rows[] = {
            "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"
        };
        static const uint8_t first[] = { 0x10, 0x1E, 0x2C };

        for (int r = 0; r < 3 && !scan; r++) {
            const char *found = strchr(rows[r], (int)vk);
            if (found)
                scan = (uint8_t)(first[r] + (found - rows[r]));
        }
    } else if (ch == ' ') {
        vk = 0x20;
        scan = 0x39;
    } else {
        static const struct {
            unichar normal, shifted;
            uint8_t vk, scan;
        } keys[] = {
            {'1','!',0x31,0x02}, {'2','@',0x32,0x03},
            {'3','#',0x33,0x04}, {'4','$',0x34,0x05},
            {'5','%',0x35,0x06}, {'6','^',0x36,0x07},
            {'7','&',0x37,0x08}, {'8','*',0x38,0x09},
            {'9','(',0x39,0x0A}, {'0',')',0x30,0x0B},
            {'-','_',0xBD,0x0C}, {'=','+',0xBB,0x0D},
            {'[','{',0xDB,0x1A}, {']','}',0xDD,0x1B},
            {';',':',0xBA,0x27}, {0x27,0x22,0xDE,0x28},
            {0x60,0x7E,0xC0,0x29}, {0x5C,0x7C,0xDC,0x2B},
            {',','<',0xBC,0x33}, {'.','>',0xBE,0x34},
            {'/','?',0xBF,0x35}
        };

        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            if (ch == keys[i].normal || ch == keys[i].shifted) {
                vk = keys[i].vk;
                scan = keys[i].scan;
                shift = ch == keys[i].shifted;
                break;
            }
        }
    }

    if (!vk || !scan) return NO;

    if (shift) hle_input_key(1, 0x10, 0x2A);
    send_tap_key(vk, scan);
    if (shift) hle_input_key(0, 0x10, 0x2A);

    return YES;
}







/* C4_ANCHOR_TOUCH_V2 */
/* C4_TWO_FINGER_ARBITER */
@implementation GameViewController {
    int _twoFingerMode; // 0=undecided, 1=pan, 2=pinch
    CGFloat _lastPinchDist;
    CGFloat _startPinchDist;
    CGPoint _startPan2Mid;
    CGFloat _lastScale;
    BOOL _buildDragging;
    BOOL _buildMouseDownSent;
    BOOL _buildPlacementCancelled;
    BOOL _singleTouchActive;
    BOOL _pan2Active;
    CGPoint _lastPan2Mid;
    BOOL _anchor2Active;
    UITouch *_anchorPrimaryTouch;
    CGPoint _lastAnchorPt;
    CGPoint _firstTouchPt;
    NSTimeInterval _firstTouchTime;

    UITouch *_buildAnchorTouch;
    UITouch *_buildRotateTouch;
    UITouch *_buildCancelTouch;
    CGPoint _buildRotateStartPt;
    CGPoint _buildCancelStartPt;
    NSTimeInterval _buildRotateStartTime;
    NSTimeInterval _buildCancelStartTime;

    /* C4_APPLE_PENCIL_SUPPORT */
    BOOL _pencilModeEnabled;
    BOOL _pencilPromptDismissed;
    BOOL _pencilToolbarCollapsed;
    UIView *_pencilPromptBanner;
    UIView *_pencilToolbar;
    UIStackView *_pencilStack;
    UIButton *_pencilConfirmBtn;
    UIButton *_pencilCancelBtn;
    UIButton *_pencilCollapseBtn;
    UITouch *_pencilTouch;
    CGPoint _pencilStartPt;
    CGPoint _pencilLastPt;
    BOOL _pencilMoved;
    BOOL _pencilPanning;
    BOOL _pencilHoldCancelled;
    NSUInteger _pencilHoldToken;
    BOOL _pencilParkedValid;
    CGPoint _pencilParkedPt;
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

- (void)ensureKeyboardOverlay {
    if (self.keyboardField && self.keyboardField.superview == self.view) {
        return;
    }

    C4KeyboardField *field =
        [[C4KeyboardField alloc] initWithFrame:CGRectMake(-100, -100, 10, 10)];
    field.delegate = self;
    field.alpha = 0.02;
    field.textColor = UIColor.clearColor;
    field.backgroundColor = UIColor.clearColor;
    field.tintColor = UIColor.clearColor;
    field.autocorrectionType = UITextAutocorrectionTypeNo;
    field.spellCheckingType = UITextSpellCheckingTypeNo;
    field.autocapitalizationType = UITextAutocapitalizationTypeNone;
    field.smartQuotesType = UITextSmartQuotesTypeNo;
    field.smartDashesType = UITextSmartDashesTypeNo;
    field.keyboardType = UIKeyboardTypeDefault;
    field.returnKeyType = UIReturnKeyDone;
    field.enablesReturnKeyAutomatically = NO;
    field.accessibilityElementsHidden = YES;
    field.inputView = nil;

    field.onDeleteBackward = ^{
        if (port_game_typing())
            send_tap_key(0x08, 0x0E);
    };

    [self.view addSubview:field];
    self.keyboardField = field;
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    [self ensureKeyboardOverlay];
}




- (void)onKeyboardButton:(UIButton *)sender {
    (void)sender;

    if (!port_game_typing()) {
        return;
    }

    [self ensureKeyboardOverlay];
    if (!self.keyboardField) return;

    if (!self.keyboardField.isFirstResponder) {
        BOOL ok = [self.keyboardField becomeFirstResponder];
        port_log("C4 DIRECT_KB: show ok=%d first=%d", ok, self.keyboardField.isFirstResponder);
    }
}

- (void)updateKeyboardFocus {
    static BOOL wasTyping = NO;
    BOOL nowTyping = port_game_typing() != 0;

    if (nowTyping && !wasTyping) {
        wasTyping = YES;
        [self onKeyboardButton:nil];
    } else if (!nowTyping && wasTyping) {
        wasTyping = NO;
        if (self.keyboardField.isFirstResponder) {
            [self.keyboardField resignFirstResponder];
            port_log("C4 DIRECT_KB: hide");
        }
    }
}

- (BOOL)textField:(UITextField *)textField
shouldChangeCharactersInRange:(NSRange)range
replacementString:(NSString *)string {
    (void)textField;
    (void)range;

    if (!port_game_typing() || string.length == 0) return NO;

    for (NSUInteger i = 0; i < string.length; i++) {
        unichar ch = [string characterAtIndex:i];

        if (ch == '\n' || ch == '\r') {
            send_tap_key(0x0D, 0x1C);
            [self.keyboardField resignFirstResponder];
        } else if (ch == '\t') {
            send_tap_key(0x09, 0x0F);
        } else if (!c4_send_text_character(ch)) {
            port_log("C4 TABVLA: unsupported character U+%04X", ch);
        }
    }

    return NO;
}

- (BOOL)textFieldShouldReturn:(UITextField *)textField {
    if (port_game_typing())
        send_tap_key(0x0D, 0x1C);

    [textField resignFirstResponder];

    g_c4KeyboardVisible = NO;

    if (g_win)
        [g_win makeKeyWindow];

    return NO;
}




- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    GameMetalView *mv = [[GameMetalView alloc] initWithFrame:self.view.bounds];
    mv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    extern void c4_ios_target_res(int *w, int *h);
    int tw = 0, th = 0;
    c4_ios_target_res(&tw, &th);
    CGFloat nativeScale = UIScreen.mainScreen.scale;
    CGFloat bwPt = MAX(self.view.bounds.size.width, self.view.bounds.size.height);
    CGFloat bhPt = MIN(self.view.bounds.size.width, self.view.bounds.size.height);
    CGFloat targetScale = nativeScale;
    if (tw > 0 && th > 0 && bwPt > 0 && bhPt > 0) {
        CGFloat s = ((CGFloat)tw / bwPt + (CGFloat)th / bhPt) * 0.5;
        if (s >= 0.5 && s <= nativeScale + 0.01) targetScale = s;
    }
    int upMode = c4_upscaler_setting(); /* 0=Off, 1=CAS 2x, 2=MFX 1.5x, 3=MFX 2x */
    if (upMode == 1) setenv("C4_PRESENT_CAS", "1", 1);
    else unsetenv("C4_PRESENT_CAS");
    if (upMode == 1 || upMode == 3) {
        if (targetScale < nativeScale) targetScale = nativeScale;
    } else if (upMode == 2) {
        if (targetScale < 1.5 && nativeScale >= 1.5) targetScale = 1.5;
    }
    mv.c4TargetScale = targetScale;
    mv.contentScaleFactor = targetScale;
    mv.layer.contentsScale = targetScale;
    port_log("metalView scale=%.3f (target=%dx%d bounds=%.0fx%.0f native=%.1f)",
             targetScale, tw, th, bwPt, bhPt, nativeScale);
    self.metalView = mv;
    self.metalView.multipleTouchEnabled = YES;
    [self.view addSubview:self.metalView];
    g_view = self.metalView;

    CGFloat uiScale = MIN(self.view.bounds.size.width / 1180.0,
                          self.view.bounds.size.height / 820.0);
    if (!isfinite(uiScale) || uiScale <= 0) uiScale = 1.0;
    uiScale = MAX(0.85, MIN(1.10, uiScale));

    UITapGestureRecognizer *tap2 = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(onTap2:)];
    tap2.numberOfTouchesRequired = 2;
    tap2.cancelsTouchesInView = NO;
    [self.metalView addGestureRecognizer:tap2];

    [self c4_setupPencilSupport];


}

/* C4_PINCH_PAN_LOCK */
static BOOL g_pinch_active = NO;
static NSTimeInterval g_pinch_end_t = 0;

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)g shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)other {
(void)g; (void)other;
return NO;
}

- (CGPoint)c4_midpointOfTouches:(NSArray<UITouch *> *)arr {
    double sx = 0, sy = 0;
    for (UITouch *t in arr) {
        CGPoint pt = [t locationInView:self.metalView];
        sx += pt.x; sy += pt.y;
    }
    return CGPointMake(sx / arr.count, sy / arr.count);
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *t in touches) {
        if (t.type == UITouchTypePencil) {
            if (!_pencilModeEnabled && !_pencilPromptDismissed) {
                [self c4_showPencilPrompt];
            }
            if (_pencilModeEnabled) {
                [self c4_pencilTouchesBegan:t];
                [super touchesBegan:touches withEvent:event];
                return;
            }
        }
    }
    if (_pencilModeEnabled && _pencilTouch != nil) {
        /* Palm rejection while Apple Pencil is active */
        [super touchesBegan:touches withEvent:event];
        return;
    }

    NSSet<UITouch *> *all = [event touchesForView:self.metalView];
    NSArray<UITouch *> *list = all.allObjects;

    if (_buildAnchorTouch && list.count >= 2) {

        for (UITouch *t in touches) {
            if (t == _buildAnchorTouch) continue;

            if (!_buildRotateTouch) {
                _buildRotateTouch = t;
                _buildRotateStartPt = [t locationInView:self.metalView];
                _buildRotateStartTime = CACurrentMediaTime();
                {
                    __weak typeof(self) weakSelf = self;
                    UITouch *expectedTouch = _buildRotateTouch;
                    double expectedStart = _buildRotateStartTime;
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.50 * NSEC_PER_SEC)),
                                   dispatch_get_main_queue(), ^{
                        typeof(self) strongSelf = weakSelf;
                        if (!strongSelf) return;
                        if (strongSelf->_buildRotateTouch == expectedTouch &&
                            strongSelf->_buildRotateStartTime == expectedStart &&
                            !strongSelf->_buildPlacementCancelled) {
                            strongSelf->_buildPlacementCancelled = YES;
                            CGPoint cancelPt = strongSelf->_buildAnchorTouch
                                ? [strongSelf->_buildAnchorTouch locationInView:strongSelf.metalView]
                                : [expectedTouch locationInView:strongSelf.metalView];
                            NSLog(@"[C4_TOUCH] SECOND HOLD (500ms): CANCEL BUILD IMMEDIATELY");
                            send_game_mouse(0x204, cancelPt);
                            send_game_mouse(0x205, cancelPt);
                        }
                    });
                }
            } else if (!_buildCancelTouch && t != _buildRotateTouch) {
                _buildCancelTouch = t;
                _buildCancelStartPt = [t locationInView:self.metalView];
                _buildCancelStartTime = CACurrentMediaTime();
                _buildPlacementCancelled = YES;
                CGPoint pt = [t locationInView:self.metalView];
                send_game_mouse(0x200, pt);
                send_game_mouse(0x204, pt);
                send_game_mouse(0x205, pt);
            }
        }

    } else if (list.count == 1) {

        UITouch *t = list.firstObject;
        CGPoint pt = [t locationInView:self.metalView];

        _firstTouchPt = pt;
        _firstTouchTime = CACurrentMediaTime();
        _buildDragging = NO;
        _buildMouseDownSent = NO;
        _buildPlacementCancelled = NO;
        _singleTouchActive = YES;
        _pan2Active = NO;
        _anchor2Active = NO;
        _twoFingerMode = 0;

        _buildAnchorTouch = (port_build_tool_kind() == 1) ? t : nil;
        _buildRotateTouch = nil;
        _buildCancelTouch = nil;

        send_game_mouse(0x200, pt);

    } else if (list.count == 2) {

        _singleTouchActive = NO;
        if (_buildDragging && _buildMouseDownSent) {
            CGPoint p = [list.firstObject locationInView:self.metalView];
            send_game_mouse(0x202, p);
        }

        _buildDragging = NO;
        _buildMouseDownSent = NO;
        _pan2Active = YES;
        _anchor2Active = NO;
        _twoFingerMode = 0;

        _lastPan2Mid = [self c4_midpointOfTouches:list];
        _startPan2Mid = _lastPan2Mid;

        CGPoint p0 = [list[0] locationInView:self.metalView];
        CGPoint p1 = [list[1] locationInView:self.metalView];
        _lastPinchDist = hypot(p1.x - p0.x, p1.y - p0.y);
        _startPinchDist = _lastPinchDist;

        port_slide(1, 0, 0, 0, self.metalView.bounds.size.height);

    } else if (list.count >= 3) {

        _singleTouchActive = NO;
        _pan2Active = NO;
        _anchor2Active = YES;

        UITouch *moving = touches.anyObject ?: list.lastObject;
        _anchorPrimaryTouch = moving;
        _lastAnchorPt = [moving locationInView:self.metalView];

        port_slide(1, 4, 0, 0, self.metalView.bounds.size.height);
    }

    [super touchesBegan:touches withEvent:event];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_pencilModeEnabled && _pencilTouch != nil) {
        if ([touches containsObject:_pencilTouch]) {
            [self c4_pencilTouchesMoved:_pencilTouch];
        }
        [super touchesMoved:touches withEvent:event];
        return;
    }

    NSSet<UITouch *> *all = [event touchesForView:self.metalView];
    NSArray<UITouch *> *list = all.allObjects;

    if (_buildAnchorTouch && [all containsObject:_buildAnchorTouch]) {
        UITouch *t = _buildAnchorTouch;
        CGPoint pt = [t locationInView:self.metalView];
        double dist = hypot(pt.x - _firstTouchPt.x, pt.y - _firstTouchPt.y);

        if (!_buildDragging && dist > 10.0) {
            _buildDragging = YES;
        }

        if (_buildDragging || port_build_tool_kind() == 1) {
            send_game_mouse(0x200, pt);
        }

    } else if (list.count == 1) {
        UITouch *t = list.firstObject;
        CGPoint pt = [t locationInView:self.metalView];
        double dist = hypot(pt.x - _firstTouchPt.x, pt.y - _firstTouchPt.y);
        int buildToolKind = port_build_tool_kind();

        if (!_buildDragging && dist > 10.0) {
            _buildDragging = YES;
            if (buildToolKind != 1) {
                send_game_mouse(0x200, _firstTouchPt);
                send_game_mouse(0x201, _firstTouchPt);
                _buildMouseDownSent = YES;
            }
        }

        if (_buildDragging || buildToolKind == 1) {
            send_game_mouse(0x200, pt);
        }

    } else if (list.count == 2 && _pan2Active) {
        CGPoint mid = [self c4_midpointOfTouches:list];
        CGPoint p0 = [list[0] locationInView:self.metalView];
        CGPoint p1 = [list[1] locationInView:self.metalView];
        CGFloat dist = hypot(p1.x - p0.x, p1.y - p0.y);

        double dx = mid.x - _lastPan2Mid.x;
        double dy = mid.y - _lastPan2Mid.y;
        double ratio = (_lastPinchDist > 1.0) ? dist / _lastPinchDist : 1.0;

        BOOL justRecognized = NO;

        if (_twoFingerMode == 0) {
            double totalMove = hypot(mid.x - _startPan2Mid.x,
                                     mid.y - _startPan2Mid.y);
            double totalPinch = fabs(dist - _startPinchDist);

            if (totalPinch >= 8.0 && totalPinch > totalMove * 1.35) {
                _twoFingerMode = 2;
                justRecognized = YES;
            } else if (totalMove >= 8.0 && totalMove > totalPinch * 1.35) {
                _twoFingerMode = 1;
                justRecognized = YES;
            }
        }

        if (_twoFingerMode == 2) {
            double zoomRatio = justRecognized
                ? dist / _startPinchDist
                : ratio;

            if (_startPinchDist > 1.0 && dist > 1.0 &&
                fabs(zoomRatio - 1.0) > 0.001) {
                port_pinch(zoomRatio);
            }
        } else if (_twoFingerMode == 1) {
            double panX = justRecognized ? mid.x - _startPan2Mid.x : dx;
            double panY = justRecognized ? mid.y - _startPan2Mid.y : dy;

            port_slide(0, 0, panX, panY,
                       self.metalView.bounds.size.height);
        }

        _lastPan2Mid = mid;
        _lastPinchDist = dist;

    } else if (list.count >= 3 && _anchor2Active) {
        UITouch *active = nil;

        for (UITouch *t in list) {
            if (t == _anchorPrimaryTouch) {
                active = t;
                break;
            }
        }

        if (!active) active = touches.anyObject ?: list.lastObject;

        CGPoint pt = [active locationInView:self.metalView];
        double dx = pt.x - _lastAnchorPt.x;
        double dy = pt.y - _lastAnchorPt.y;
        _lastAnchorPt = pt;

        if (fabs(dy) >= fabs(dx)) {
            port_slide(0, 4, 0, dy, self.metalView.bounds.size.height);
        } else {
            port_twist(-dx * 0.45);
        }
    }

    [super touchesMoved:touches withEvent:event];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_pencilModeEnabled && _pencilTouch != nil) {
        if ([touches containsObject:_pencilTouch]) {
            [self c4_pencilTouchesEnded:_pencilTouch];
        }
        [super touchesEnded:touches withEvent:event];
        return;
    }

    NSSet<UITouch *> *all = [event touchesForView:self.metalView];
    NSUInteger remaining = all.count;
    for (UITouch *t in touches) {
        if ([all containsObject:t]) remaining--;
    }

    static double s_lastRotateUpTime = 0.0;
    BOOL anchorEnded = _buildAnchorTouch && [touches containsObject:_buildAnchorTouch];

    if (_buildAnchorTouch) {
        if (!anchorEnded) {
            for (UITouch *t in touches) {
                CGPoint pt = [t locationInView:self.metalView];

                if (t == _buildRotateTouch) {
                    double now = CACurrentMediaTime();
                    double elapsed = now - _buildRotateStartTime;
                    double dist = hypot(pt.x - _buildRotateStartPt.x,
                                        pt.y - _buildRotateStartPt.y);
                    if (elapsed >= 0.50) {
                        if (!_buildPlacementCancelled) {
                            _buildPlacementCancelled = YES;
                            send_game_mouse(0x200, pt);
                            send_game_mouse(0x204, pt);
                            send_game_mouse(0x205, pt);
                        }
                    } else if (!_buildPlacementCancelled && dist <= 12.0) {
                        s_lastRotateUpTime = now;
                        send_tap_key('R', 19);
                    }
                    _buildRotateTouch = nil;

                } else if (t == _buildCancelTouch) {
                    _buildCancelTouch = nil;
                }
            }
        }

        if (anchorEnded) {
            CGPoint pt = [_buildAnchorTouch locationInView:self.metalView];
            double now = CACurrentMediaTime();

            send_game_mouse(0x200, pt);
            NSLog(@"[C4_TOUCH] MOUSE UP: anchorEnded=%d remaining=%lu dragging=%d",
                  anchorEnded, (unsigned long)remaining, _buildDragging);
            double rotateElapsed = _buildRotateTouch ? now - _buildRotateStartTime : -1.0;
            BOOL twoFingerCancelTap = !_buildDragging &&
                (_buildRotateTouch != nil || (now - s_lastRotateUpTime) < 0.18);
            NSLog(@"[C4_TOUCH] ANCHOR END: rotateTouch=%d elapsed=%.3f cancelledBefore=%d twoFingerCancel=%d",
                  _buildRotateTouch != nil, rotateElapsed, _buildPlacementCancelled, twoFingerCancelTap);
            if (!_buildPlacementCancelled &&
                ((_buildRotateTouch && rotateElapsed >= 0.50) || twoFingerCancelTap)) {
                _buildPlacementCancelled = YES;
                NSLog(@"[C4_TOUCH] CANCEL BUILD (%@)",
                      twoFingerCancelTap ? @"2-FINGER TAP" : @"SECOND HOLD");
                send_game_mouse(0x204, pt);
                send_game_mouse(0x205, pt);
            }
            s_lastRotateUpTime = 0.0;
            NSLog(@"[C4_TOUCH] PLACEMENT RESULT: %@",
                  _buildPlacementCancelled ? @"CANCELLED" : @"COMMIT");

            if (!_buildPlacementCancelled) {
                                if (g_buildMouseUpPending) {
                    g_buildMouseUpPending = NO;
                    send_game_mouse(0x202, g_buildMouseUpPoint);
                    NSLog(@"[C4_TOUCH] CLICK UP: forced before next click");
                }
                g_buildMouseDownTime = CACurrentMediaTime();
                g_buildMouseUpPoint = pt;
                g_buildMouseUpDeadline = g_buildMouseDownTime + 0.050;
                g_buildMouseUpPending = YES;
                NSLog(@"[C4_TOUCH] CLICK DOWN: x=%.1f y=%.1f", pt.x, pt.y);
                send_game_mouse(0x201, pt);
            }

            _buildAnchorTouch = nil;
            _buildRotateTouch = nil;
            _buildCancelTouch = nil;
            _buildDragging = NO;
            _buildMouseDownSent = NO;
            _buildPlacementCancelled = NO;
            _singleTouchActive = NO;
        }
    } else if (remaining == 0) {
        CGPoint pt = [touches.anyObject locationInView:self.metalView];

        if (_buildDragging) {
            send_game_mouse(0x200, pt);
            if (_buildMouseDownSent) send_game_mouse(0x202, pt);
        } else if (_singleTouchActive) {
            send_game_mouse(0x200, pt);
            send_game_mouse(0x201, pt);
            send_game_mouse(0x202, pt);
        }

        _buildDragging = NO;
        _buildMouseDownSent = NO;
        _singleTouchActive = NO;
    }

    if (remaining < 2) {
        _pan2Active = NO;
        _anchor2Active = NO;
        _twoFingerMode = 0;
        _anchorPrimaryTouch = nil;
    }

    if (remaining == 0) {
        _buildDragging = NO;
        _pan2Active = NO;
        _anchor2Active = NO;
        _twoFingerMode = 0;
        _anchorPrimaryTouch = nil;
    }

    [super touchesEnded:touches withEvent:event];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if (_pencilModeEnabled && _pencilTouch != nil) {
        if (![touches containsObject:_pencilTouch]) {
            /* Isolated palm-rejection cancel: never interrupt active Pencil stroke */
            [super touchesCancelled:touches withEvent:event];
            return;
        }
        _pencilHoldToken++;
        if (_buildDragging && _buildMouseDownSent) {
            CGPoint pt = [_pencilTouch locationInView:self.metalView];
            send_game_mouse(0x202, pt);
        }
        _pencilTouch = nil;
        _pencilMoved = NO;
        _pencilPanning = NO;
        _pencilHoldCancelled = NO;
        _buildDragging = NO;
        _buildMouseDownSent = NO;
        [super touchesCancelled:touches withEvent:event];
        return;
    }
    NSLog(@"[C4_TOUCH] CANCELLED: touches=%lu dragging=%d down=%d anchor=%p",
          (unsigned long)touches.count, _buildDragging,
          _buildMouseDownSent, _buildAnchorTouch);
    if (_buildDragging && _buildMouseDownSent) {
        CGPoint pt = [touches.anyObject locationInView:self.metalView];
        send_game_mouse(0x202, pt);
    }
    _buildDragging = NO;
    _buildMouseDownSent = NO;
    _buildPlacementCancelled = NO;
    _singleTouchActive = NO;
    _buildAnchorTouch = nil;
    _buildRotateTouch = nil;
    _buildCancelTouch = nil;
    _pan2Active = NO;
    _anchor2Active = NO;
    _twoFingerMode = 0;
    _anchorPrimaryTouch = nil;
    [super touchesCancelled:touches withEvent:event];
}

- (void)onTap2:(UITapGestureRecognizer *)g {
    if (_buildAnchorTouch) return;

    if (g.state == UIGestureRecognizerStateEnded) {
        CGPoint p = [g locationInView:self.metalView];
        send_game_mouse(0x200, p); send_game_mouse(0x204, p); send_game_mouse(0x205, p);
    }
}

- (void)onPinch:(UIPinchGestureRecognizer *)g {
    /* Handled exclusively inside touchesMoved 2-finger arbiter to prevent pan/pinch conflict */
    (void)g;
}

- (void)onRotation:(UIRotationGestureRecognizer *)g { (void)g; }

#pragma mark - Apple Pencil Mode & Compact Roman Marble Toolbar

- (void)c4_setupPencilSupport {
    UIPencilInteraction *pi = [[UIPencilInteraction alloc] init];
    pi.delegate = self;
    [self.view addInteraction:pi];
}

- (void)c4_commitBuildClickAt:(CGPoint)pt {
    send_game_mouse(0x200, pt);
    if (g_buildMouseUpPending) {
        g_buildMouseUpPending = NO;
        send_game_mouse(0x202, g_buildMouseUpPoint);
    }
    g_buildMouseDownTime = CACurrentMediaTime();
    g_buildMouseUpPoint = pt;
    g_buildMouseUpDeadline = g_buildMouseDownTime + 0.050;
    g_buildMouseUpPending = YES;
    send_game_mouse(0x201, pt);
}

- (void)c4_cancelBuildAction {
    CGPoint pt = _pencilParkedValid
        ? _pencilParkedPt
        : CGPointMake(self.metalView.bounds.size.width * 0.5, self.metalView.bounds.size.height * 0.5);
    _pencilParkedValid = NO;
    [self c4_updateConfirmHighlight];
    send_game_mouse(0x200, pt);
    send_game_mouse(0x204, pt);
    send_game_mouse(0x205, pt);
    [self c4_flashCancelButton];
}

- (void)c4_flashCancelButton {
    UIButton *btn = _pencilCancelBtn;
    if (!btn) return;
    btn.layer.borderColor = [UIColor colorWithRed:0.95 green:0.32 blue:0.25 alpha:1.0].CGColor;
    btn.layer.borderWidth = 1.8;
    __weak UIButton *weakBtn = btn;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.26 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        UIButton *b = weakBtn;
        if (!b) return;
        b.layer.borderColor = [UIColor colorWithRed:0.82 green:0.68 blue:0.36 alpha:0.85].CGColor;
        b.layer.borderWidth = 1.0;
    });
}

- (void)c4_updateConfirmHighlight {
    if (!_pencilConfirmBtn) return;
    BOOL active = _pencilParkedValid && (port_build_tool_kind() == 1);
    _pencilConfirmBtn.alpha = active ? 1.0 : 0.45;
    _pencilConfirmBtn.layer.borderColor = active
        ? [UIColor colorWithRed:0.98 green:0.84 blue:0.42 alpha:1.0].CGColor
        : [UIColor colorWithRed:0.82 green:0.68 blue:0.36 alpha:0.65].CGColor;
    _pencilConfirmBtn.layer.borderWidth = active ? 1.6 : 1.0;
}

- (void)c4_showPencilPrompt {
    if (_pencilPromptBanner) return;
    UIView *banner = [[UIView alloc] init];
    banner.translatesAutoresizingMaskIntoConstraints = NO;
    banner.backgroundColor = [UIColor colorWithRed:0.10 green:0.08 blue:0.06 alpha:0.92];
    banner.layer.cornerRadius = 10.0;
    banner.layer.borderWidth = 1.2;
    banner.layer.borderColor = [UIColor colorWithRed:0.82 green:0.68 blue:0.36 alpha:0.90].CGColor;

    UILabel *lbl = [[UILabel alloc] init];
    lbl.translatesAutoresizingMaskIntoConstraints = NO;
    lbl.text = @"Apple Pencil detected — Enable Pencil Mode?";
    lbl.textColor = [UIColor colorWithRed:0.96 green:0.90 blue:0.75 alpha:1.0];
    lbl.font = [UIFont systemFontOfSize:13.0 weight:UIFontWeightSemibold];

    UIButton *en = [UIButton buttonWithType:UIButtonTypeSystem];
    en.translatesAutoresizingMaskIntoConstraints = NO;
    [en setTitle:@"Enable" forState:UIControlStateNormal];
    [en setTitleColor:[UIColor colorWithRed:0.10 green:0.08 blue:0.05 alpha:1.0] forState:UIControlStateNormal];
    en.titleLabel.font = [UIFont systemFontOfSize:12.5 weight:UIFontWeightBold];
    en.backgroundColor = [UIColor colorWithRed:0.86 green:0.70 blue:0.34 alpha:1.0];
    en.layer.cornerRadius = 6.0;
    en.contentEdgeInsets = UIEdgeInsetsMake(4, 10, 4, 10);
    [en addTarget:self action:@selector(c4_onEnablePencil:) forControlEvents:UIControlEventTouchUpInside];

    UIButton *no = [UIButton buttonWithType:UIButtonTypeSystem];
    no.translatesAutoresizingMaskIntoConstraints = NO;
    [no setTitle:@"Not Now" forState:UIControlStateNormal];
    [no setTitleColor:[UIColor colorWithWhite:0.78 alpha:1.0] forState:UIControlStateNormal];
    no.titleLabel.font = [UIFont systemFontOfSize:12.5 weight:UIFontWeightMedium];
    no.contentEdgeInsets = UIEdgeInsetsMake(4, 8, 4, 8);
    [no addTarget:self action:@selector(c4_onDismissPencilPrompt:) forControlEvents:UIControlEventTouchUpInside];

    [banner addSubview:lbl];
    [banner addSubview:en];
    [banner addSubview:no];
    [self.view addSubview:banner];

    [NSLayoutConstraint activateConstraints:@[
        [banner.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:10],
        [banner.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [lbl.leadingAnchor constraintEqualToAnchor:banner.leadingAnchor constant:12],
        [lbl.centerYAnchor constraintEqualToAnchor:banner.centerYAnchor],
        [en.leadingAnchor constraintEqualToAnchor:lbl.trailingAnchor constant:12],
        [en.topAnchor constraintEqualToAnchor:banner.topAnchor constant:6],
        [en.bottomAnchor constraintEqualToAnchor:banner.bottomAnchor constant:-6],
        [no.leadingAnchor constraintEqualToAnchor:en.trailingAnchor constant:6],
        [no.trailingAnchor constraintEqualToAnchor:banner.trailingAnchor constant:-10],
        [no.centerYAnchor constraintEqualToAnchor:banner.centerYAnchor],
    ]];
    _pencilPromptBanner = banner;
}

- (void)c4_onEnablePencil:(id)sender {
    (void)sender;
    _pencilModeEnabled = YES;
    _pencilPromptDismissed = YES;
    [_pencilPromptBanner removeFromSuperview];
    _pencilPromptBanner = nil;
    [self c4_showPencilToolbar];
}

- (void)c4_onDismissPencilPrompt:(id)sender {
    (void)sender;
    _pencilPromptDismissed = YES;
    [_pencilPromptBanner removeFromSuperview];
    _pencilPromptBanner = nil;
}

- (UIButton *)c4_makeMarbleButton:(NSString *)title tag:(NSInteger)tag {
    UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
    b.translatesAutoresizingMaskIntoConstraints = NO;
    b.tag = tag;
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:[UIColor colorWithRed:0.96 green:0.89 blue:0.70 alpha:1.0] forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightBold];
    b.backgroundColor = [UIColor colorWithRed:0.15 green:0.12 blue:0.09 alpha:0.90];
    b.layer.cornerRadius = 6.0;
    b.layer.borderWidth = 1.0;
    b.layer.borderColor = [UIColor colorWithRed:0.82 green:0.68 blue:0.36 alpha:0.85].CGColor;
    [b.widthAnchor constraintEqualToConstant:30.0].active = YES;
    [b.heightAnchor constraintEqualToConstant:30.0].active = YES;
    [b addTarget:self action:@selector(c4_onPencilToolbarBtn:) forControlEvents:UIControlEventTouchUpInside];
    return b;
}

- (void)c4_showPencilToolbar {
    if (_pencilToolbar) {
        _pencilToolbar.hidden = NO;
        return;
    }
    UIView *bar = [[UIView alloc] init];
    bar.translatesAutoresizingMaskIntoConstraints = NO;
    bar.backgroundColor = [UIColor colorWithRed:0.08 green:0.06 blue:0.05 alpha:0.78];
    bar.layer.cornerRadius = 8.0;
    bar.layer.borderWidth = 1.0;
    bar.layer.borderColor = [UIColor colorWithRed:0.76 green:0.62 blue:0.32 alpha:0.70].CGColor;

    UIStackView *stack = [[UIStackView alloc] init];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 4.0;
    stack.alignment = UIStackViewAlignmentCenter;

    _pencilConfirmBtn  = [self c4_makeMarbleButton:@"✓" tag:1];
    _pencilCancelBtn   = [self c4_makeMarbleButton:@"✕" tag:2];
    UIButton *rotBld   = [self c4_makeMarbleButton:@"R" tag:3];
    UIButton *zoomIn   = [self c4_makeMarbleButton:@"+" tag:4];
    UIButton *zoomOut  = [self c4_makeMarbleButton:@"−" tag:5];
    UIButton *camL     = [self c4_makeMarbleButton:@"↺" tag:6];
    UIButton *camR     = [self c4_makeMarbleButton:@"↻" tag:7];
    UIButton *pause    = [self c4_makeMarbleButton:@"❚❚" tag:8];
    _pencilCollapseBtn = [self c4_makeMarbleButton:@"▴" tag:9];

    UILongPressGestureRecognizer *lp = [[UILongPressGestureRecognizer alloc]
        initWithTarget:self action:@selector(c4_onCollapseLongPress:)];
    lp.minimumPressDuration = 0.60;
    [_pencilCollapseBtn addGestureRecognizer:lp];

    for (UIButton *b in @[_pencilCollapseBtn, _pencilConfirmBtn, _pencilCancelBtn, rotBld, zoomIn, zoomOut, camL, camR, pause]) {
        [stack addArrangedSubview:b];
    }

    [bar addSubview:stack];
    [self.view addSubview:bar];

    [NSLayoutConstraint activateConstraints:@[
        [bar.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor constant:10],
        [bar.centerYAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.centerYAnchor],
        [stack.topAnchor constraintEqualToAnchor:bar.topAnchor constant:4],
        [stack.bottomAnchor constraintEqualToAnchor:bar.bottomAnchor constant:-4],
        [stack.leadingAnchor constraintEqualToAnchor:bar.leadingAnchor constant:4],
        [stack.trailingAnchor constraintEqualToAnchor:bar.trailingAnchor constant:-4],
    ]];

    _pencilToolbar = bar;
    _pencilStack = stack;
    _pencilToolbarCollapsed = NO;
    [self c4_updateConfirmHighlight];
}

- (void)c4_onCollapseLongPress:(UILongPressGestureRecognizer *)g {
    if (g.state == UIGestureRecognizerStateBegan) {
        _pencilModeEnabled = NO;
        _pencilParkedValid = NO;
        _pencilToolbar.hidden = YES;
    }
}

- (void)c4_onPencilToolbarBtn:(UIButton *)sender {
    switch (sender.tag) {
        case 1: /* Confirm parked building */
            if (_pencilParkedValid && port_build_tool_kind() == 1) {
                [self c4_commitBuildClickAt:_pencilParkedPt];
                _pencilParkedValid = NO;
                [self c4_updateConfirmHighlight];
            }
            break;
        case 2: /* Cancel / Right-click */
            [self c4_cancelBuildAction];
            break;
        case 3: /* Rotate building (R) */
            if (_pencilParkedValid) send_game_mouse(0x200, _pencilParkedPt);
            send_tap_key('R', 19);
            break;
        case 4: /* Zoom in */
            port_pinch(1.18);
            break;
        case 5: /* Zoom out */
            port_pinch(0.84);
            break;
        case 6: /* Rotate 3D camera left */
            port_twist(18.0);
            break;
        case 7: /* Rotate 3D camera right */
            port_twist(-18.0);
            break;
        case 8: /* Pause (P) */
            send_tap_key('P', 0x19);
            break;
        case 9: /* Collapse / Expand */
            _pencilToolbarCollapsed = !_pencilToolbarCollapsed;
            for (UIView *v in _pencilStack.arrangedSubviews) {
                if (v != _pencilCollapseBtn) v.hidden = _pencilToolbarCollapsed;
            }
            [_pencilCollapseBtn setTitle:(_pencilToolbarCollapsed ? @"▾" : @"▴") forState:UIControlStateNormal];
            break;
    }
}

- (void)c4_pencilTouchesBegan:(UITouch *)t {
    CGPoint pt = [t locationInView:self.metalView];
    _pencilTouch = t;
    _pencilStartPt = pt;
    _pencilLastPt = pt;
    _pencilMoved = NO;
    _pencilPanning = NO;
    _pencilHoldCancelled = NO;
    _buildDragging = NO;
    _buildMouseDownSent = NO;

    int kind = port_build_tool_kind();
    if (kind == 1 || kind == 2) {
        /* Ne pomeraj parkiranu zgradu dok ne krene drag (> 8 pt) */
        if (!(kind == 1 && _pencilParkedValid)) {
            send_game_mouse(0x200, pt);
        }
        NSUInteger tok = ++_pencilHoldToken;
        __weak typeof(self) weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.10 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            typeof(self) st = weakSelf;
            if (!st) return;
            if (st->_pencilTouch != nil && st->_pencilHoldToken == tok && !st->_pencilMoved) {
                st->_pencilHoldCancelled = YES;
                [st c4_cancelBuildAction];
            }
        });
    } else {
        _pencilParkedValid = NO;
        [self c4_updateConfirmHighlight];
        send_game_mouse(0x200, pt);
        NSUInteger tok = ++_pencilHoldToken;
        CGPoint holdPt = pt;
        __weak typeof(self) weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.65 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            typeof(self) st = weakSelf;
            if (!st) return;
            if (st->_pencilTouch != nil && st->_pencilHoldToken == tok && !st->_pencilMoved) {
                st->_pencilHoldCancelled = YES;
                send_game_mouse(0x200, holdPt);
                send_game_mouse(0x204, holdPt);
                send_game_mouse(0x205, holdPt);
                [st c4_flashCancelButton];
            }
        });
    }
}

- (void)c4_pencilTouchesMoved:(UITouch *)t {
    CGPoint pt = [t locationInView:self.metalView];
    double dist = hypot(pt.x - _pencilStartPt.x, pt.y - _pencilStartPt.y);
    int kind = port_build_tool_kind();

    if (!_pencilMoved && dist > 8.0) {
        _pencilMoved = YES;
        _pencilHoldToken++;
    }

    if (kind == 1) {
        if (_pencilMoved) {
            _pencilParkedValid = YES;
            _pencilParkedPt = pt;
            send_game_mouse(0x200, pt);
            [self c4_updateConfirmHighlight];
        }
    } else if (kind == 2) {
        if (!_buildDragging && dist > 10.0) {
            _buildDragging = YES;
            send_game_mouse(0x200, _pencilStartPt);
            send_game_mouse(0x201, _pencilStartPt);
            _buildMouseDownSent = YES;
        }
        if (_buildDragging) {
            send_game_mouse(0x200, pt);
        }
    } else {
        if (!_pencilPanning && dist > 10.0) {
            _pencilPanning = YES;
            port_slide(1, 0, 0, 0, self.metalView.bounds.size.height);
        }
        if (_pencilPanning) {
            double dx = pt.x - _pencilLastPt.x;
            double dy = pt.y - _pencilLastPt.y;
            port_slide(0, 0, dx, dy, self.metalView.bounds.size.height);
        }
    }
    _pencilLastPt = pt;
}

- (void)c4_pencilTouchesEnded:(UITouch *)t {
    CGPoint pt = [t locationInView:self.metalView];
    _pencilHoldToken++;
    int kind = port_build_tool_kind();

    if (!_pencilHoldCancelled) {
        if (kind == 1) {
            if (_pencilMoved) {
                /* Park building preview for rotation/adjustment/confirm */
                _pencilParkedValid = YES;
                _pencilParkedPt = pt;
                send_game_mouse(0x200, pt);
                [self c4_updateConfirmHighlight];
            } else {
                /* Short tap: confirm parked building if near it, or quick-place at tap */
                CGPoint target = (_pencilParkedValid && hypot(pt.x - _pencilParkedPt.x, pt.y - _pencilParkedPt.y) < 140.0)
                    ? _pencilParkedPt : pt;
                [self c4_commitBuildClickAt:target];
                _pencilParkedValid = NO;
                [self c4_updateConfirmHighlight];
            }
        } else if (kind == 2) {
            if (_buildDragging) {
                send_game_mouse(0x200, pt);
                if (_buildMouseDownSent) send_game_mouse(0x202, pt);
            } else {
                send_game_mouse(0x200, pt);
                send_game_mouse(0x201, pt);
                send_game_mouse(0x202, pt);
            }
        } else {
            if (!_pencilPanning) {
                send_game_mouse(0x200, pt);
                send_game_mouse(0x201, pt);
                send_game_mouse(0x202, pt);
            }
        }
    }

    _pencilTouch = nil;
    _pencilMoved = NO;
    _pencilPanning = NO;
    _pencilHoldCancelled = NO;
    _buildDragging = NO;
    _buildMouseDownSent = NO;
}

- (void)pencilInteractionDidTap:(UIPencilInteraction *)interaction {
    (void)interaction;
    if (!_pencilModeEnabled) return;
    if (port_build_tool_kind() == 1) {
        if (_pencilParkedValid) send_game_mouse(0x200, _pencilParkedPt);
        send_tap_key('R', 19);
    } else {
        [self c4_cancelBuildAction];
    }
}

@end

void *port_view(uint32_t hwnd) { win_h = hwnd; return (__bridge void *)g_view; }
double port_refresh(void) { NSInteger r = UIScreen.mainScreen.maximumFramesPerSecond; return r > 0 ? (double)r : 60.0; }


static void c4_perf_tick(void) {
    if (!c4_debug_log_setting()) return;
    static double lastTick = 0.0, lastReport = 0.0, maxDt = 0.0;
    static int ticks = 0, spikes = 0;
    double now = CACurrentMediaTime();
    if (lastTick > 0.0) {
        double dt = (now - lastTick) * 1000.0;
        if (dt > maxDt) maxDt = dt;
        if (dt > 35.0) spikes++;
    }
    lastTick = now;
    ticks++;
    if (lastReport == 0.0) { lastReport = now; return; }
    double elapsed = now - lastReport;
    if (elapsed < 5.0) return;

    task_vm_info_data_t vm;
    mach_msg_type_number_t vmCnt = TASK_VM_INFO_COUNT;
    double ramMB = 0.0;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &vmCnt) == KERN_SUCCESS) {
        ramMB = (double)vm.phys_footprint / (1024.0 * 1024.0);
    }

    static const char *thermNames[] = { "Nominal", "Fair", "Serious", "Critical" };
    NSInteger ts = (NSInteger)NSProcessInfo.processInfo.thermalState;
    const char *therm = (ts >= 0 && ts <= 3) ? thermNames[ts] : "Unknown";

    thread_act_array_t threads = NULL;
    mach_msg_type_number_t tCount = 0;
    double totalCpu = 0.0;
    char topBuf[512] = "";
    size_t pos = 0;
    if (task_threads(mach_task_self(), &threads, &tCount) == KERN_SUCCESS) {
        for (mach_msg_type_number_t i = 0; i < tCount; i++) {
            thread_extended_info_data_t ti;
            mach_msg_type_number_t tiCnt = THREAD_EXTENDED_INFO_COUNT;
            if (thread_info(threads[i], THREAD_EXTENDED_INFO, (thread_info_t)&ti, &tiCnt) == KERN_SUCCESS) {
                double pct = (double)ti.pth_cpu_usage / 10.0;
                totalCpu += pct;
                if (pct >= 3.0 && pos + 64 < sizeof(topBuf)) {
                    const char *name = ti.pth_name[0] ? ti.pth_name : (i == 0 ? "main" : "worker");
                    pos += (size_t)snprintf(topBuf + pos, sizeof(topBuf) - pos, "%s:%.1f%%(p%d) ", name, pct, ti.pth_curpri);
                }
            }
            mach_port_deallocate(mach_task_self(), threads[i]);
        }
        vm_deallocate(mach_task_self(), (vm_address_t)threads, tCount * sizeof(thread_t));
    }

    extern void c4_prof_take(uint64_t out[11]);
    uint64_t po[11] = {0};
    c4_prof_take(po);
    double pf_d = po[0] ? (double)po[0] : 1.0;
    fprintf(stderr, "[PERF] %.1fs | fps=%.1f game=%.1fms cpu=%.1fms pres=%.1fms | draws=%llu rt=%llu clr=%llu cp=%llu d3d=%llu(skip=%llu) | RAM=%.1fMB | Thermal=%s | max_dt=%.1fms | %s\n",
            elapsed, (double)po[0] / elapsed, (double)po[1] / (pf_d * 1e6), (double)po[2] / (pf_d * 1e6), (double)po[3] / (pf_d * 1e6),
            (unsigned long long)(po[0] ? po[5] / po[0] : 0), (unsigned long long)(po[0] ? po[6] / po[0] : 0),
            (unsigned long long)(po[0] ? po[7] / po[0] : 0), (unsigned long long)(po[0] ? po[8] / po[0] : 0),
            (unsigned long long)(po[0] ? po[9] / po[0] : 0), (unsigned long long)(po[0] ? po[10] / po[0] : 0),
            ramMB, therm, maxDt, topBuf);

    lastReport = now;
    ticks = 0;
    spikes = 0;
    maxDt = 0.0;
}

static void pump(void) {
    c4_perf_tick();
    if (!pthread_main_np()) return;
    @autoreleasepool { while (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true) == kCFRunLoopRunHandledSource) {} }


    if (g_buildMouseUpPending &&
        CACurrentMediaTime() >= g_buildMouseUpDeadline) {
        CGPoint releasePoint = g_buildMouseUpPoint;
        CFTimeInterval held = CACurrentMediaTime() - g_buildMouseDownTime;
        g_buildMouseUpPending = NO;
        send_game_mouse(0x202, releasePoint);
        NSLog(@"[C4_TOUCH] CLICK UP: held=%.3f", held);
    }
    port_hotkeys_frame();

    if (g_vc) [g_vc updateKeyboardFocus];
    port_lists();
    if (closing) { closing = 0; uint32_t h = win_h ? win_h : hle_first_hwnd(); if (h) hle_post_message(h, 0x10, 0, 0); }
}
void port_pump(void) { pump(); }

uint32_t hle_resolve_nth(const char *name, int nth);
static void next_shim(const char *n) { uint32_t v = hle_resolve_nth(n, 1); if (!v) hle_fatal("no second %s", n); recomp_lookup_import(v)(); }
static void u_ShowWindow(void) { uint32_t h = A32(0), show = A32(1); next_shim("ShowWindow"); if (show && !hle_window_parent(h) && !win_h) port_view(h); }
static void u_ShowCursor(void) { next_shim("ShowCursor"); }
static void u_MessageBoxA(void) {
    const char *t = ASTR(1) ? ASTR(1) : "", *c = ASTR(2) ? ASTR(2) : "Caesar IV";
    port_log("MessageBox: %s: %s", c, t); port_backtrace();
    uint32_t type = A32(3) & 15, r = (type == 4 || type == 3) ? 6 : 1;
    RET(r, 4);
}
static void u_LoadLibraryA(void) {
    const char *n = ASTR(0) ? ASTR(0) : "", *b = n;
    for (const char *p = n; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    const char *e = strrchr(b, '.'); size_t z = e ? (size_t)(e - b) : strlen(b);
    for (int i = 0; port_dlls[i].name; i++) if (strlen(port_dlls[i].name) == z && !strncasecmp(port_dlls[i].name, b, z)) RET(dll_base[i], 1);
    if (e && (!strcasecmp(e, ".asi") || !strcasecmp(e, ".m3d") || !strcasecmp(e, ".flt"))) { hle_set_last_error(126); RET(0, 1); }
    next_shim("LoadLibraryA");
}
const win32hle_shim port_user[] = {
    { "LoadLibraryA", u_LoadLibraryA }, { "ShowWindow", u_ShowWindow },
    { "ShowCursor", u_ShowCursor }, { "MessageBoxA", u_MessageBoxA }, { 0, 0 }
};

static void on_exit_(int code) { port_log("exit %d", code); }

static void start_game_engine(void) {
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES)[0];
    NSString *caches = NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES)[0];
    strlcpy(docs_folder, docs.fileSystemRepresentation, sizeof docs_folder);
    strlcpy(port_made, caches.fileSystemRepresentation, sizeof port_made);
    snprintf(user_folder, sizeof user_folder, "%s/user", docs_folder);
    strlcpy(port_root, NSBundle.mainBundle.resourcePath.fileSystemRepresentation, sizeof port_root);

    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *gameDir = [docs stringByAppendingPathComponent:@"game"];
    [fm createDirectoryAtPath:gameDir withIntermediateDirectories:YES attributes:nil error:nil];
    [fm createDirectoryAtPath:@(user_folder) withIntermediateDirectories:YES attributes:nil error:nil];

    if (c4_debug_log_setting()) {
        NSString *logPath = [docs stringByAppendingPathComponent:@"caesar4_ios.log"];
        freopen(logPath.fileSystemRepresentation, "w", stderr);
        setvbuf(stderr, 0, _IOLBF, 0); dup2(2, 1); logf_ = fopen(logPath.fileSystemRepresentation, "a");
    } else {
        freopen("/dev/null", "w", stderr);
        dup2(2, 1); logf_ = NULL;
    }
    setenv("C4_CACHE_DIR", caches.fileSystemRepresentation, 1);
    NSString *cacheShader = [caches stringByAppendingPathComponent:@"mtld3d_shaders.bin"];
    NSString *bundleShader = [[NSBundle mainBundle] pathForResource:@"mtld3d_shaders" ofType:@"bin"];
    if (bundleShader && ![fm fileExistsAtPath:cacheShader]) {
        [fm copyItemAtPath:bundleShader toPath:cacheShader error:nil];
    }
    if (c4_debug_log_setting() && [fm fileExistsAtPath:cacheShader]) {
        NSString *exportShader = [docs stringByAppendingPathComponent:@"mtld3d_shaders.bin"];
        [fm removeItemAtPath:exportShader error:nil];
        [fm copyItemAtPath:cacheShader toPath:exportShader error:nil];
    }

    unsigned long long physMB = NSProcessInfo.processInfo.physicalMemory / (1024ULL * 1024ULL);
    int vramBudget = 1024, vbibCap = 192, pageboxCap = 48;
    if (physMB <= 4608) {
        vramBudget = 768;  vbibCap = 128; pageboxCap = 32;
    } else if (physMB <= 6656) {
        vramBudget = 1024; vbibCap = 192; pageboxCap = 48;
    } else if (physMB <= 9216) {
        vramBudget = 1536; vbibCap = 256; pageboxCap = 64;
    } else {
        vramBudget = 2048; vbibCap = 384; pageboxCap = 96;
    }

    char mtlCfg[320];
    snprintf(mtlCfg, sizeof(mtlCfg),
             "memory.vramBudgetMB=%d;memory.vbibRetentionCapMB=%d;memory.pageboxPoolCapMB=%d;present.maxFps=0;present.maxFrameLatency=4;adapter.spoof=nvidia",
             vramBudget, vbibCap, pageboxCap);
    setenv("MTLD3D_CONFIG", mtlCfg, 1);



    setenv("TMPDIR", NSTemporaryDirectory().fileSystemRepresentation, 1);
    setenv("PORT_PROGRAM", [@(port_made) stringByAppendingPathComponent:@"caesar4-ios"].fileSystemRepresentation, 1);
    setenv("TRACE", "hotkeys", 1);
    setenv("HLE_DITRACE", "1", 1);
    setenv("HLE_MSGTRACE", "1", 1);
    chdir(docs_folder);

    struct sigaction sa = { 0 }; sa.sa_sigaction = crashed; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static char alt[1 << 20]; stack_t ss = { alt, sizeof alt, 0 }; sigaltstack(&ss, 0);
    int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT };
    for (int i = 0; i < 6; i++) sigaction(sigs[i], &sa, 0);

    hle_mem_init();
    win32hle_trace = port_trace("calls");
    port_best_size(&port_screen_w, &port_screen_h);
    if (port_screen_w < 800) { port_screen_w = 1280; port_screen_h = 800; }

    const win32hle_shim *ours[] = {
        port_user, port_wide, port_misc, port_crt, port_gdi, port_audio,
        port_dinput, port_trackpad, port_hotkeys, port_animtables,
        port_skeleton_shims, port_pulse_shims, port_draw_shims
    };
    const win32hle_shim *theirs[] = {
        win32hle_dinput, win32hle_dsound, win32hle_kernel32, win32hle_kernel32_ext,
        win32hle_kernel32_crt, win32hle_module, win32hle_user32, win32hle_winmm,
        win32hle_ole32, win32hle_advapi32, win32hle_wsock32
    };
    for (size_t i = 0; i < sizeof ours / sizeof *ours; i++) win32hle_register(ours[i]);
    for (size_t i = 0; i < sizeof theirs / sizeof *theirs; i++) win32hle_register(theirs[i]);

    port_d3d_init(); port_xml_init(); port_script_init(); hle_dsound_register_com(); eh32_standalone_init();
    hle_set_drive('c', docs_folder);
    hle_set_overlay(docs_folder, user_folder);
    port_start_settings(user_folder);

    hle_set_command_line(strdup("\"C:\\game\\CaesarIV.exe\""));
    hle_set_screen_size(port_screen_w, port_screen_h);
    hle_set_pump_hook(pump);
    hle_on_exit = on_exit_;
    hle_mark_main_thread();
    mach_enter();

    load_dlls();
    char srcExe[1024];
    snprintf(srcExe, sizeof srcExe, "%s/game/CaesarIV.exe", docs_folder);
    load_game(srcExe);
    hle_call_guest(0x6ACD2E, 0, NULL);

    port_trackpad_init(); port_hotkeys_init(); port_animtables_init();
    port_skeletons_init(); port_pulses_init(); setenv("DRAW_FILTER", "1", 0); port_draw_init(); port_walk_init();
    chdir(gameDir.fileSystemRepresentation);

    port_log("Starting Caesar IV at %dx%d", port_screen_w, port_screen_h);
    hle_call_guest(0x6AC89F, 0, NULL);
}

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation SceneDelegate
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)connectionOptions {
    if (![scene isKindOfClass:[UIWindowScene class]]) return;
    UIWindowScene *ws = (UIWindowScene *)scene;
    self.window = [[UIWindow alloc] initWithWindowScene:ws];
    g_win = self.window;
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES)[0];
    NSString *gameDir = [docs stringByAppendingPathComponent:@"game"];
    [[NSFileManager defaultManager] createDirectoryAtPath:gameDir withIntermediateDirectories:YES attributes:nil error:nil];
    ios_show_launcher(self.window, gameDir, ^{
        g_vc = [GameViewController new];
        self.window.rootViewController = g_vc;
        [self.window makeKeyAndVisible];
        [NSTimer scheduledTimerWithTimeInterval:0.05 repeats:NO block:^(NSTimer *t) { (void)t; start_game_engine(); }];
    });
}
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation AppDelegate
- (UISceneConfiguration *)application:(UIApplication *)application configurationForConnectingSceneSession:(UISceneSession *)connectingSceneSession options:(UISceneConnectionOptions *)options {
    return [[UISceneConfiguration alloc] initWithName:@"Default Configuration" sessionRole:connectingSceneSession.role];
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class]));
    }
}
