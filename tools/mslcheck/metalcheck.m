// Compile every .metal file in a folder with the system Metal compiler; optionally check entry points.
#import <Metal/Metal.h>
int main(int c, char **v) { @autoreleasepool {
  id<MTLDevice> d = MTLCreateSystemDefaultDevice(); NSString *dir = @(v[1]); int ok = 0, bad = 0;
  MTLCompileOptions *o = [MTLCompileOptions new]; o.languageVersion = MTLLanguageVersion2_4; o.preserveInvariance = YES; o.mathMode = MTLMathModeFast;
  for (NSString *f in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:nil]) { if (![f hasSuffix:@".metal"]) continue; @autoreleasepool {
    NSString *s = [NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:f] encoding:NSUTF8StringEncoding error:nil]; NSError *e = nil;
    id<MTLLibrary> l = [d newLibraryWithSource:s options:o error:&e];
    if (l && l.functionNames.count) ok++; else { bad++; printf("FAIL %s %s\n", f.UTF8String, [e.localizedDescription substringToIndex:MIN(300, e.localizedDescription.length)].UTF8String); } } }
  printf("%s: %d compiled by Metal, %d failed\n", d.name.UTF8String, ok, bad); } }
