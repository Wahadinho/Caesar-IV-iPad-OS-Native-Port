// The icons: icon <folder.iconset> [picture]. Caesar IV.app's is a square of a picture in the player's own game; build.sh compiles and runs this.
// Without a picture it draws a temple of our own, for the installer, which must not hold anything of the game. iconutil makes the .icns.
#import <AppKit/AppKit.h>
static NSColor *rgb(double r, double g, double b) { return [NSColor colorWithCalibratedRed:r green:g blue:b alpha:1]; }
static void temple(void) {      // in the template's 1024 units, from the bottom left
    [[[NSGradient alloc] initWithStartingColor:rgb(0.93, 0.75, 0.48) endingColor:rgb(0.36, 0.50, 0.62)] drawInRect:NSMakeRect(100, 100, 824, 824) angle:90];
    [rgb(0.42, 0.45, 0.30) set]; NSBezierPath *hill = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(-150, -260, 1324, 560)]; [hill fill];
    NSColor *light = rgb(0.97, 0.93, 0.82), *shade = rgb(0.78, 0.69, 0.53), *dark = rgb(0.36, 0.24, 0.17);
    [dark set]; NSRectFill(NSMakeRect(262, 330, 500, 290));
    for (int i = 0; i < 3; i++) { [i % 2 ? shade : light set]; NSRectFill(NSMakeRect(200 + 22 * i, 222 + 36 * i, 624 - 44 * i, 36)); }      // steps
    for (int i = 0; i < 6; i++) {      // columns, lit from the left
        double x = 262 + 88.8 * i; [light set]; NSRectFill(NSMakeRect(x - 6, 330, 68, 18)); NSRectFill(NSMakeRect(x - 8, 596, 72, 26));
        [[[NSGradient alloc] initWithStartingColor:light endingColor:shade] drawInRect:NSMakeRect(x, 348, 56, 248) angle:0];
    }
    [shade set]; NSRectFill(NSMakeRect(232, 622, 560, 20)); [light set]; NSRectFill(NSMakeRect(232, 642, 560, 44));
    for (int i = 0; i < 2; i++) {      // the roof, then the field in it
        double in = i ? 70 : 0; NSBezierPath *p = [NSBezierPath new]; [p moveToPoint:NSMakePoint(206 + in * 1.9, 686 + in * 0.35)]; [p lineToPoint:NSMakePoint(818 - in * 1.9, 686 + in * 0.35)]; [p lineToPoint:NSMakePoint(512, 836 - in * 0.55)]; [p closePath]; [i ? rgb(0.62, 0.25, 0.17) : light set]; [p fill];
    }
}
static NSBitmapImageRep *draw_icon(NSBitmapImageRep *art, int size) {      // in the Mac's icon shape, with a thin gold edge
    NSRect part = NSMakeRect(128, art.pixelsHigh - 80 - 500, 500, 500);      // of the game's splash_1_1.tga
    NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:size pixelsHigh:size bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    NSGraphicsContext *was = NSGraphicsContext.currentContext, *g = [NSGraphicsContext graphicsContextWithBitmapImageRep:r]; g.imageInterpolation = NSImageInterpolationHigh; NSGraphicsContext.currentContext = g;
    NSAffineTransform *t = [NSAffineTransform transform]; [t scaleBy:size / 1024.0]; [t concat];
    NSRect box = NSMakeRect(100, 100, 824, 824); NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:box xRadius:185 yRadius:185];      // Apple's template
    [NSGraphicsContext saveGraphicsState]; NSShadow *sh = [NSShadow new]; sh.shadowColor = [NSColor colorWithWhite:0 alpha:0.35]; sh.shadowBlurRadius = 20 * size / 1024.0; sh.shadowOffset = NSMakeSize(0, -10 * size / 1024.0); [sh set]; [NSColor.blackColor set]; [shape fill]; [NSGraphicsContext restoreGraphicsState];
    [NSGraphicsContext saveGraphicsState]; [shape addClip];
    if (art) [art drawInRect:box fromRect:part operation:NSCompositingOperationCopy fraction:1 respectFlipped:NO hints:nil]; else temple();
    shape.lineWidth = 36; [rgb(0.78, 0.62, 0.30) set]; [shape stroke]; shape.lineWidth = 8; [rgb(0.35, 0.24, 0.08) set]; [shape stroke];
    [NSGraphicsContext restoreGraphicsState]; NSGraphicsContext.currentContext = was; return r;
}
#ifndef ICON_ONLY      // the installer draws with the above
int main(int argc, char **argv) { @autoreleasepool {
    if (argc < 2) return 2;
    NSBitmapImageRep *art = nil; if (argc > 2 && !(art = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[2])]])) return 1;
    NSString *to = @(argv[1]); [NSFileManager.defaultManager createDirectoryAtPath:to withIntermediateDirectories:YES attributes:nil error:nil];
    for (int size = 128; size <= 1024; size *= 2) {      // macOS makes the smaller ones from these
        NSData *png = [draw_icon(art, size) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (size <= 512) [png writeToFile:[to stringByAppendingPathComponent:[NSString stringWithFormat:@"icon_%dx%d.png", size, size]] atomically:YES];
        if (size >= 256) [png writeToFile:[to stringByAppendingPathComponent:[NSString stringWithFormat:@"icon_%dx%d@2x.png", size / 2, size / 2]] atomically:YES];
    }
} return 0; }
#endif
