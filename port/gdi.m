// GDI and Uniscribe as the game uses them: text measured and drawn with CoreText into bitmaps in guest memory.
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#include <math.h>
#include "port.h"
enum { O_FREE, O_DC, O_BMP, O_FONT, O_BRUSH };
typedef struct { int type, stock;
    struct { int w, h, bpp, pitch, topdown, own565; uint32_t bits; int owns; uint32_t pal[256]; int npal; } b;       // bits: guest address of the first row stored
    struct { CTFontRef ct; int em, asc, desc, height, aa; uint8_t log[92]; } f;                                      // log: LOGFONTW
    uint32_t color;
    struct { uint32_t bmp, font, brush, text, back; int opaque, align; } d;
} gobj;
enum { NOBJ = 4096, BASE_H = 0x0D000000 };
static gobj *O[NOBJ];
static gobj *G(uint32_t h, int type) { uint32_t i = (h - BASE_H) / 4; return h >= BASE_H && i < NOBJ && O[i] && (!type || O[i]->type == type) ? O[i] : NULL; }
static uint32_t mk(int type) { for (int i = 1; i < NOBJ; i++) if (!O[i]) { O[i] = calloc(1, sizeof(gobj)); O[i]->type = type; return BASE_H + 4 * (uint32_t)i; } hle_fatal("out of GDI objects"); return 0; }
static void destroy(uint32_t h) { gobj *o = G(h, 0); if (!o || o->stock) return; if (o->type == O_BMP && o->b.owns) hle_free(hle_ptr(o->b.bits)); if (o->f.ct) CFRelease(o->f.ct); free(o); O[(h - BASE_H) / 4] = NULL; }

