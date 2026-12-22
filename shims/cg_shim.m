#import <UIKit/UIKit.h>
#import <CoreFoundation/CoreFoundation.h>

uint32_t CGMainDisplayID(void) { return 1; }

static void get_device_modes(size_t out[4][2], int *count) {
    CGRect b = UIScreen.mainScreen.bounds;
    double lw = b.size.width >= b.size.height ? b.size.width : b.size.height;
    double lh = b.size.width >= b.size.height ? b.size.height : b.size.width;
    if (lw <= 0 || lh <= 0) { lw = 1024; lh = 768; }
    double max_s = UIScreen.mainScreen.scale;
    if (max_s < 1.0) max_s = 2.0;
    double scales[3] = { 1.0, 1.5, max_s };
    int n = 0;
    for (int i = 0; i < 3; i++) {
        if (scales[i] > max_s + 0.05) continue;
        size_t w = ((size_t)lround(lw * scales[i])) & ~1ULL;
        size_t h = ((size_t)lround(lh * scales[i])) & ~1ULL;
        int dup = 0;
        for (int j = 0; j < n; j++) if (out[j][0] == w && out[j][1] == h) dup = 1;
        if (!dup && w >= 800 && h >= 600) {
            out[n][0] = w;
            out[n][1] = h;
            n++;
        }
    }
    *count = n;
}

CFTypeRef CGDisplayCopyDisplayMode(uint32_t d) {
    (void)d;
    size_t modes[4][2] = {{0}};
    int n = 0;
    get_device_modes(modes, &n);
    int idx = n > 0 ? (n - 1) : 0;
    return CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &idx);
}

CFArrayRef CGDisplayCopyAllDisplayModes(uint32_t d, CFDictionaryRef opt) {
    (void)d; (void)opt;
    size_t modes[4][2] = {{0}};
    int n = 0;
    get_device_modes(modes, &n);
    CFTypeRef arrVals[4];
    for (int i = 0; i < n; i++) {
        arrVals[i] = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &i);
    }
    CFArrayRef arr = CFArrayCreate(kCFAllocatorDefault, arrVals, n, &kCFTypeArrayCallBacks);
    for (int i = 0; i < n; i++) if (arrVals[i]) CFRelease(arrVals[i]);
    return arr;
}

size_t CGDisplayModeGetPixelWidth(CFTypeRef m) {
    int idx = 0;
    if (m && CFGetTypeID(m) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)m, kCFNumberIntType, &idx);
    size_t modes[4][2] = {{0}};
    int n = 0;
    get_device_modes(modes, &n);
    return (idx >= 0 && idx < n) ? modes[idx][0] : 1180;
}

size_t CGDisplayModeGetPixelHeight(CFTypeRef m) {
    int idx = 0;
    if (m && CFGetTypeID(m) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)m, kCFNumberIntType, &idx);
    size_t modes[4][2] = {{0}};
    int n = 0;
    get_device_modes(modes, &n);
    return (idx >= 0 && idx < n) ? modes[idx][1] : 820;
}

double CGDisplayModeGetRefreshRate(CFTypeRef m) {
    (void)m;
    NSInteger fps = UIScreen.mainScreen.maximumFramesPerSecond;
    return fps > 0 ? (double)fps : 60.0;
}
