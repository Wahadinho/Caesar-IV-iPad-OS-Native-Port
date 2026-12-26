#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#include <pthread.h>
#include "port.h"

double port_pixels_per_point(void) {
    double s = UIScreen.mainScreen.scale;
    return s > 0 ? s : 2.0;
}

void port_screen_panel(int *w, int *h) {
    CGRect b = UIScreen.mainScreen.nativeBounds;
    int pw = (int)lround(b.size.width), ph = (int)lround(b.size.height);
    if (pw < ph) { int t = pw; pw = ph; ph = t; } // landscape default
    *w = pw > 0 ? pw : 1920;
    *h = ph > 0 ? ph : 1200;
}

static int c4_read_saved_res(int *w, int *h);
static int c4_read_res_v3(int *w, int *h);
/* C4_INSTANT_RES_OVERRIDE */
void c4_apply_resolution_now(int w, int h) {
    if (w < 640 || h < 480) return;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setInteger:w forKey:@"c4_res_w"];
    [ud setInteger:h forKey:@"c4_res_h"];
    [ud synchronize];
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString *path = [docs stringByAppendingPathComponent:@"user/resolution.conf"];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [[NSString stringWithFormat:@"%dx%d\n", w, h] writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    port_log("C4 instant override -> %dx%d", w, h);
}

void port_best_size(int *w, int *h) {
    int sw = 0, sh = 0;
    if (c4_read_res_v3(&sw, &sh)) {
        *w = sw; *h = sh;
        port_log("res boot_v3 -> %dx%d", *w, *h);
        return;
    }
    CGRect b = UIScreen.mainScreen.bounds;
    double k = port_pixels_per_point();
    int pw = (int)lround(b.size.width * k), ph = (int)lround(b.size.height * k);
    if (pw < ph) { int t = pw; pw = ph; ph = t; }
    *w = pw > 0 ? pw : 1920;
    *h = ph > 0 ? ph : 1200;
}

static void add_size_unique(int (*out)[2], int *n, int max, int w, int h) {
    if (w <= 0 || h <= 0 || *n >= max) return;
    for (int i = 0; i < *n; i++) {
        if (out[i][0] == w && out[i][1] == h) return;
    }
    out[*n][0] = w;
    out[*n][1] = h;
    (*n)++;
}