// ---- fonts
static uint32_t mkfont(const uint8_t *log) {              // LOGFONTW
    uint32_t h = mk(O_FONT); gobj *o = G(h, O_FONT); memcpy(o->f.log, log, 92); int32_t ht = *(int32_t *)log, weight = *(int32_t *)(log + 16); int italic = log[20];
    unichar face[33]; memcpy(face, log + 28, 64); face[32] = 0; NSUInteger n = 0; while (face[n]) n++;
    @autoreleasepool {
        NSString *name = n ? [NSString stringWithCharacters:face length:n] : @"Arial"; static NSDictionary *sub; if (!sub) sub = @{ @"ms sans serif": @"Arial", @"palatino linotype": @"Palatino", @"ms shell dlg": @"Tahoma", @"system": @"Arial", @"helv": @"Arial", @"tms rmn": @"Times New Roman", @"courier": @"Courier New" };
        name = sub[name.lowercaseString] ?: name; CTFontSymbolicTraits tr = (weight >= 600 ? kCTFontTraitBold : 0) | (italic ? kCTFontTraitItalic : 0);
        CTFontDescriptorRef ds = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)@{ (id)kCTFontFamilyNameAttribute: name, (id)kCTFontTraitsAttribute: @{ (id)kCTFontSymbolicTrait: @(tr) } }); CTFontRef f = CTFontCreateWithFontDescriptor(ds, 100, NULL); CFRelease(ds);
        NSString *got = CFBridgingRelease(CTFontCopyFamilyName(f)); if ([got caseInsensitiveCompare:name] != NSOrderedSame) { CFRelease(f); f = CTFontCreateWithName((__bridge CFStringRef)name, 100, NULL); NSString *g2 = CFBridgingRelease(CTFontCopyFamilyName(f)); if ([g2 caseInsensitiveCompare:name] != NSOrderedSame) port_log("font \"%s\" is not on this Mac: using %s", name.UTF8String, g2.UTF8String); }
        double upm = CTFontGetUnitsPerEm(f), a = CTFontGetAscent(f) / 100, d = CTFontGetDescent(f) / 100; NSData *os2 = CFBridgingRelease(CTFontCopyTable(f, 'OS/2', 0));
        if (os2.length >= 78) { const uint8_t *p = os2.bytes; a = (p[74] << 8 | p[75]) / upm; d = (p[76] << 8 | p[77]) / upm; }       // the Windows ascent and descent
        double em = ht < 0 ? -ht : ht > 0 ? ht / (a + d) : 12; o->f.em = (int)lround(em); if (o->f.em < 1) o->f.em = 1; em = o->f.em;
        o->f.ct = CTFontCreateCopyWithAttributes(f, em, NULL, NULL); CFRelease(f); o->f.asc = (int)ceil(a * em - .01); o->f.desc = (int)ceil(d * em - .01); o->f.height = o->f.asc + o->f.desc; o->f.aa = log[26] != 3;
        if (port_trace("gdi")) port_log("font %08X: %s height %d weight %d -> em %d, %d + %d", h, name.UTF8String, ht, weight, o->f.em, o->f.asc, o->f.desc);
    }
    return h;
}
static void g_CreateFontIndirectW(void) { RET(mkfont(APTR(0)), 1); }
static void widen(const char *a, uint16_t *w, int n) { int i = 0; for (; i < n - 1 && a[i]; i++) w[i] = (uint8_t)a[i]; w[i] = 0; }
static void g_CreateFontIndirectA(void) { uint8_t l[92] = { 0 }; memcpy(l, APTR(0), 28); widen(ASTR(0) + 28, (uint16_t *)(l + 28), 32); RET(mkfont(l), 1); }
static int adv(gobj *f, CGGlyph g) { CGSize s; CTFontGetAdvancesForGlyphs(f->f.ct, kCTFontOrientationHorizontal, &g, &s, 1); return (int)lround(s.width); }
static CGGlyph glyph(gobj *f, uint16_t c) { CGGlyph g = 0; UniChar u = c; CTFontGetGlyphsForCharacters(f->f.ct, &u, &g, 1); return g; }
static uint32_t stock(int i) {
    static uint32_t s[20]; if (i < 0 || i > 19) return 0; if (s[i]) return s[i];
    if (i <= 5 || i == 18) { static const uint32_t C[] = { 0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0, 0xFFFFFFFF }; s[i] = mk(O_BRUSH); G(s[i], 0)->color = i == 18 ? 0xFFFFFF : C[i]; }
    else if (i >= 10 && i <= 17) { uint8_t l[92] = { 0 }; *(int32_t *)l = i == 17 ? -11 : -13; *(int32_t *)(l + 16) = 400; widen(i == 17 ? "Tahoma" : "Arial", (uint16_t *)(l + 28), 32); s[i] = mkfont(l); } else s[i] = mk(O_BRUSH);
    G(s[i], 0)->stock = 1; return s[i];
}
static gobj *font_of(gobj *d) { gobj *f = G(d->d.font, O_FONT); return f ? f : G(stock(13), O_FONT); }
static void g_GetStockObject(void) { RET(stock((int)A32(0)), 1); }

