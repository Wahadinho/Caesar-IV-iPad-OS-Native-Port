#import <UIKit/UIKit.h>
#import <CoreImage/CoreImage.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "inno.h"

extern int port_screen_sizes(int (*out)[2], int max);
extern void port_best_size(int *w, int *h);
extern void c4_save_size_v3(int w, int h);
extern int c4_msaa_setting(void);
extern int c4_msaa_supported(int value);
extern void c4_save_msaa_setting(int value);
extern int c4_fps_cap_setting(void);
extern void c4_save_fps_cap_setting(int value);
extern int c4_debug_log_setting(void);
extern void c4_save_debug_log_setting(int on);
extern int c4_upscaler_setting(void);
extern void c4_save_upscaler_setting(int value);
extern int c4_shadow_map_setting(void);
extern void c4_save_shadow_map_setting(int value);



@interface C4LauncherVC : UIViewController <UIDocumentPickerDelegate>
@property (nonatomic, strong) UIImageView *bgViewA;
@property (nonatomic, strong) UIImageView *bgViewB;
@property (nonatomic, strong) NSArray<UIImage *> *slides;
@property (nonatomic, assign) NSInteger slideIndex;
@property (nonatomic, strong) NSTimer *slideTimer;
@property (nonatomic, strong) UILabel *statusBadge;
@property (nonatomic, strong) UILabel *fileLabel;
@property (nonatomic, strong) UIProgressView *progressBar;
@property (nonatomic, strong) UILabel *progressText;
@property (nonatomic, strong) UIButton *pickBtn;
@property (nonatomic, strong) UIButton *installBtn;
@property (nonatomic, strong) UIButton *playBtn;
@property (nonatomic, strong) NSURL *pickedInstallerURL;
@property (nonatomic, assign) BOOL isInstalling;
@property (nonatomic, strong) UISegmentedControl *resolutionControl;
@property (nonatomic, strong) UILabel *resolutionDetailLabel;
@property (nonatomic, strong) UILabel *msaaDetailLabel;

@property (nonatomic, strong) UISegmentedControl *msaaControl;
@property (nonatomic, strong) UISegmentedControl *fpsControl;
@property (nonatomic, strong) UILabel *fpsDetailLabel;
@property (nonatomic, strong) UISegmentedControl *debugLogControl;
@property (nonatomic, strong) UISegmentedControl *upscalerControl;
@property (nonatomic, strong) UILabel *upscalerDetailLabel;
@property (nonatomic, strong) UISegmentedControl *shadowMapControl;
@property (nonatomic, strong) UIView *settingsDrawer;
@property (nonatomic, strong) NSLayoutConstraint *settingsDrawerTrailing;
@property (nonatomic, assign) BOOL settingsOpen;
@property (nonatomic, strong) UIButton *controlsToggleBtn;
@property (nonatomic, strong) UIStackView *controlsListStack;
@property (nonatomic, assign) BOOL controlsOpen;


@property (nonatomic, strong) NSArray<NSValue *> *resolutionModes;

@property (nonatomic, assign) CGFloat uiScale;
@property (nonatomic, copy) NSString *gameDir;
@property (nonatomic, copy) void (^onPlay)(void);
@end

static __weak C4LauncherVC *gActiveLauncher = nil;

static void C4InnoProgressCallback(uint64_t done, uint64_t total) {
    C4LauncherVC *vc = gActiveLauncher;
    if (!vc || total == 0) return;
    float pct = (float)done / (float)total;
    unsigned long long doneMB = done >> 20;
    unsigned long long totalMB = total >> 20;
    dispatch_async(dispatch_get_main_queue(), ^{
        [vc.progressBar setProgress:pct animated:YES];
        vc.progressText.text = [NSString stringWithFormat:@"Extracting: %llu / %llu MB (%.0f%%)", doneMB, totalMB, pct * 100.0f];
    });
}

static void normalize_game_folder(NSString *gameDir) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSArray<NSString *> *subfolders = @[@"app", @"game"];
    for (NSString *sub in subfolders) {
        NSString *nested = [gameDir stringByAppendingPathComponent:sub];
        BOOL isDir = NO;
        if ([fm fileExistsAtPath:nested isDirectory:&isDir] && isDir) {
            NSArray<NSString *> *items = [fm contentsOfDirectoryAtPath:nested error:nil];
            for (NSString *item in items) {
                if ([item isEqualToString:@"__support"]) continue;
                NSString *src = [nested stringByAppendingPathComponent:item];
                NSString *dst = [gameDir stringByAppendingPathComponent:item];
                [fm removeItemAtPath:dst error:nil];
                [fm moveItemAtPath:src toPath:dst error:nil];
            }
            [fm removeItemAtPath:nested error:nil];
        }
    }
    NSString *lowerData = [gameDir stringByAppendingPathComponent:@"data"];
    NSString *upperData = [gameDir stringByAppendingPathComponent:@"Data"];
    if ([fm fileExistsAtPath:lowerData] && ![fm fileExistsAtPath:upperData]) {
        [fm moveItemAtPath:lowerData toPath:upperData error:nil];
    }
}

@implementation C4LauncherVC

- (UIFont *)romanFontOfSize:(CGFloat)size bold:(BOOL)bold {
    UIFont *f = [UIFont fontWithName:@"Cinzel-Black" size:size];
    if (!f) f = [UIFont fontWithName:@"Palatino-Bold" size:size];
    if (!f) f = [UIFont systemFontOfSize:size weight:bold ? UIFontWeightHeavy : UIFontWeightSemibold];
    return f;
}