/* C4_PERSIST_RES */
static NSString *c4_res_conf_path(const char *user) {
    NSString *base = user && user[0] ? @(user) : NSHomeDirectory();
    return [[base stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"user/resolution.conf"];
}

static int c4_load_saved_size(const char *user, int *w, int *h) {
    NSString *path = c4_res_conf_path(user);
    NSString *txt = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    if (!txt.length) return 0;
    int sw = 0, sh = 0;
    if (sscanf(txt.UTF8String, "%dx%d", &sw, &sh) == 2 && sw >= 640 && sh >= 480) {
        *w = sw; *h = sh;
        return 1;
    }
    return 0;
}

/* C4_RES_BOOT_FIX */
static NSString *c4_res_file_path(void) {
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    return [docs stringByAppendingPathComponent:@"user/resolution.conf"];
}

static int c4_read_saved_res(int *w, int *h) {
    NSString *txt = [NSString stringWithContentsOfFile:c4_res_file_path() encoding:NSUTF8StringEncoding error:nil];
    if (!txt.length) return 0;
    int sw = 0, sh = 0;
    if (sscanf(txt.UTF8String, "%dx%d", &sw, &sh) == 2 && sw >= 640 && sh >= 480) {
        *w = sw; *h = sh;
        return 1;
    }
    return 0;
}

/* C4_RES_LOCK_V2 */
static NSString *c4_res_path_v2(void) {
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    return [docs stringByAppendingPathComponent:@"user/resolution.conf"];
}

static int c4_read_res_v2(int *w, int *h) {
    NSString *path = c4_res_path_v2();
    NSString *txt = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    if (!txt.length) return 0;
    int sw = 0, sh = 0;
    if (sscanf(txt.UTF8String, "%dx%d", &sw, &sh) == 2 && sw >= 640 && sh >= 480) {
        *w = sw; *h = sh;
        return 1;
    }
    return 0;
}

void c4_save_size(int w, int h) {
    if (w < 640 || h < 480) return;
    NSString *path = c4_res_path_v2();
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *payload = [NSString stringWithFormat:@"%dx%d\n", w, h];
    BOOL ok = [payload writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    port_log("res save(%d) %s -> %dx%d", ok ? 1 : 0, path.UTF8String, w, h);
}

/* C4_RES_DEFAULTS_SYNC */
static NSString *c4_res_path_v3(void) {
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    return [docs stringByAppendingPathComponent:@"user/resolution.conf"];
}

static int c4_read_res_v3(int *w, int *h) {
    NSString *path = c4_res_path_v3();
    NSString *txt = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    int sw = 0, sh = 0;
    if (txt.length && sscanf(txt.UTF8String, "%dx%d", &sw, &sh) == 2 && sw >= 640 && sh >= 480) {
        *w = sw; *h = sh;
        return 1;
    }
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    sw = (int)[ud integerForKey:@"c4_res_w"];
    sh = (int)[ud integerForKey:@"c4_res_h"];
    if (sw >= 640 && sh >= 480) {
        *w = sw; *h = sh;
        return 1;
    }
    return 0;
}

void c4_save_size_v3(int w, int h) {
    if (w < 640 || h < 480) return;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setInteger:w forKey:@"c4_res_w"];
    [ud setInteger:h forKey:@"c4_res_h"];
    [ud synchronize];
    NSString *path = c4_res_path_v3();
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *payload = [NSString stringWithFormat:@"%dx%d\n", w, h];
    BOOL ok = [payload writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
    port_log("res save_v3(%d) %s -> %dx%d", ok ? 1 : 0, path.UTF8String, w, h);
}

/* C4_LAUNCHER_MSAA */
static int c4_valid_msaa(int value) {
    return value == 0 || value == 2 || value == 4 || value == 8;
}

int c4_msaa_supported(int value) {
    if (!c4_valid_msaa(value)) return 0;
    if (value == 0) return 1;

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    return device && [device supportsTextureSampleCount:(NSUInteger)value];
}

static int c4_msaa_default(void) {
    return 0;
}

int c4_msaa_setting(void) {
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    if (![ud objectForKey:@"c4_msaa"]) return c4_msaa_default();
    int value = (int)[ud integerForKey:@"c4_msaa"];
    return c4_msaa_supported(value) ? value : c4_msaa_default();
}

void c4_save_msaa_setting(int value) {
    if (!c4_msaa_supported(value)) value = c4_msaa_default();
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setInteger:value forKey:@"c4_msaa"];
    [ud synchronize];
}

int port_screen_hz(void) {
    NSInteger r = UIScreen.mainScreen.maximumFramesPerSecond;
    return r > 0 ? (int)r : 60;
}

int port_screen_sizes(int (*out)[2], int max) {
    if (max <= 0) return 0;
    int bw = 0, bh = 0;
    port_screen_panel(&bw, &bh);
    double scales[] = { 0.5, 0.75, 1.0 };
    int n = 0;
    for (int i = 0; i < 3; i++) {
        int w = (int)lround(bw * scales[i]);
        int h = (int)lround(bh * scales[i]);
        add_size_unique(out, &n, max, w, h);
    }
    return n ? n : 1;
}

enum { STORE = 0x4988C0, GET_INT = 0x80EA60, SET_INT = 0x80E9A0, SAVE = 0x562B60 };
static const struct { const char *name; uint32_t key; } KEYS[] = {
    { "Game Window Width", 0xD1CECC },
    { "Game Window Height", 0xD1CEC8 },
    { "Full Screen Mode", 0xD1CEF0 }
};

uint32_t port_call_this(uint32_t fn, uint32_t self, int n, const uint32_t *a) {
    uint32_t esp0 = g_esp;
    for (int i = n - 1; i >= 0; i--) PUSH32(g_esp, a[i]);
    PUSH32(g_esp, RECOMP_RETADDR); g_ecx = self;
    recomp_resolve(fn)();
    if (g_esp != esp0) hle_fatal("settings: %08X left the stack at %08X, not %08X", fn, g_esp, esp0);
    return g_eax;
}

static uint32_t key_of(const char *name) {
    for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++)
        if (!strcmp(KEYS[i].name, name)) return KEYS[i].key;
    return 0;
}