// ---- bitmaps
static uint32_t mkbmp(int w, int h, int bpp, int topdown, uint32_t bits) {
    uint32_t r = mk(O_BMP); gobj *o = G(r, O_BMP); o->b.w = w, o->b.h = h, o->b.bpp = bpp, o->b.pitch = (w * bpp + 31) / 32 * 4, o->b.topdown = topdown; if (!bits) bits = hle_va(hle_alloc((uint32_t)(o->b.pitch * h + 16))), o->b.owns = 1; o->b.bits = bits; return r;
}
uint32_t hle_gdi_dib_section(const uint8_t *i, uint32_t **bits) {       // BITMAPINFO
    int32_t w = *(int32_t *)(i + 4), h = *(int32_t *)(i + 8); int bpp = *(uint16_t *)(i + 14); uint32_t r = mkbmp(w, abs(h), bpp, h < 0, 0); gobj *o = G(r, O_BMP);
    uint32_t comp = *(uint32_t *)(i + 16), used = *(uint32_t *)(i + 32); const uint32_t *ext = (const uint32_t *)(i + *(uint32_t *)i); if (bpp == 16 && comp == 3 && ext[1] == 0x7E0) o->b.own565 = 1;
    if (bpp <= 8) { o->b.npal = (int)(used ? used : 1u << bpp); memcpy(o->b.pal, ext, 4u * (unsigned)o->b.npal); }
    *bits = hle_ptr(o->b.bits); return r;
}
static void g_CreateDIBSection(void) { uint32_t *b = NULL, r = hle_gdi_dib_section(APTR(1), &b); if (A32(3)) MEM32(A32(3)) = hle_va(b); if (port_trace("gdi")) port_log("DIB section from sub_%08X %d x %d x %d", g_cur_func, *(int *)(APTR(1) + 4), *(int *)(APTR(1) + 8), *(uint16_t *)(APTR(1) + 14)); RET(r, 6); }
static void g_CreateCompatibleBitmap(void) { RET(mkbmp((int)A32(1), (int)A32(2), 32, 1, 0), 3); }
static void g_CreateBitmap(void) { uint32_t r = mkbmp((int)A32(0), (int)A32(1), (int)A32(3), 1, 0); if (A32(4)) { gobj *o = G(r, O_BMP); int sp = ((o->b.w * o->b.bpp + 15) / 16) * 2; for (int y = 0; y < o->b.h; y++) memcpy(hle_ptr(o->b.bits + y * o->b.pitch), hle_ptr(A32(4) + y * sp), sp); } RET(r, 5); }
static uint8_t *row(gobj *b, int y) { return hle_ptr(b->b.bits + (uint32_t)((b->b.topdown ? y : b->b.h - 1 - y) * b->b.pitch)); }
static uint32_t getpx(gobj *b, int x, int y) {            // 0xRRGGBB
    uint8_t *p = row(b, y); switch (b->b.bpp) { case 32: return *(uint32_t *)(p + 4 * x) & 0xFFFFFF; case 24: return p[3 * x] | p[3 * x + 1] << 8 | p[3 * x + 2] << 16; case 8: return b->b.npal ? b->b.pal[p[x]] & 0xFFFFFF : p[x] * 0x10101u; case 1: return b->b.npal ? b->b.pal[p[x >> 3] >> (7 - (x & 7)) & 1] & 0xFFFFFF : p[x >> 3] >> (7 - (x & 7)) & 1 ? 0xFFFFFF : 0;
    case 16: { uint32_t v = *(uint16_t *)(p + 2 * x); return b->b.own565 ? (v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31 : (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31; } } return 0;
}
static void setpx(gobj *b, int x, int y, uint32_t c) {
    uint8_t *p = row(b, y), r = c >> 16, g = c >> 8, l = c; switch (b->b.bpp) { case 32: *(uint32_t *)(p + 4 * x) = c & 0xFFFFFF; break; case 24: p[3 * x] = l, p[3 * x + 1] = g, p[3 * x + 2] = r; break;
    case 16: *(uint16_t *)(p + 2 * x) = b->b.own565 ? (r >> 3) << 11 | (g >> 2) << 5 | l >> 3 : (r >> 3) << 10 | (g >> 3) << 5 | l >> 3; break;
    case 8: if (b->b.npal) { int best = 0, bd = 1 << 30; for (int i = 0; i < b->b.npal; i++) { int dr = (int)(b->b.pal[i] >> 16 & 255) - r, dg = (int)(b->b.pal[i] >> 8 & 255) - g, db = (int)(b->b.pal[i] & 255) - l, d = dr * dr + dg * dg + db * db; if (d < bd) bd = d, best = i; } p[x] = (uint8_t)best; } else p[x] = (uint8_t)((r + g + l) / 3); break;
    case 1: if (r + g + l > 382) p[x >> 3] |= 0x80 >> (x & 7); else p[x >> 3] &= ~(0x80 >> (x & 7)); }
}
static uint32_t swap(uint32_t c) { return (c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255); }                          // COLORREF is 0xBBGGRR
static void fill(gobj *b, int l, int t, int r, int bt, uint32_t rgb) { if (!b) return; if (l < 0) l = 0; if (t < 0) t = 0; if (r > b->b.w) r = b->b.w; if (bt > b->b.h) bt = b->b.h; for (int y = t; y < bt; y++) for (int x = l; x < r; x++) setpx(b, x, y, rgb); }
static void g_GetDIBits(void) {                            // (dc, bitmap, start, lines, bits, info, usage)
    gobj *b = G(A32(1), O_BMP); uint8_t *i = APTR(5); if (!b) RET(0, 7); uint32_t n = A32(3), bits = A32(4);
    if (!bits) { *(int32_t *)(i + 4) = b->b.w, *(int32_t *)(i + 8) = b->b.h, *(uint16_t *)(i + 12) = 1; if (!*(uint16_t *)(i + 14)) *(uint16_t *)(i + 14) = (uint16_t)b->b.bpp; *(uint32_t *)(i + 16) = 0; *(uint32_t *)(i + 20) = (uint32_t)(b->b.pitch * b->b.h); RET((uint32_t)b->b.h, 7); }
    gobj t = { 0 }; t.b.w = *(int32_t *)(i + 4), t.b.h = abs(*(int32_t *)(i + 8)), t.b.bpp = *(uint16_t *)(i + 14), t.b.topdown = *(int32_t *)(i + 8) < 0, t.b.bits = bits, t.b.pitch = (t.b.w * t.b.bpp + 31) / 32 * 4; for (int y = 0; y < (int)n && y < t.b.h && y < b->b.h; y++) for (int x = 0; x < t.b.w && x < b->b.w; x++) setpx(&t, x, y, getpx(b, x, y)); RET(n, 7);
}

// ---- device contexts
static uint32_t screen_dc; static uint32_t mkdc(void) { uint32_t h = mk(O_DC); gobj *o = G(h, O_DC); o->d.font = stock(13), o->d.brush = stock(0), o->d.back = 0xFFFFFF, o->d.opaque = 1; return h; }
uint32_t hle_gdi_window_dc(void) { if (!screen_dc) screen_dc = mkdc(); return screen_dc; }
void hle_gdi_release_dc(uint32_t dc) { (void)dc; }
static void g_GetDC(void) { RET(hle_gdi_window_dc(), 1); } static void g_ReleaseDC(void) { RET(1, 2); }
static void g_CreateCompatibleDC(void) { uint32_t h = mkdc(); G(h, O_DC)->d.bmp = mkbmp(1, 1, 1, 1, 0); RET(h, 1); }
static void g_DeleteDC(void) { if (A32(0) != screen_dc) destroy(A32(0)); RET(1, 1); }
static void g_DeleteObject(void) { if (!G(A32(0), O_DC)) destroy(A32(0)); RET(1, 1); }
static void g_SelectObject(void) { gobj *d = G(A32(0), O_DC), *o = G(A32(1), 0); if (!d || !o) RET(0, 2); uint32_t *s = o->type == O_BMP ? &d->d.bmp : o->type == O_FONT ? &d->d.font : &d->d.brush, old = *s; *s = A32(1); RET(old, 2); }
#define STATE(n, field) static void g_##n(void) { gobj *d = G(A32(0), O_DC); if (!d) RET(0, 2); uint32_t o = (uint32_t)d->d.field; d->d.field = A32(1); RET(o, 2); }
STATE(SetTextColor, text) STATE(SetBkColor, back) STATE(SetTextAlign, align)
static void g_SetBkMode(void) { gobj *d = G(A32(0), O_DC); if (!d) RET(0, 2); uint32_t o = d->d.opaque ? 2 : 1; d->d.opaque = A32(1) == 2; RET(o, 2); }
static void g_SetMapMode(void) { RET(1, 2); }
static void g_SetBrushOrgEx(void) { if (A32(3)) MEM32(A32(3)) = 0, MEM32(A32(3) + 4) = 0; RET(1, 4); }
static void g_GdiFlush(void) { RET(1, 0); }
static void g_GetDeviceCaps(void) { extern int port_screen_w, port_screen_h; uint32_t v = 0; switch (A32(1)) { case 4: v = 340; break; case 6: v = 210; break; case 8: v = (uint32_t)port_screen_w; break; case 10: v = (uint32_t)port_screen_h; break; case 12: v = 32; break; case 14: v = 1; break; case 24: v = 0xFFFFFFFF; break; case 88: case 90: v = 96; break; case 116: v = 60; break; } RET(v, 2); }
static void g_CreateSolidBrush(void) { uint32_t h = mk(O_BRUSH); G(h, 0)->color = swap(A32(0)); RET(h, 1); }
static void g_CreatePatternBrush(void) { uint32_t h = mk(O_BRUSH); G(h, 0)->color = 0x808080; RET(h, 1); }
static void g_GetSysColorBrush(void) { RET(stock(1), 1); }
static void g_FillRect(void) { gobj *d = G(A32(0), O_DC), *br = G(A32(2), O_BRUSH); uint32_t r = A32(1); if (d && br && br->color != 0xFFFFFFFF) fill(G(d->d.bmp, O_BMP), (int)MEM32(r), (int)MEM32(r + 4), (int)MEM32(r + 8), (int)MEM32(r + 12), br->color); RET(1, 3); }
static void g_PatBlt(void) { gobj *d = G(A32(0), O_DC), *br = d ? G(d->d.brush, O_BRUSH) : NULL; uint32_t rop = A32(5); if (d) fill(G(d->d.bmp, O_BMP), (int)A32(1), (int)A32(2), (int)(A32(1) + A32(3)), (int)(A32(2) + A32(4)), rop == 0x42 ? 0 : rop == 0xFF0062 ? 0xFFFFFF : br ? br->color : 0); RET(1, 6); }
static void g_BitBlt(void) {                               // (dst, x, y, w, h, src, sx, sy, rop)
    gobj *d = G(A32(0), O_DC), *s = G(A32(5), O_DC), *db = d ? G(d->d.bmp, O_BMP) : NULL, *sb = s ? G(s->d.bmp, O_BMP) : NULL; int x0 = (int)A32(1), y0 = (int)A32(2), w = (int)A32(3), h = (int)A32(4), sx = (int)A32(6), sy = (int)A32(7);
    if (db && sb) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (x0 + x >= 0 && x0 + x < db->b.w && y0 + y >= 0 && y0 + y < db->b.h && sx + x >= 0 && sx + x < sb->b.w && sy + y >= 0 && sy + y < sb->b.h) setpx(db, x0 + x, y0 + y, getpx(sb, sx + x, sy + y)); RET(1, 9);
}
static void object_info(int wide) {                        // (handle, size, out)
    gobj *o = G(A32(0), 0); uint32_t n = A32(1), p = A32(2); if (!o) RET(0, 3);
    if (o->type == O_BMP) { uint32_t v[21] = { 0, (uint32_t)o->b.w, (uint32_t)o->b.h, (uint32_t)o->b.pitch, 1u | (uint32_t)o->b.bpp << 16, o->b.bits, 40, (uint32_t)o->b.w, (uint32_t)o->b.h, 1u | (uint32_t)o->b.bpp << 16, 0, (uint32_t)(o->b.pitch * o->b.h) }; uint32_t z = n >= 84 ? 84 : 24; if (p) memcpy(hle_ptr(p), v, z < n ? z : n); RET(z, 3); }
    if (o->type == O_FONT) { uint32_t z = wide ? 92 : 60; if (p) { uint8_t l[92]; memcpy(l, o->f.log, 92); if (!wide) for (int i = 0; i < 32; i++) l[28 + i] = ((uint16_t *)(o->f.log + 28))[i]; memcpy(hle_ptr(p), l, n < z ? n : z); } RET(z, 3); }
    RET(0, 3);
}
static void g_GetObjectW(void) { object_info(1); } static void g_GetObjectA(void) { object_info(0); }

// ---- text
static void metrics(int wide) {
    gobj *d = G(A32(0), O_DC); uint32_t p = A32(1); if (!d) RET(0, 2); gobj *f = font_of(d); uint32_t v[11] = { (uint32_t)f->f.height, (uint32_t)f->f.asc, (uint32_t)f->f.desc, (uint32_t)(f->f.height - f->f.em), 0, (uint32_t)adv(f, glyph(f, 'x')), (uint32_t)ceil(CTFontGetBoundingBox(f->f.ct).size.width), *(uint32_t *)(f->f.log + 16), 0, 96, 96 };
    memcpy(hle_ptr(p), v, 44); uint32_t q = p + 44; if (wide) { MEM16(q) = 32, MEM16(q + 2) = 0xFFFC, MEM16(q + 4) = 31, MEM16(q + 6) = 32; q += 8; } else { MEM8(q) = 32, MEM8(q + 1) = 255, MEM8(q + 2) = 31, MEM8(q + 3) = 32; q += 4; }
    MEM8(q) = f->f.log[20], MEM8(q + 1) = f->f.log[21], MEM8(q + 2) = f->f.log[22], MEM8(q + 3) = 0x27, MEM8(q + 4) = 0; RET(1, 2);
}
static void g_GetTextMetricsW(void) { metrics(1); } static void g_GetTextMetricsA(void) { metrics(0); }
static void draw_glyphs(gobj *d, int x, int y, const CGGlyph *g, const int *dx, int n, const int *clip) {     // y is the baseline
    gobj *b = G(d->d.bmp, O_BMP), *f = font_of(d); if (!b || n <= 0) return;
    int m = f->f.em + 4, w = 2 * m; for (int i = 0; i < n; i++) w += dx[i] > 0 ? dx[i] : 0; int h = f->f.height + 2 * m; uint8_t *px = calloc((size_t)w, (size_t)h);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray(); CGContextRef c = CGBitmapContextCreate(px, (size_t)w, (size_t)h, 8, (size_t)w, cs, kCGImageAlphaNone); CGColorSpaceRelease(cs);
    CGContextSetShouldAntialias(c, f->f.aa); CGContextSetShouldSmoothFonts(c, false); CGContextSetShouldSubpixelPositionFonts(c, false); CGContextSetGrayFillColor(c, 1, 1); CGPoint *at = malloc((size_t)n * sizeof *at); double gx = m; for (int i = 0; i < n; i++) { at[i] = CGPointMake(gx, f->f.desc + m); gx += dx[i]; }
    CTFontDrawGlyphs(f->f.ct, g, at, (size_t)n, c); CGContextRelease(c); free(at);
    uint32_t col = swap(d->d.text); int base = f->f.asc + m;                                                  // the baseline's row in px, from the top
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { int a = px[j * w + i]; if (!a) continue; int X = x - m + i, Y = y - base + j; if (X < 0 || Y < 0 || X >= b->b.w || Y >= b->b.h || (clip && (X < clip[0] || Y < clip[1] || X >= clip[2] || Y >= clip[3]))) continue;
        uint32_t o = getpx(b, X, Y), r = 0; for (int k = 0; k < 24; k += 8) { int s = col >> k & 255, t = o >> k & 255; r |= (uint32_t)((s * a + t * (255 - a) + 127) / 255) << k; } setpx(b, X, Y, r); }
    free(px);
}
static char char_of(gobj *f, CGGlyph g) { for (int c = 33; c < 127; c++) if (glyph(f, (uint16_t)c) == g) return (char)c; return '#'; }      // for the trace
static void g_ExtTextOutW(void) {                          // (dc, x, y, options, rect, text, n, dx)
    gobj *d = G(A32(0), O_DC); uint32_t opt = A32(3), rc = A32(4), s = A32(5), dxs = A32(7); int n = (int)A32(6), x = (int)A32(1), y = (int)A32(2), clip[4]; if (!d) RET(0, 8); gobj *f = font_of(d);
    if (rc) { for (int i = 0; i < 4; i++) clip[i] = (int)MEM32(rc + 4 * i); if (opt & 2) fill(G(d->d.bmp, O_BMP), clip[0], clip[1], clip[2], clip[3], swap(d->d.back)); }
    if (n > 0 && s) {
        CGGlyph *g = malloc((size_t)n * sizeof *g); int *w = malloc((size_t)n * sizeof *w), tot = 0; for (int i = 0; i < n; i++) { uint16_t c = MEM16(s + 2 * i); g[i] = opt & 0x10 ? c : glyph(f, c); w[i] = dxs ? (int)MEM32(dxs + 4 * i) : adv(f, g[i]); tot += w[i]; }
        int al = d->d.align; if ((al & 6) == 6) x -= tot / 2; else if (al & 2) x -= tot; int top = (al & 24) == 24 ? y - f->f.asc : (al & 8) ? y - f->f.height : y;
        if (d->d.opaque && !(rc && opt & 2)) fill(G(d->d.bmp, O_BMP), x, top, x + tot, top + f->f.height, swap(d->d.back));
        if (port_trace("text")) { char t[200]; int k = 0; for (int i = 0; i < n && k < 190; i++) t[k++] = opt & 0x10 ? char_of(f, g[i]) : (char)MEM16(s + 2 * i); t[k] = 0; port_log("text \"%s\" at %d,%d options %X colour %06X from sub_%08X", t, x, top, opt, d->d.text, g_cur_func); }
        draw_glyphs(d, x, top + f->f.asc, g, w, n, rc && opt & 4 ? clip : NULL); free(g); free(w);
    }
    RET(1, 8);
}
static void extent(gobj *d, uint32_t s, int n, int kind, uint32_t out) { gobj *f = font_of(d); int w = 0; for (int i = 0; i < n; i++) w += adv(f, kind == 2 ? MEM16(s + 2 * i) : glyph(f, kind ? MEM16(s + 2 * i) : MEM8(s + i))); MEM32(out) = (uint32_t)w, MEM32(out + 4) = (uint32_t)f->f.height; }
#define EXT(n, k) static void g_##n(void) { gobj *d = G(A32(0), O_DC); if (!d) RET(0, 4); extent(d, A32(1), (int)A32(2), k, A32(3)); RET(1, 4); }
EXT(GetTextExtentPoint32A, 0) EXT(GetTextExtentPoint32W, 1) EXT(GetTextExtentPointI, 2)
static void g_AddFontResourceExW(void) { char g[600], h[1024]; port_utf8(A32(0), g, sizeof g); int ok = 0; if (hle_host_path(g, h, sizeof h)) @autoreleasepool { ok = CTFontManagerRegisterFontsForURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(h)], kCTFontManagerScopeProcess, NULL); } port_log("font file %s: %s", g, ok ? "added" : "not added"); RET(ok, 3); }

