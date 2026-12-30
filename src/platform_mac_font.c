#include "m0_platform.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <math.h>
#include <string.h>

typedef struct {
    CGColorSpaceRef gray_space;
} mac_font_ctx;

static mac_font_ctx g_mac_font_ctx;

static CTFontRef create_base_font(int px_size, m0_font_weight weight) {
    const char *names[3][3] = {
        {"PingFangSC-Regular", "HiraginoSans-W3", "STHeitiSC-Light"},
        {"PingFangSC-Medium", "HiraginoSans-W4", "STHeitiSC-Medium"},
        {"PingFangSC-Semibold", "HiraginoSans-W6", "STHeitiSC-Medium"},
    };
    int w = (int)weight;
    if (w < 0) w = 0;
    if (w > 2) w = 2;

    for (int i = 0; i < 3; i++) {
        CFStringRef cf_name = CFStringCreateWithCString(NULL, names[w][i], kCFStringEncodingUTF8);
        CTFontRef font = CTFontCreateWithName(cf_name, (CGFloat)px_size, NULL);
        CFRelease(cf_name);
        if (font) {
            CFStringRef actual = CTFontCopyPostScriptName(font);
            bool matched = false;
            if (actual) {
                char buf[128];
                if (CFStringGetCString(actual, buf, sizeof(buf), kCFStringEncodingUTF8)) {
                    if (strstr(buf, "PingFang") || strstr(buf, "Hiragino") || strstr(buf, "Heiti")) {
                        matched = true;
                    }
                }
                CFRelease(actual);
            }
            if (matched) return font;
            CFRelease(font);
        }
    }
    return CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, (CGFloat)px_size, CFSTR("zh-Hans"));
}

static bool mac_font_rasterize(void *ctx,
                               uint32_t codepoint,
                               int px_size,
                               m0_font_weight weight,
                               m0_glyph_bitmap *out) {
    mac_font_ctx *fc = (mac_font_ctx *)ctx;
    if (!fc || !fc->gray_space || !out) return false;
    memset(out, 0, sizeof(*out));

    UniChar utf16[2];
    CFIndex len = 0;
    if (codepoint <= 0xFFFF) {
        utf16[0] = (UniChar)codepoint;
        len = 1;
    } else {
        uint32_t v = codepoint - 0x10000;
        utf16[0] = (UniChar)(0xD800 | (v >> 10));
        utf16[1] = (UniChar)(0xDC00 | (v & 0x3FF));
        len = 2;
    }

    CTFontRef base_font = create_base_font(px_size, weight);
    if (!base_font) return false;

    CFStringRef str = CFStringCreateWithCharacters(NULL, utf16, len);
    CTFontRef font = CTFontCreateForString(base_font, str, CFRangeMake(0, len));
    CFRelease(str);
    if (!font) {
        font = base_font;
    } else {
        CFRelease(base_font);
    }

    CGGlyph glyphs[2] = {0, 0};
    bool ok = CTFontGetGlyphsForCharacters(font, utf16, glyphs, len);
    if (!ok || glyphs[0] == 0) {
        CFRelease(font);
        return false;
    }

    CGSize adv = CGSizeZero;
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyphs[0], &adv, 1);
    out->advance_x = (int)lround(adv.width);

    CGRect bbox = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &glyphs[0], NULL, 1);
    if (bbox.size.width <= 0.01 || bbox.size.height <= 0.01) {
        out->width = 0;
        out->height = 0;
        CFRelease(font);
        return true; /* whitespace */
    }

    int x0 = (int)floor(bbox.origin.x) - 1;
    int y0 = (int)floor(bbox.origin.y) - 1;
    int x1 = (int)ceil(bbox.origin.x + bbox.size.width) + 1;
    int y1 = (int)ceil(bbox.origin.y + bbox.size.height) + 1;

    int bw = x1 - x0;
    int bh = y1 - y0;
    if (bw > M0_GLYPH_MAX_W) bw = M0_GLYPH_MAX_W;
    if (bh > M0_GLYPH_MAX_H) bh = M0_GLYPH_MAX_H;
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    CGContextRef cg = CGBitmapContextCreate(out->alpha,
                                            (size_t)bw,
                                            (size_t)bh,
                                            8,
                                            (size_t)bw,
                                            fc->gray_space,
                                            kCGImageAlphaNone);
    if (!cg) {
        CFRelease(font);
        return false;
    }

    CGContextSetGrayFillColor(cg, 0.0, 1.0);
    CGContextFillRect(cg, CGRectMake(0, 0, bw, bh));

    CGContextSetAllowsAntialiasing(cg, true);
    CGContextSetShouldAntialias(cg, true);
    CGContextSetAllowsFontSmoothing(cg, false);
    CGContextSetShouldSmoothFonts(cg, false);
    CGContextSetAllowsFontSubpixelPositioning(cg, true);
    CGContextSetShouldSubpixelPositionFonts(cg, true);
    CGContextSetGrayFillColor(cg, 1.0, 1.0);

    CGPoint pos = CGPointMake((CGFloat)(-x0), (CGFloat)(-y0));
    CTFontDrawGlyphs(font, &glyphs[0], &pos, 1, cg);

    CGContextRelease(cg);
    CFRelease(font);

    out->width = bw;
    out->height = bh;
    out->bearing_x = x0;
    out->bearing_y = y1;
    return true;
}

m0_font_provider m0_platform_mac_font_init(void) {
    if (!g_mac_font_ctx.gray_space) {
        g_mac_font_ctx.gray_space = CGColorSpaceCreateDeviceGray();
    }
    m0_font_provider p;
    p.ctx = &g_mac_font_ctx;
    p.rasterize = mac_font_rasterize;
    return p;
}

void m0_platform_mac_font_shutdown(void) {
    if (g_mac_font_ctx.gray_space) {
        CGColorSpaceRelease(g_mac_font_ctx.gray_space);
        g_mac_font_ctx.gray_space = NULL;
    }
}