static int ready(void) { return pthread_main_np() && MEM32(0xD1CECC) && MEM32(0xD1CEF0); }

int port_game_setting(const char *name, int *v) {
    uint32_t k = key_of(name);
    if (!ready() || !k) return 0;
    uint32_t box = hle_va(hle_alloc(4)); MEM32(box) = 0; uint32_t a[2] = { k, box };
    int found = (port_call_this(GET_INT, port_call_this(STORE, 0, 0, NULL), 2, a) & 0xFF) != 0;
    *v = (int)MEM32(box); hle_free(hle_ptr(box));
    return found;
}

int port_set_game_setting(const char *name, int v) {
    uint32_t k = key_of(name);
    if (!ready() || !k) return 0;
    int was = 0; if (port_game_setting(name, &was) && was == v) return 1;
    uint32_t a[2] = { k, (uint32_t)v };
    port_call_this(SET_INT, port_call_this(STORE, 0, 0, NULL), 2, a);
    port_call_this(SAVE, port_call_this(STORE, 0, 0, NULL), 0, NULL);
    return 1;
}

void port_game_size_now(int *w, int *h) { *w = (int)MEM32(0xD1D314); *h = (int)MEM32(0xD1D310); }
void port_game_size_default(int *w, int *h) { *w = (int)MEM32(0xD1D080); *h = (int)MEM32(0xD1D07C); }

static const struct { const char *name; int v; } LEVEL[] = {
    { "Use default graphics quality", 0 }, { "Attachment Clipping Distance", 600 },
    { "Display Sky Detail", 1 }, { "Figure Clipping Distance", 600 },
    { "LOD Index Modifier", 5 }, { "MasterParticleDensity", 50 },
    { "PostGlareEnabled", 0 }, { "Rear Clipping Plane", 1200 },
    { "Wait for VSync", 0 }, { "Water Shader Detail", 0 }
};