// ---- Uniscribe, for scripts written left to right with one glyph per character: the game's own languages
static void p_ScriptItemize(void) {                        // (chars, n, max, control, state, items, &count): one item, then the end marker
    uint32_t it = A32(5); int n = (int)A32(1); if (n <= 0 || A32(2) < 2) RET(0x80070057u, 7); MEM32(it) = 0, MEM32(it + 4) = 1; MEM32(it + 8) = (uint32_t)n, MEM32(it + 12) = 0; if (A32(6)) MEM32(A32(6)) = 1; RET(0, 7);
}
static void p_ScriptShape(void) {                          // (dc, cache, chars, n, max, analysis, glyphs, clusters, attrs, &count)
    gobj *d = G(A32(0), O_DC); int n = (int)A32(3); if (!d) RET(0x8000000Au, 10); if (n > (int)A32(4)) RET(0x8007000Eu, 10); gobj *f = font_of(d);
    for (int i = 0; i < n; i++) { uint16_t c = MEM16(A32(2) + 2 * i); MEM16(A32(6) + 2 * i) = c < 32 ? glyph(f, ' ') : glyph(f, c); MEM16(A32(7) + 2 * i) = (uint16_t)i; MEM16(A32(8) + 2 * i) = 0x10 | (c == ' ' ? 1 : 2); } MEM32(A32(9)) = (uint32_t)n; RET(0, 10);
}
static void p_ScriptPlace(void) {                          // (dc, cache, glyphs, n, attrs, analysis, advances, offsets, abc)
    gobj *d = G(A32(0), O_DC); int n = (int)A32(3), t = 0; if (!d) RET(0x8000000Au, 9); gobj *f = font_of(d); for (int i = 0; i < n; i++) { int w = adv(f, MEM16(A32(2) + 2 * i)); t += w; MEM32(A32(6) + 4 * i) = (uint32_t)w; if (A32(7)) MEM32(A32(7) + 8 * i) = 0, MEM32(A32(7) + 8 * i + 4) = 0; }
    if (A32(8)) MEM32(A32(8)) = 0, MEM32(A32(8) + 4) = (uint32_t)t, MEM32(A32(8) + 8) = 0; RET(0, 9);
}
static void p_ScriptBreak(void) { int n = (int)A32(1); for (int i = 0; i < n; i++) { uint16_t c = MEM16(A32(0) + 2 * i), p = i ? MEM16(A32(0) + 2 * i - 2) : ' '; int sp = c == ' ' || c == 9, ps = p == ' ' || p == 9 || p == '-', cjk = c >= 0x2E80 && c < 0xFFEF; MEM8(A32(3) + i) = (uint8_t)(4 | (sp ? 2 : 0) | (i && !sp && (ps || cjk) ? 1 : 0) | (!sp && ps ? 8 : 0)); } RET(0, 4); }
static void p_ScriptLayout(void) { for (int i = 0; i < (int)A32(0); i++) { if (A32(2)) MEM32(A32(2) + 4 * i) = (uint32_t)i; if (A32(3)) MEM32(A32(3) + 4 * i) = (uint32_t)i; } RET(0, 4); }
static void p_ScriptXtoCP(void) { int x = (int)A32(0), n = (int)A32(1), c = -1, t = 1, at = 0; if (x >= 0) for (c = 0, t = 0; c < n; c++) { int w = (int)MEM32(A32(5) + 4 * c); if (x < at + w) { t = x >= at + w / 2; break; } at += w; } MEM32(A32(7)) = (uint32_t)c, MEM32(A32(8)) = (uint32_t)t; RET(0, 9); }
static void p_ScriptCPtoX(void) { int cp = (int)A32(0) + (A32(1) ? 1 : 0), x = 0; for (int i = 0; i < cp && i < (int)A32(2); i++) x += (int)MEM32(A32(6) + 4 * i); MEM32(A32(8)) = (uint32_t)x; RET(0, 9); }
static void p_ScriptGetLogicalWidths(void) { for (int i = 0; i < (int)A32(1); i++) MEM32(A32(6) + 4 * i) = MEM32(A32(3) + 4 * i); RET(0, 7); }
static void p_ScriptApplyDigitSubstitution(void) { if (A32(1)) MEM32(A32(1)) = 0; if (A32(2)) MEM16(A32(2)) = 0; RET(0, 3); }
static void p_ScriptRecordDigitSubstitution(void) { memset(APTR(1), 0, 16); RET(0, 2); }
static void p_ScriptFreeCache(void) { MEM32(A32(0)) = 0; RET(0, 1); }
#define E(n) { #n, g_##n }
#define P(n) { #n, p_##n }
const win32hle_shim port_gdi[] = { E(GetDC), E(ReleaseDC), E(CreateCompatibleDC), E(DeleteDC), E(DeleteObject), E(SelectObject), E(GetStockObject), E(GetObjectW), E(GetObjectA), E(CreateFontIndirectW), E(CreateFontIndirectA), E(CreateDIBSection), E(CreateCompatibleBitmap), E(CreateBitmap), E(GetDIBits),
    E(SetTextColor), E(SetBkColor), E(SetBkMode), E(SetTextAlign), E(SetMapMode), E(SetBrushOrgEx), E(GdiFlush), E(GetDeviceCaps), E(CreateSolidBrush), E(CreatePatternBrush), E(GetSysColorBrush), E(FillRect), E(PatBlt), E(BitBlt), E(GetTextMetricsW), E(GetTextMetricsA), E(ExtTextOutW),
    E(GetTextExtentPoint32A), E(GetTextExtentPoint32W), E(GetTextExtentPointI), E(AddFontResourceExW), P(ScriptItemize), P(ScriptShape), P(ScriptPlace), P(ScriptBreak), P(ScriptLayout), P(ScriptXtoCP), P(ScriptCPtoX), P(ScriptGetLogicalWidths), P(ScriptApplyDigitSubstitution), P(ScriptRecordDigitSubstitution), P(ScriptFreeCache), { 0, 0 } };