- (UIImage *)applyRomanFilterToImage:(UIImage *)input {
    if (!input || (!input.CIImage && !input.CGImage)) return input;
    CIContext *ctx = [CIContext contextWithOptions:nil];
    CIImage *ci = [[CIImage alloc] initWithImage:input];
    if (!ci) return input;
    CIFilter *color = [CIFilter filterWithName:@"CIColorControls"];
    [color setValue:ci forKey:kCIInputImageKey];
    [color setValue:@(1.12) forKey:kCIInputContrastKey];
    [color setValue:@(1.08) forKey:kCIInputSaturationKey];
    [color setValue:@(-0.05) forKey:kCIInputBrightnessKey];
    ci = color.outputImage ?: ci;
    CIFilter *vignette = [CIFilter filterWithName:@"CIVignette"];
    [vignette setValue:ci forKey:kCIInputImageKey];
    [vignette setValue:@(1.45) forKey:kCIInputIntensityKey];
    [vignette setValue:@(2.1) forKey:kCIInputRadiusKey];
    ci = vignette.outputImage ?: ci;
    CGImageRef cg = [ctx createCGImage:ci fromRect:ci.extent];
    if (!cg) return input;
    UIImage *out = [UIImage imageWithCGImage:cg];
    CGImageRelease(cg);
    return out;
}

- (void)loadSlides {
    NSMutableArray<UIImage *> *arr = [NSMutableArray array];
    for (int i = 1; i <= 8; i++) {
        NSString *name = [NSString stringWithFormat:@"%d", i];
        NSString *path = [[NSBundle mainBundle] pathForResource:name ofType:@"jpeg"]
                      ?: [[NSBundle mainBundle] pathForResource:name ofType:@"jpg"];
        if (path) {
            UIImage *raw = [UIImage imageWithContentsOfFile:path];
            UIImage *filtered = [self applyRomanFilterToImage:raw];
            if (filtered) [arr addObject:filtered];
        }
    }
    self.slides = arr;
}

- (UIButton *)makeRomanButtonWithTitle:(NSString *)title primary:(BOOL)primary {
    CGFloat s = self.uiScale;
    UIButton *btn = [UIButton buttonWithType:UIButtonTypeSystem];
    [btn setTitle:title forState:UIControlStateNormal];
    btn.titleLabel.font = [self romanFontOfSize:round((primary ? 16.5 : 13.0) * s) bold:YES];
    [btn setTitleColor:[UIColor colorWithRed:1.0 green:0.94 blue:0.76 alpha:1.0] forState:UIControlStateNormal];
    [btn setTitleColor:[UIColor colorWithWhite:0.55 alpha:0.8] forState:UIControlStateDisabled];
    CAGradientLayer *grad = [CAGradientLayer layer];
    if (primary) {
        grad.colors = @[
            (id)[UIColor colorWithRed:0.22 green:0.46 blue:0.20 alpha:0.96].CGColor,
            (id)[UIColor colorWithRed:0.10 green:0.25 blue:0.09 alpha:0.98].CGColor
        ];
    } else {
        grad.colors = @[
            (id)[UIColor colorWithRed:0.36 green:0.20 blue:0.10 alpha:0.95].CGColor,
            (id)[UIColor colorWithRed:0.20 green:0.10 blue:0.05 alpha:0.98].CGColor
        ];
    }
    grad.cornerRadius = 9.0 * s;
    grad.frame = CGRectMake(0, 0, 800, 120);
    [btn.layer insertSublayer:grad atIndex:0];
    btn.layer.cornerRadius = 9.0 * s;
    btn.layer.masksToBounds = YES;
    btn.layer.borderWidth = 1.6;
    btn.layer.borderColor = [UIColor colorWithRed:0.86 green:0.69 blue:0.31 alpha:0.92].CGColor;
    [btn.heightAnchor constraintEqualToConstant:round(40.0 * s)].active = YES;
    return btn;
}


- (void)refreshResolutionDetail {
    NSInteger index = self.resolutionControl.selectedSegmentIndex;
    if (index < 0 || index >= (NSInteger)self.resolutionModes.count) return;

    NSValue *value = self.resolutionModes[(NSUInteger)index];
    CGSize size = value.CGSizeValue;
    self.resolutionDetailLabel.text =
        [NSString stringWithFormat:@"%d × %d pixels",
         (int)llround(size.width), (int)llround(size.height)];
}

- (void)onResolutionChanged:(UISegmentedControl *)control {
    NSInteger index = control.selectedSegmentIndex;
    if (index < 0 || index >= (NSInteger)self.resolutionModes.count) return;

    NSValue *value = self.resolutionModes[(NSUInteger)index];
    CGSize size = value.CGSizeValue;

    c4_save_size_v3((int)llround(size.width), (int)llround(size.height));
    [self refreshResolutionDetail];
}

- (void)onMSAAChanged:(UISegmentedControl *)control {
    static const int values[] = { 0, 2, 4, 8 };
    NSInteger index = control.selectedSegmentIndex;

    if (index < 0 || index >= 4) return;

    int value = values[index];
    if (!c4_msaa_supported(value)) return;

    c4_save_msaa_setting(value);
    self.msaaDetailLabel.text =
        value == 0 ? @"Multisampling disabled" :
        [NSString stringWithFormat:@"%dx multisampling", value];
}

- (void)onFPSChanged:(UISegmentedControl *)control {
    static const int values[] = { 30, 40, 60 };
    NSInteger idx = control.selectedSegmentIndex;
    if (idx < 0 || idx >= 3) return;
    int v = values[idx];
    c4_save_fps_cap_setting(v);
    self.fpsDetailLabel.text =
        v == 30 ? @"Locked 30 FPS (coolest)" :
        [NSString stringWithFormat:@"%d FPS cap (idle 30 FPS)", v];
}

- (void)onDebugLogChanged:(UISegmentedControl *)control {
    c4_save_debug_log_setting(control.selectedSegmentIndex == 1 ? 1 : 0);
}

- (void)onUpscalerChanged:(UISegmentedControl *)control {
    int v = (int)control.selectedSegmentIndex;
    if (v < 0 || v > 3) return;
    c4_save_upscaler_setting(v);
    static NSString *const desc[] = {
        @"1:1 hardware scale (0 ms GPU)",
        @"1-pass CAS sharpening to 2x",
        @"MetalFX spatial to 1.5x (60 FPS)",
        @"MetalFX spatial to 2x Retina"
    };
    self.upscalerDetailLabel.text = desc[v];
}