void port_start_settings(const char *user) { @autoreleasepool {
    NSString *mine = [@(user) stringByAppendingPathComponent:@"game/CaesarIV.ini"];
    NSData *d = [NSData dataWithContentsOfFile:mine] ?: [NSData dataWithContentsOfFile:@"game/CaesarIV.ini"];
    NSString *t = d ? [[NSString alloc] initWithData:d encoding:NSUTF16StringEncoding] : @"";
    if (!t) t = @"";
    NSMutableArray<NSString *> *lines = [NSMutableArray new];
    for (NSString *l in [t componentsSeparatedByString:@"\r\n"]) if (l.length) [lines addObject:l];
    NSUInteger (^at)(NSString *) = ^(NSString *k) {
        return [lines indexOfObjectPassingTest:^BOOL(NSString *l, NSUInteger i, BOOL *stop) {
            return [l hasPrefix:[k stringByAppendingString:@"\t"]];
        }];
    };
    int (^get)(NSString *, int) = ^(NSString *k, int none) {
        NSUInteger i = at(k);
        return i == NSNotFound ? none : [lines[i] substringFromIndex:k.length + 1].intValue;
    };
    void (^set)(NSString *, int) = ^(NSString *k, int v) {
        NSUInteger i = at(k);
        NSString *l = [NSString stringWithFormat:@"%@\t%d", k, v];
        if (i == NSNotFound) [lines addObject:l]; else lines[i] = l;
    };
    if (get(@"Use default graphics quality", 1) || !get(@"Rear Clipping Plane", 1))
        for (size_t i = 0; i < sizeof LEVEL / sizeof *LEVEL; i++) set(@(LEVEL[i].name), LEVEL[i].v);
    if (get(@"Master Quality", -1) < 0) set(@"Master Quality", 2);
    if (get(@"Shadow Support", -1) < 0) set(@"Shadow Support", 1);
    int bw = 0, bh = 0;
    if (!c4_load_saved_size(user, &bw, &bh)) {
        port_best_size(&bw, &bh);
    }
    if (c4_read_res_v2(&bw, &bh)) {} set(@"Game Window Width", bw); set(@"Game Window Height", bh);
    set(@"Full Screen Mode", 1);
    int msaa = c4_msaa_setting();
    set(@"FullScreenAntialiasType", msaa);
    set(@"FullScreenAntialiasQuality", 0);
    port_log("settings: CaesarIV.ini FullScreenAntialiasType=%d FullScreenAntialiasQuality=0", msaa);
    NSMutableData *out = [NSMutableData dataWithBytes:"\xFF\xFE" length:2];
    [out appendData:[[[lines componentsJoinedByString:@"\r\n"] stringByAppendingString:@"\r\n"] dataUsingEncoding:NSUTF16LittleEndianStringEncoding]];
    [NSFileManager.defaultManager createDirectoryAtPath:mine.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [out writeToFile:mine atomically:YES];

    /* C4_IOS_SHADOW_512: 512x512 shadow map (4x manji GPU fillrate za senke na iPad A16) */
    NSString *docsDir = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSArray<NSString *> *ncCandidates = @[
        docsDir ? [docsDir stringByAppendingPathComponent:@"game/Data/NewConstants.txt"] : @"",
        [@(user) stringByAppendingPathComponent:@"game/Data/NewConstants.txt"],
        @"Data/NewConstants.txt",
        @"game/Data/NewConstants.txt"
    ];
    NSString *ncPath = nil;
    for (NSString *cand in ncCandidates) {
        if (cand.length && [NSFileManager.defaultManager fileExistsAtPath:cand]) { ncPath = cand; break; }
    }
    if (ncPath) {
        NSString *nc = [NSString stringWithContentsOfFile:ncPath encoding:NSISOLatin1StringEncoding error:nil];
        if (nc) {
            extern int c4_shadow_map_setting(void);
            int sm = c4_shadow_map_setting();
            NSString *smX = [NSString stringWithFormat:@"Shadow/MapSize/X;int;%d", sm];
            NSString *smY = [NSString stringWithFormat:@"Shadow/MapSize/Y;int;%d", sm];
            NSString *upd = [nc stringByReplacingOccurrencesOfString:@"Shadow/MapSize/X;int;1024" withString:smX];
            upd = [upd stringByReplacingOccurrencesOfString:@"Shadow/MapSize/X;int;512" withString:smX];
            upd = [upd stringByReplacingOccurrencesOfString:@"Shadow/MapSize/Y;int;1024" withString:smY];
            upd = [upd stringByReplacingOccurrencesOfString:@"Shadow/MapSize/Y;int;512" withString:smY];
            if (![upd isEqualToString:nc]) {
                BOOL ok = [upd writeToFile:ncPath atomically:YES encoding:NSISOLatin1StringEncoding error:nil];
                port_log("settings: NewConstants.txt (%s) Shadow/MapSize -> %dx%d (ok=%d)", ncPath.UTF8String, sm, sm, ok ? 1 : 0);
            } else {
                port_log("settings: NewConstants.txt (%s) Shadow/MapSize already %dx%d", ncPath.UTF8String, sm, sm);
            }
        }
    } else {
        port_log("settings: NewConstants.txt not found (docs=%s user=%s)", docsDir ? docsDir.UTF8String : "nil", user);
    }
} }

void c4_ios_target_res(int *w, int *h) {
    int bw = 0, bh = 0;
    port_best_size(&bw, &bh);
    c4_read_res_v2(&bw, &bh);
    if (w) *w = bw;
    if (h) *h = bh;
}
