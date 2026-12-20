// The app's icon, from the player's own game: icon <picture> <x> <y> <side> <folder.iconset>, a square of the picture counted from its top left,
// in the Mac's icon shape with a thin gold edge. build.sh compiles and runs it, then iconutil makes the .icns.
#import <AppKit/AppKit.h>
int main(int argc, char **argv) { @autoreleasepool {
    if (argc < 6) return 2;
    NSBitmapImageRep *art = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[1])]]; if (!art) return 1;
    double x = atof(argv[2]), y = atof(argv[3]), side = atof(argv[4]); NSString *to = @(argv[5]); [NSFileManager.defaultManager createDirectoryAtPath:to withIntermediateDirectories:YES attributes:nil error:nil];
    for (int size = 128; size <= 1024; size *= 2) {      // macOS makes the smaller ones from these
        NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:size pixelsHigh:size bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        NSGraphicsContext *g = [NSGraphicsContext graphicsContextWithBitmapImageRep:r]; g.imageInterpolation = NSImageInterpolationHigh; NSGraphicsContext.currentContext = g;
        double k = size / 1024.0; NSRect box = NSMakeRect(100 * k, 100 * k, 824 * k, 824 * k);      // the shape's place and size in Apple's 1024-pixel template
        NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:box xRadius:185 * k yRadius:185 * k];
        [NSGraphicsContext saveGraphicsState]; NSShadow *sh = [NSShadow new]; sh.shadowColor = [NSColor colorWithWhite:0 alpha:0.35]; sh.shadowBlurRadius = 20 * k; sh.shadowOffset = NSMakeSize(0, -10 * k); [sh set]; [NSColor.blackColor set]; [shape fill]; [NSGraphicsContext restoreGraphicsState];
        [NSGraphicsContext saveGraphicsState]; [shape addClip];
        [art drawInRect:box fromRect:NSMakeRect(x, art.pixelsHigh - y - side, side, side) operation:NSCompositingOperationCopy fraction:1 respectFlipped:NO hints:nil];
        shape.lineWidth = 36 * k; [[NSColor colorWithCalibratedRed:0.78 green:0.62 blue:0.30 alpha:1] set]; [shape stroke]; shape.lineWidth = 8 * k; [[NSColor colorWithCalibratedRed:0.35 green:0.24 blue:0.08 alpha:1] set]; [shape stroke];
        [NSGraphicsContext restoreGraphicsState];
        NSData *png = [r representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (size <= 512) [png writeToFile:[to stringByAppendingPathComponent:[NSString stringWithFormat:@"icon_%dx%d.png", size, size]] atomically:YES];
        if (size >= 256) [png writeToFile:[to stringByAppendingPathComponent:[NSString stringWithFormat:@"icon_%dx%d@2x.png", size / 2, size / 2]] atomically:YES];
    }
} return 0; }
