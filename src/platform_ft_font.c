#include "m0_platform.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Default font already verified inside Shanling M0 Pro stock system.ubi */
#ifndef M0_DEFAULT_FONT_PATH
#define M0_DEFAULT_FONT_PATH "/usr/resource/font/msyh.ttf"
#endif

typedef struct {
    FT_Library lib;
    FT_Face face;
    int last_px_size;
    char font_path[256];
} ft_font_ctx;

static ft_font_ctx g_ft_ctx;

static bool ft_font_rasterize(void *ctx,
                              uint32_t codepoint,
                              int px_size,
                              m0_font_weight weight,
                              m0_glyph_bitmap *out) {
    ft_font_ctx *fc = (ft_font_ctx *)ctx;
    if (!fc || !fc->face || !out) return false;
    memset(out, 0, sizeof(*out));

    if (px_size < 6) px_size = 6;
    if (px_size > M0_GLYPH_MAX_H) px_size = M0_GLYPH_MAX_H;

    if (fc->last_px_size != px_size) {
        if (FT_Set_Pixel_Sizes(fc->face, 0, (FT_UInt)px_size) != 0) {
            return false;
        }
        fc->last_px_size = px_size;
    }

    FT_UInt glyph_index = FT_Get_Char_Index(fc->face, (FT_ULong)codepoint);
    if (glyph_index == 0) {
        return false;
    }

    if (FT_Load_Glyph(fc->face, glyph_index, FT_LOAD_DEFAULT) != 0) {
        return false;
    }

    /* Lightweight faux-semibold on single-weight msyh.ttf (zero extra RAM). */
    if (weight == M0_WEIGHT_SEMIBOLD && fc->face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_Pos strength = (FT_Pos)(px_size * 2); /* ~1/32 px in 26.6 fixed point */
        (void)FT_Outline_Embolden(&fc->face->glyph->outline, strength);
    }

    if (FT_Render_Glyph(fc->face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
        return false;
    }

    FT_GlyphSlot slot = fc->face->glyph;
    out->advance_x = (int)((slot->advance.x + 32) >> 6);

    int bw = (int)slot->bitmap.width;
    int bh = (int)slot->bitmap.rows;
    if (bw <= 0 || bh <= 0 || !slot->bitmap.buffer) {
        out->width = 0;
        out->height = 0;
        return true; /* whitespace */
    }

    int copy_w = bw > M0_GLYPH_MAX_W ? M0_GLYPH_MAX_W : bw;
    int copy_h = bh > M0_GLYPH_MAX_H ? M0_GLYPH_MAX_H : bh;
    int pitch = slot->bitmap.pitch;

    for (int y = 0; y < copy_h; y++) {
        const uint8_t *src = slot->bitmap.buffer + (pitch >= 0 ? y * pitch : (bh - 1 - y) * (-pitch));
        memcpy(out->alpha + y * copy_w, src, (size_t)copy_w);
    }

    out->width = copy_w;
    out->height = copy_h;
    out->bearing_x = (int)slot->bitmap_left;
    out->bearing_y = (int)slot->bitmap_top;
    return true;
}

m0_font_provider m0_platform_ft_font_init(const char *font_path) {
    m0_font_provider p;
    p.ctx = NULL;
    p.rasterize = NULL;

    const char *path = (font_path && font_path[0]) ? font_path : getenv("M0_FONT_PATH");
    if (!path || !path[0]) path = M0_DEFAULT_FONT_PATH;

    if (FT_Init_FreeType(&g_ft_ctx.lib) != 0) {
        fprintf(stderr, "[FTFont] FT_Init_FreeType failed\n");
        return p;
    }
    if (FT_New_Face(g_ft_ctx.lib, path, 0, &g_ft_ctx.face) != 0) {
        fprintf(stderr, "[FTFont] FT_New_Face failed for %s\n", path);
        FT_Done_FreeType(g_ft_ctx.lib);
        memset(&g_ft_ctx, 0, sizeof(g_ft_ctx));
        return p;
    }

    g_ft_ctx.last_px_size = 0;
    snprintf(g_ft_ctx.font_path, sizeof(g_ft_ctx.font_path), "%s", path);

    p.ctx = &g_ft_ctx;
    p.rasterize = ft_font_rasterize;
    return p;
}

void m0_platform_ft_font_shutdown(void) {
    if (g_ft_ctx.face) {
        FT_Done_Face(g_ft_ctx.face);
        g_ft_ctx.face = NULL;
    }
    if (g_ft_ctx.lib) {
        FT_Done_FreeType(g_ft_ctx.lib);
        g_ft_ctx.lib = NULL;
    }
    g_ft_ctx.last_px_size = 0;
    g_ft_ctx.font_path[0] = '\0';
}