- (void)onShadowMapChanged:(UISegmentedControl *)control {
    c4_save_shadow_map_setting(control.selectedSegmentIndex == 1 ? 1024 : 512);
}

- (void)onToggleSettingsDrawer {
    self.settingsOpen = !self.settingsOpen;
    CGFloat w = round(340.0 * self.uiScale);
    self.settingsDrawerTrailing.constant = self.settingsOpen ? round(-14.0 * self.uiScale) : w;
    [UIView animateWithDuration:0.28 delay:0 options:UIViewAnimationOptionCurveEaseInOut animations:^{
        [self.view layoutIfNeeded];
    } completion:nil];
}

- (void)onToggleControlsRollout {
    self.controlsOpen = !self.controlsOpen;
    [self.controlsToggleBtn setTitle:(self.controlsOpen ? @"TOUCH & PENCIL CONTROLS  ▴" : @"TOUCH & PENCIL CONTROLS  ▾")
                            forState:UIControlStateNormal];
    [UIView animateWithDuration:0.25 delay:0 options:UIViewAnimationOptionCurveEaseInOut animations:^{
        self.controlsListStack.hidden = !self.controlsOpen;
        self.controlsListStack.alpha = self.controlsOpen ? 1.0 : 0.0;
        [self.view layoutIfNeeded];
    } completion:nil];
}

- (UIView *)makeGraphicsPanel {
    CGFloat s = self.uiScale;
    CGFloat pad = round(13.0 * s);

    UIView *box = [[UIView alloc] init];
    box.translatesAutoresizingMaskIntoConstraints = NO;
    box.backgroundColor =
        [UIColor colorWithRed:0.12 green:0.08 blue:0.05 alpha:0.90];
    box.layer.cornerRadius = 12.0 * s;
    box.layer.borderWidth = 2.0;
    box.layer.borderColor =
        [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.90].CGColor;

    UIStackView *stack = [[UIStackView alloc] init];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    stack.axis = UILayoutConstraintAxisVertical;
    stack.alignment = UIStackViewAlignmentFill;
    stack.spacing = round(9.0 * s);
    [box addSubview:stack];

    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:box.topAnchor constant:pad],
        [stack.bottomAnchor constraintEqualToAnchor:box.bottomAnchor constant:-pad],
        [stack.leadingAnchor constraintEqualToAnchor:box.leadingAnchor constant:pad],
        [stack.trailingAnchor constraintEqualToAnchor:box.trailingAnchor constant:-pad]
    ]];

    UIColor *gold =
        [UIColor colorWithRed:0.90 green:0.74 blue:0.35 alpha:1.0];
    UIColor *pale =
        [UIColor colorWithRed:0.88 green:0.84 blue:0.76 alpha:0.95];

    UILabel *(^makeLabel)(NSString *, CGFloat, UIColor *, CGFloat) =
    ^UILabel *(NSString *text, CGFloat size, UIColor *color, CGFloat weight) {
        UILabel *label = [[UILabel alloc] init];
        label.text = text;
        label.font = [UIFont systemFontOfSize:round(size * s) weight:weight];
        label.textColor = color;
        label.numberOfLines = 1;
        return label;
    };

    UILabel *header = [[UILabel alloc] init];
    header.text = @"GRAPHICS SETTINGS";
    header.font = [self romanFontOfSize:round(12.0 * s) bold:YES];
    header.textColor = gold;
    [stack addArrangedSubview:header];

    [stack addArrangedSubview:
        makeLabel(@"RENDER RESOLUTION", 10.0, gold, UIFontWeightBold)];

    self.resolutionControl =
        [[UISegmentedControl alloc] initWithItems:@[@"1x", @"1.5x", @"2x"]];
    self.resolutionControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];

    [self.resolutionControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];

    [self.resolutionControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];

    int sizes[8][2] = {{0}};
    int count = port_screen_sizes(sizes, 8);

    NSMutableArray<NSValue *> *modes =
        [NSMutableArray arrayWithCapacity:(NSUInteger)MAX(count, 0)];

    for (int i = 0; i < count && i < 3; i++) {
        [modes addObject:
            [NSValue valueWithCGSize:CGSizeMake(sizes[i][0], sizes[i][1])]];
        [self.resolutionControl setEnabled:YES forSegmentAtIndex:i];
    }

    for (NSInteger i = MAX(count, 0); i < 3; i++) {
        [self.resolutionControl setEnabled:NO forSegmentAtIndex:i];
    }

    self.resolutionModes = modes;

    int currentW = 0, currentH = 0;
    port_best_size(&currentW, &currentH);

    NSInteger selectedResolution = -1;
    for (NSUInteger i = 0; i < modes.count; i++) {
        CGSize size = modes[i].CGSizeValue;
        if ((int)llround(size.width) == currentW &&
            (int)llround(size.height) == currentH) {
            selectedResolution = (NSInteger)i;
            break;
        }
    }

    if (selectedResolution < 0 && modes.count > 0) {
        selectedResolution = (NSInteger)modes.count - 1;
    }

    self.resolutionControl.selectedSegmentIndex = selectedResolution;
    [self.resolutionControl addTarget:self
        action:@selector(onResolutionChanged:)
        forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.resolutionControl];

    self.resolutionDetailLabel =
        makeLabel(@"", 9.5, pale, UIFontWeightRegular);
    self.resolutionDetailLabel.textAlignment = NSTextAlignmentCenter;
    [stack addArrangedSubview:self.resolutionDetailLabel];
    [self refreshResolutionDetail];

    [stack addArrangedSubview:
        makeLabel(@"ANTI-ALIASING (MSAA)", 10.0, gold, UIFontWeightBold)];

    self.msaaControl =
        [[UISegmentedControl alloc] initWithItems:@[@"Off", @"2x", @"4x", @"8x"]];
    self.msaaControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];

    [self.msaaControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];

    [self.msaaControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];

    static const int msaaValues[] = { 0, 2, 4, 8 };
    int currentMSAA = c4_msaa_setting();
    NSInteger selectedMSAA = 0;

    for (NSInteger i = 0; i < 4; i++) {
        BOOL supported = c4_msaa_supported(msaaValues[i]);
        [self.msaaControl setEnabled:supported forSegmentAtIndex:i];

        if (currentMSAA == msaaValues[i]) selectedMSAA = i;
    }

    self.msaaControl.selectedSegmentIndex = selectedMSAA;
    [self.msaaControl addTarget:self
        action:@selector(onMSAAChanged:)
        forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.msaaControl];

    self.msaaDetailLabel =
        makeLabel(@"", 9.5, pale, UIFontWeightRegular);
    self.msaaDetailLabel.textAlignment = NSTextAlignmentCenter;
    self.msaaDetailLabel.text =
        currentMSAA == 0 ? @"Multisampling disabled" :
        [NSString stringWithFormat:@"%dx multisampling", currentMSAA];
    [stack addArrangedSubview:self.msaaDetailLabel];

    [stack addArrangedSubview:
        makeLabel(@"FRAME LIMIT (FPS)", 10.0, gold, UIFontWeightBold)];

    self.fpsControl =
        [[UISegmentedControl alloc] initWithItems:@[@"30", @"40", @"60"]];
    self.fpsControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];
    [self.fpsControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];
    [self.fpsControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];

    int fpsVal = c4_fps_cap_setting();
    self.fpsControl.selectedSegmentIndex = (fpsVal == 30) ? 0 : (fpsVal == 40) ? 1 : 2;
    [self.fpsControl addTarget:self
        action:@selector(onFPSChanged:)
        forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.fpsControl];

    self.fpsDetailLabel = makeLabel(
        fpsVal == 30 ? @"Locked 30 FPS (coolest)" :
        [NSString stringWithFormat:@"%d FPS cap (idle 30 FPS)", fpsVal],
        9.5, pale, UIFontWeightRegular);
    self.fpsDetailLabel.textAlignment = NSTextAlignmentCenter;
    [stack addArrangedSubview:self.fpsDetailLabel];

    [stack addArrangedSubview:
        makeLabel(@"UPSCALER", 10.0, gold, UIFontWeightBold)];

    self.upscalerControl =
        [[UISegmentedControl alloc] initWithItems:@[@"Off", @"CAS 2x", @"MFX 1.5x", @"MFX 2x"]];
    self.upscalerControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];
    [self.upscalerControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName: [UIFont systemFontOfSize:round(9.0 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];
    [self.upscalerControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName: [UIFont systemFontOfSize:round(9.0 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];

    int upVal = c4_upscaler_setting();
    self.upscalerControl.selectedSegmentIndex = upVal;
    [self.upscalerControl addTarget:self action:@selector(onUpscalerChanged:)
                   forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.upscalerControl];

    static NSString *const upDesc[] = {
        @"1:1 hardware scale (0 ms GPU)",
        @"1-pass CAS sharpening to 2x",
        @"MetalFX spatial to 1.5x (60 FPS)",
        @"MetalFX spatial to 2x Retina"
    };
    self.upscalerDetailLabel = makeLabel(upDesc[upVal], 9.0, pale, UIFontWeightRegular);
    self.upscalerDetailLabel.textAlignment = NSTextAlignmentCenter;
    [stack addArrangedSubview:self.upscalerDetailLabel];

    [stack addArrangedSubview:
        makeLabel(@"SHADOW MAP", 10.0, gold, UIFontWeightBold)];

    self.shadowMapControl =
        [[UISegmentedControl alloc] initWithItems:@[@"512px", @"1024px"]];
    self.shadowMapControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];
    [self.shadowMapControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName: [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];
    [self.shadowMapControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName: [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];
    self.shadowMapControl.selectedSegmentIndex = (c4_shadow_map_setting() == 1024) ? 1 : 0;
    [self.shadowMapControl addTarget:self action:@selector(onShadowMapChanged:)
                    forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.shadowMapControl];

    [stack addArrangedSubview:
        makeLabel(@"DEBUG LOG", 10.0, gold, UIFontWeightBold)];

    self.debugLogControl =
        [[UISegmentedControl alloc] initWithItems:@[@"Off", @"On"]];
    self.debugLogControl.selectedSegmentTintColor =
        [UIColor colorWithRed:0.43 green:0.29 blue:0.12 alpha:1.0];
    [self.debugLogControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: pale,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightSemibold]
    } forState:UIControlStateNormal];
    [self.debugLogControl setTitleTextAttributes:@{
        NSForegroundColorAttributeName: UIColor.whiteColor,
        NSFontAttributeName:
            [UIFont systemFontOfSize:round(10.0 * s) weight:UIFontWeightBold]
    } forState:UIControlStateSelected];

    self.debugLogControl.selectedSegmentIndex = c4_debug_log_setting() ? 1 : 0;
    [self.debugLogControl addTarget:self
        action:@selector(onDebugLogChanged:)
        forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:self.debugLogControl];

    return box;
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

- (void)viewDidLoad {
    [super viewDidLoad];
    gActiveLauncher = self;
    self.view.backgroundColor = [UIColor blackColor];

    CGFloat screenW = MAX(self.view.bounds.size.width, self.view.bounds.size.height);
    CGFloat s = MIN(MAX(screenW / 1180.0, 0.85), 1.30);
    self.uiScale = s;

    [self loadSlides];
    self.bgViewA = [[UIImageView alloc] initWithFrame:self.view.bounds];
    self.bgViewA.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.bgViewA.contentMode = UIViewContentModeScaleAspectFill;
    self.bgViewA.clipsToBounds = YES;

    self.bgViewB = [[UIImageView alloc] initWithFrame:self.view.bounds];
    self.bgViewB.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.bgViewB.contentMode = UIViewContentModeScaleAspectFill;
    self.bgViewB.clipsToBounds = YES;
    self.bgViewB.alpha = 0.0;

    if (self.slides.count > 0) self.bgViewA.image = self.slides[0];
    [self.view addSubview:self.bgViewA];
    [self.view addSubview:self.bgViewB];

    UIView *scrim = [[UIView alloc] initWithFrame:self.view.bounds];
    scrim.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    scrim.backgroundColor = [UIColor colorWithRed:0.06 green:0.04 blue:0.02 alpha:0.42];
    [self.view addSubview:scrim];

    UILabel *titleLbl = [[UILabel alloc] init];
    titleLbl.translatesAutoresizingMaskIntoConstraints = NO;
    titleLbl.text = @"CAESAR IV iPadOS";
    titleLbl.textAlignment = NSTextAlignmentCenter;
    titleLbl.font = [self romanFontOfSize:round(44.0 * s) bold:YES];
    titleLbl.textColor = [UIColor colorWithRed:0.96 green:0.80 blue:0.38 alpha:1.0];
    titleLbl.layer.shadowColor = [UIColor blackColor].CGColor;
    titleLbl.layer.shadowOffset = CGSizeMake(0, 3);
    titleLbl.layer.shadowOpacity = 0.95;
    titleLbl.layer.shadowRadius = 5.0;
    [self.view addSubview:titleLbl];

    UILabel *subLbl = [[UILabel alloc] init];
    subLbl.translatesAutoresizingMaskIntoConstraints = NO;
    subLbl.text = @"STATIC RECOMPILATION  •  NATIVE METAL";
    subLbl.textAlignment = NSTextAlignmentCenter;
    subLbl.font = [UIFont systemFontOfSize:round(12.0 * s) weight:UIFontWeightBold];
    subLbl.textColor = [UIColor colorWithRed:0.93 green:0.85 blue:0.65 alpha:0.95];
    [self.view addSubview:subLbl];

    UIStackView *leftColumn = [[UIStackView alloc] init];
    leftColumn.translatesAutoresizingMaskIntoConstraints = NO;
    leftColumn.axis = UILayoutConstraintAxisVertical;
    leftColumn.spacing = round(12.0 * s);
    leftColumn.alignment = UIStackViewAlignmentFill;
    [self.view addSubview:leftColumn];

    UIView *topBox = [[UIView alloc] init];
    topBox.backgroundColor = [UIColor colorWithRed:0.12 green:0.08 blue:0.05 alpha:0.88];
    topBox.layer.cornerRadius = 12.0 * s;
    topBox.layer.borderWidth = 2.0;
    topBox.layer.borderColor = [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.92].CGColor;

    UIStackView *topStack = [[UIStackView alloc] init];
    topStack.translatesAutoresizingMaskIntoConstraints = NO;
    topStack.axis = UILayoutConstraintAxisVertical;
    topStack.spacing = round(9.0 * s);
    [topBox addSubview:topStack];

    CGFloat pad = round(13.0 * s);
    [NSLayoutConstraint activateConstraints:@[
        [topStack.topAnchor constraintEqualToAnchor:topBox.topAnchor constant:pad],
        [topStack.bottomAnchor constraintEqualToAnchor:topBox.bottomAnchor constant:-pad],
        [topStack.leadingAnchor constraintEqualToAnchor:topBox.leadingAnchor constant:pad],
        [topStack.trailingAnchor constraintEqualToAnchor:topBox.trailingAnchor constant:-pad]
    ]];

    self.pickBtn = [self makeRomanButtonWithTitle:@"SELECT GOG .EXE" primary:NO];
    [self.pickBtn addTarget:self action:@selector(onPickInstaller) forControlEvents:UIControlEventTouchUpInside];

    self.installBtn = [self makeRomanButtonWithTitle:@"INSTALL" primary:NO];
    self.installBtn.enabled = NO;
    [self.installBtn addTarget:self action:@selector(onInstallPressed) forControlEvents:UIControlEventTouchUpInside];

    self.playBtn = [self makeRomanButtonWithTitle:@"PLAY" primary:YES];
    [self.playBtn addTarget:self action:@selector(onPlayPressed) forControlEvents:UIControlEventTouchUpInside];

    self.progressBar = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    self.progressBar.progressTintColor = [UIColor colorWithRed:0.88 green:0.68 blue:0.24 alpha:1.0];
    self.progressBar.trackTintColor = [UIColor colorWithWhite:0.22 alpha:0.8];
    self.progressBar.hidden = YES;

    self.progressText = [[UILabel alloc] init];
    self.progressText.font = [UIFont monospacedDigitSystemFontOfSize:round(10.0 * s) weight:UIFontWeightSemibold];
    self.progressText.textColor = [UIColor colorWithRed:0.95 green:0.86 blue:0.62 alpha:1.0];
    self.progressText.textAlignment = NSTextAlignmentCenter;
    self.progressText.numberOfLines = 2;
    self.progressText.hidden = YES;

    [topStack addArrangedSubview:self.pickBtn];
    [topStack addArrangedSubview:self.installBtn];
    [topStack addArrangedSubview:self.playBtn];
    [topStack addArrangedSubview:self.progressBar];
    [topStack addArrangedSubview:self.progressText];

    UIView *bottomBox = [[UIView alloc] init];
    bottomBox.backgroundColor = [UIColor colorWithRed:0.12 green:0.08 blue:0.05 alpha:0.86];
    bottomBox.layer.cornerRadius = 12.0 * s;
    bottomBox.layer.borderWidth = 2.0;
    bottomBox.layer.borderColor = [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.85].CGColor;

    UIStackView *bottomStack = [[UIStackView alloc] init];
    bottomStack.translatesAutoresizingMaskIntoConstraints = NO;
    bottomStack.axis = UILayoutConstraintAxisVertical;
    bottomStack.spacing = round(7.0 * s);
    [bottomBox addSubview:bottomStack];

    [NSLayoutConstraint activateConstraints:@[
        [bottomStack.topAnchor constraintEqualToAnchor:bottomBox.topAnchor constant:pad],
        [bottomStack.bottomAnchor constraintEqualToAnchor:bottomBox.bottomAnchor constant:-pad],
        [bottomStack.leadingAnchor constraintEqualToAnchor:bottomBox.leadingAnchor constant:pad],
        [bottomStack.trailingAnchor constraintEqualToAnchor:bottomBox.trailingAnchor constant:-pad]
    ]];

    self.statusBadge = [[UILabel alloc] init];
    self.statusBadge.textAlignment = NSTextAlignmentCenter;
    self.statusBadge.font = [UIFont systemFontOfSize:round(10.5 * s) weight:UIFontWeightBold];
    self.statusBadge.layer.cornerRadius = 7.0 * s;
    self.statusBadge.layer.masksToBounds = YES;
    [self.statusBadge.heightAnchor constraintEqualToConstant:round(26.0 * s)].active = YES;
    [bottomStack addArrangedSubview:self.statusBadge];

    self.fileLabel = [[UILabel alloc] init];
    self.fileLabel.text = @"No GOG installer selected";
    self.fileLabel.font = [UIFont systemFontOfSize:round(10.5 * s) weight:UIFontWeightMedium];
    self.fileLabel.textColor = [UIColor colorWithRed:0.90 green:0.85 blue:0.74 alpha:0.9];
    self.fileLabel.numberOfLines = 1;
    self.fileLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [bottomStack addArrangedSubview:self.fileLabel];

    [leftColumn addArrangedSubview:topBox];
    [leftColumn addArrangedSubview:bottomBox];

    UIView *controlsBox = [[UIView alloc] init];
    controlsBox.translatesAutoresizingMaskIntoConstraints = NO;
    controlsBox.backgroundColor = [UIColor colorWithRed:0.11 green:0.07 blue:0.04 alpha:0.94];
    controlsBox.layer.cornerRadius = 11.0 * s;
    controlsBox.layer.borderWidth = 1.6;
    controlsBox.layer.borderColor = [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.90].CGColor;
    controlsBox.layer.shadowColor = UIColor.blackColor.CGColor;
    controlsBox.layer.shadowOpacity = 0.45;
    controlsBox.layer.shadowRadius = 10.0;
    controlsBox.layer.shadowOffset = CGSizeMake(0, 4);
    [self.view addSubview:controlsBox];

    UIStackView *controlsBoxStack = [[UIStackView alloc] init];
    controlsBoxStack.translatesAutoresizingMaskIntoConstraints = NO;
    controlsBoxStack.axis = UILayoutConstraintAxisVertical;
    controlsBoxStack.spacing = round(8.0 * s);
    controlsBoxStack.alignment = UIStackViewAlignmentFill;
    [controlsBox addSubview:controlsBoxStack];

    [NSLayoutConstraint activateConstraints:@[
        [controlsBoxStack.topAnchor constraintEqualToAnchor:controlsBox.topAnchor constant:round(6.0 * s)],
        [controlsBoxStack.bottomAnchor constraintEqualToAnchor:controlsBox.bottomAnchor constant:round(-6.0 * s)],
        [controlsBoxStack.leadingAnchor constraintEqualToAnchor:controlsBox.leadingAnchor constant:round(10.0 * s)],
        [controlsBoxStack.trailingAnchor constraintEqualToAnchor:controlsBox.trailingAnchor constant:round(-10.0 * s)],
    ]];

    self.controlsToggleBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.controlsToggleBtn setTitle:@"TOUCH & PENCIL CONTROLS  ▾" forState:UIControlStateNormal];
    [self.controlsToggleBtn setTitleColor:[UIColor colorWithRed:0.96 green:0.80 blue:0.38 alpha:1.0] forState:UIControlStateNormal];
    self.controlsToggleBtn.titleLabel.font = [self romanFontOfSize:round(11.5 * s) bold:YES];
    self.controlsToggleBtn.backgroundColor = [UIColor colorWithRed:0.24 green:0.16 blue:0.08 alpha:0.92];
    self.controlsToggleBtn.layer.cornerRadius = 7.0 * s;
    self.controlsToggleBtn.layer.borderWidth = 1.2;
    self.controlsToggleBtn.layer.borderColor = [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.85].CGColor;
    self.controlsToggleBtn.contentEdgeInsets = UIEdgeInsetsMake(0, round(16.0 * s), 0, round(16.0 * s));
    [self.controlsToggleBtn.heightAnchor constraintEqualToConstant:round(28.0 * s)].active = YES;
    [self.controlsToggleBtn addTarget:self action:@selector(onToggleControlsRollout) forControlEvents:UIControlEventTouchUpInside];
    [controlsBoxStack addArrangedSubview:self.controlsToggleBtn];

    self.controlsListStack = [[UIStackView alloc] init];
    self.controlsListStack.axis = UILayoutConstraintAxisVertical;
    self.controlsListStack.spacing = round(6.0 * s);
    self.controlsListStack.hidden = YES;
    self.controlsListStack.alpha = 0.0;
    [controlsBoxStack addArrangedSubview:self.controlsListStack];

    UIStackView *cols = [[UIStackView alloc] init];
    cols.axis = UILayoutConstraintAxisHorizontal;
    cols.spacing = round(14.0 * s);
    cols.alignment = UIStackViewAlignmentFill;
    [self.controlsListStack addArrangedSubview:cols];

    UIStackView *touchCol = [[UIStackView alloc] init];
    touchCol.axis = UILayoutConstraintAxisVertical;
    touchCol.spacing = round(5.0 * s);
    [touchCol.widthAnchor constraintEqualToConstant:round(312.0 * s)].active = YES;

    UIView *vSep = [[UIView alloc] init];
    vSep.backgroundColor = [UIColor colorWithRed:0.68 green:0.52 blue:0.24 alpha:0.55];
    [vSep.widthAnchor constraintEqualToConstant:1.0].active = YES;

    UIStackView *pencilCol = [[UIStackView alloc] init];
    pencilCol.axis = UILayoutConstraintAxisVertical;
    pencilCol.spacing = round(5.0 * s);
    [pencilCol.widthAnchor constraintEqualToConstant:round(318.0 * s)].active = YES;

    void (^addSection)(UIStackView *, NSString *, NSArray *, CGFloat) = ^(UIStackView *col, NSString *heading, NSArray *items, CGFloat keyW) {
        UILabel *hdr = [[UILabel alloc] init];
        hdr.text = heading;
        hdr.font = [self romanFontOfSize:round(11.0 * s) bold:YES];
        hdr.textColor = [UIColor colorWithRed:0.98 green:0.84 blue:0.46 alpha:1.0];
        [col addArrangedSubview:hdr];

        UIView *line = [[UIView alloc] init];
        line.backgroundColor = [UIColor colorWithRed:0.68 green:0.52 blue:0.24 alpha:0.45];
        [line.heightAnchor constraintEqualToConstant:1.0].active = YES;
        [col addArrangedSubview:line];

        for (NSDictionary *item in items) {
            UIStackView *row = [[UIStackView alloc] init];
            row.axis = UILayoutConstraintAxisHorizontal;
            row.spacing = round(6.0 * s);
            row.alignment = UIStackViewAlignmentTop;

            UILabel *k = [[UILabel alloc] init];
            k.text = item[@"key"];
            k.font = [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightBold];
            k.textColor = [UIColor colorWithRed:0.98 green:0.84 blue:0.46 alpha:1.0];
            [k.widthAnchor constraintEqualToConstant:keyW].active = YES;

            UILabel *d = [[UILabel alloc] init];
            d.text = item[@"desc"];
            d.font = [UIFont systemFontOfSize:round(9.5 * s) weight:UIFontWeightRegular];
            d.textColor = [UIColor colorWithRed:0.88 green:0.84 blue:0.76 alpha:0.95];
            d.numberOfLines = 2;

            [row addArrangedSubview:k];
            [row addArrangedSubview:d];
            [col addArrangedSubview:row];
        }
    };

    NSArray *touchControls = @[
        @{@"key": @"1 FINGER TAP",           @"desc": @"Select / Interact"},
        @{@"key": @"1 FINGER HOLD + MOVE",   @"desc": @"Position Building Preview"},
        @{@"key": @"RELEASE 1ST FINGER",     @"desc": @"Confirm Building Placement"},
        @{@"key": @"2ND FINGER TAP",         @"desc": @"Rotate Building"},
        @{@"key": @"2ND FINGER HOLD",        @"desc": @"Cancel Build (500 ms)"},
        @{@"key": @"3RD FINGER TOUCH",       @"desc": @"Cancel Build Immediately"},
        @{@"key": @"2 FINGER DRAG",          @"desc": @"Pan Camera"},
        @{@"key": @"2 FINGER PINCH",         @"desc": @"Zoom Camera"},
        @{@"key": @"2 FINGER HOLD + 1 DRAG", @"desc": @"Rotate / Tilt Camera"}
    ];

    NSArray *pencilControls = @[
        @{@"key": @"AUTO-DETECT",         @"desc": @"Tap Screen to Enable Pencil Mode"},
        @{@"key": @"PENCIL TAP",          @"desc": @"Select / Confirm Parked Building"},
        @{@"key": @"PENCIL DRAG (MAP)",   @"desc": @"Pan Camera (1-Handed)"},
        @{@"key": @"PENCIL DRAG (BUILD)", @"desc": @"Park Preview / Drag Road"},
        @{@"key": @"PENCIL HOLD (0.65s)", @"desc": @"Right-Click (Outside Build)"},
        @{@"key": @"PENCIL HOLD (1.1s)",  @"desc": @"Cancel Active Build"},
        @{@"key": @"BARREL DOUBLE-TAP",   @"desc": @"Rotate Building (R) / Cancel"},
        @{@"key": @"LEFT TOOLBAR",        @"desc": @"✓  ✕  R  +/−  ↺/↻  ❚❚"},
        @{@"key": @"HOLD ▴/▾ (0.6s)",     @"desc": @"Disable Pencil Mode"}
    ];

    addSection(touchCol, @"TOUCH CONTROLS", touchControls, round(140.0 * s));
    addSection(pencilCol, @"APPLE PENCIL", pencilControls, round(134.0 * s));

    [cols addArrangedSubview:touchCol];
    [cols addArrangedSubview:vSep];
    [cols addArrangedSubview:pencilCol];

    UIView *graphicsPanel = [self makeGraphicsPanel];
    self.settingsDrawer = graphicsPanel;
    [self.view addSubview:graphicsPanel];

    CGFloat drawerW = round(340.0 * s);
    self.settingsDrawerTrailing =
        [graphicsPanel.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor
                                                     constant:drawerW];

    UIButton *settingsTab = [UIButton buttonWithType:UIButtonTypeSystem];
    settingsTab.translatesAutoresizingMaskIntoConstraints = NO;
    [settingsTab setTitle:@"SETTINGS" forState:UIControlStateNormal];
    [settingsTab setTitleColor:[UIColor colorWithRed:0.96 green:0.80 blue:0.38 alpha:1.0] forState:UIControlStateNormal];
    settingsTab.titleLabel.font = [self romanFontOfSize:round(12.0 * s) bold:YES];
    settingsTab.backgroundColor = [UIColor colorWithRed:0.14 green:0.09 blue:0.05 alpha:0.92];
    settingsTab.layer.cornerRadius = 9.0 * s;
    settingsTab.layer.borderWidth = 1.6;
    settingsTab.layer.borderColor = [UIColor colorWithRed:0.84 green:0.66 blue:0.28 alpha:0.92].CGColor;
    settingsTab.transform = CGAffineTransformMakeRotation(-M_PI_2);
    [settingsTab addTarget:self action:@selector(onToggleSettingsDrawer) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:settingsTab];

    [NSLayoutConstraint activateConstraints:@[
        [titleLbl.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:round(12.0 * s)],
        [titleLbl.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [subLbl.topAnchor constraintEqualToAnchor:titleLbl.bottomAnchor constant:round(3.0 * s)],
        [subLbl.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [controlsBox.topAnchor constraintEqualToAnchor:subLbl.bottomAnchor constant:round(8.0 * s)],
        [controlsBox.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [leftColumn.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor constant:round(20.0 * s)],
        [leftColumn.centerYAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.centerYAnchor constant:round(28.0 * s)],
        [leftColumn.widthAnchor constraintEqualToConstant:round(355.0 * s)],
        self.settingsDrawerTrailing,
        [graphicsPanel.centerYAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.centerYAnchor constant:round(22.0 * s)],
        [graphicsPanel.widthAnchor constraintEqualToConstant:drawerW],
        [settingsTab.widthAnchor constraintEqualToConstant:round(126.0 * s)],
        [settingsTab.heightAnchor constraintEqualToConstant:round(34.0 * s)],
        [settingsTab.centerYAnchor constraintEqualToAnchor:graphicsPanel.centerYAnchor],
        [settingsTab.centerXAnchor constraintEqualToAnchor:graphicsPanel.leadingAnchor constant:round(-18.0 * s)]
    ]];

    [self refreshGameDetection];
    if (self.slides.count > 1) {
        self.slideTimer = [NSTimer scheduledTimerWithTimeInterval:5.5 target:self selector:@selector(advanceSlide) userInfo:nil repeats:YES];
    }
}

- (void)advanceSlide {
    if (self.slides.count < 2) return;
    self.slideIndex = (self.slideIndex + 1) % self.slides.count;
    self.bgViewB.image = self.slides[self.slideIndex];
    [UIView animateWithDuration:1.4 animations:^{
        self.bgViewB.alpha = 1.0;
    } completion:^(BOOL finished) {
        self.bgViewA.image = self.bgViewB.image;
        self.bgViewB.alpha = 0.0;
    }];
}

- (BOOL)hasValidGameFiles {
    normalize_game_folder(self.gameDir);
    NSString *dataPath = [self.gameDir stringByAppendingPathComponent:@"Data"];
    return [[NSFileManager defaultManager] fileExistsAtPath:dataPath];
}

- (void)refreshGameDetection {
    if ([self hasValidGameFiles]) {
        self.statusBadge.text = @"✓  GAME DATA DETECTED — READY";
        self.statusBadge.backgroundColor = [UIColor colorWithRed:0.13 green:0.34 blue:0.13 alpha:0.88];
        self.statusBadge.textColor = [UIColor colorWithRed:0.68 green:0.96 blue:0.64 alpha:1.0];
        self.playBtn.enabled = YES;
        self.playBtn.alpha = 1.0;
    } else {
        self.statusBadge.text = @"!  NO GAME FILES — SELECT GOG .EXE";
        self.statusBadge.backgroundColor = [UIColor colorWithRed:0.38 green:0.18 blue:0.08 alpha:0.88];
        self.statusBadge.textColor = [UIColor colorWithRed:1.0 green:0.82 blue:0.55 alpha:1.0];
        self.playBtn.enabled = NO;
        self.playBtn.alpha = 0.45;
    }
}

- (void)onPickInstaller {
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeItem] asCopy:YES];
    picker.delegate = self;
    picker.allowsMultipleSelection = NO;
    picker.modalPresentationStyle = UIModalPresentationFormSheet;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    NSURL *url = urls.firstObject;
    if (!url) return;
    self.pickedInstallerURL = url;
    self.fileLabel.text = [NSString stringWithFormat:@"Selected: %@", url.lastPathComponent];
    self.installBtn.enabled = YES;
    self.installBtn.alpha = 1.0;
}

- (void)onInstallPressed {
    if (!self.pickedInstallerURL || self.isInstalling) return;
    self.isInstalling = YES;
    self.pickBtn.enabled = NO;
    self.installBtn.enabled = NO;
    self.playBtn.enabled = NO;
    self.progressBar.hidden = NO;
    self.progressText.hidden = NO;
    self.progressBar.progress = 0.0;
    self.progressText.text = @"Starting GOG extraction...";

    NSURL *url = self.pickedInstallerURL;
    NSString *destDir = self.gameDir;

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char err[512] = {0};
        bool ok = inno_unpack(url.path.UTF8String, destDir.UTF8String, C4InnoProgressCallback, err, sizeof(err));
        [[NSFileManager defaultManager] removeItemAtURL:url error:nil];

        NSString *errMsg = ok ? nil : [NSString stringWithUTF8String:err];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.isInstalling = NO;
            self.pickBtn.enabled = YES;
            self.installBtn.enabled = NO;
            self.pickedInstallerURL = nil;
            if (ok) {
                self.progressBar.progress = 1.0;
                self.progressText.text = @"Installation complete!";
                [self refreshGameDetection];
            } else {
                self.progressText.text = [NSString stringWithFormat:@"Error: %@", errMsg ?: @"Failed"];
                [self refreshGameDetection];
            }
        });
    });
}

- (void)onPlayPressed {
    [self.slideTimer invalidate];
    self.slideTimer = nil;
    if (self.onPlay) {
        void (^cb)(void) = self.onPlay;
        self.onPlay = nil;
        cb();
    }
}
@end

void ios_show_launcher(UIWindow *win, NSString *gameDir, void (^onPlay)(void)) {
    C4LauncherVC *vc = [[C4LauncherVC alloc] init];
    vc.gameDir = gameDir;
    vc.onPlay = onPlay;
    win.rootViewController = vc;
    [win makeKeyAndVisible];
}
