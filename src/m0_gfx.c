#include "m0_gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef M0_NO_PNG
#include <zlib.h>
#endif

static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline uint32_t m0_div255(uint32_t x) {
    uint32_t t = x + 128u;
    return (t + (t >> 8)) >> 8;
}

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint8_t alpha) {
    if (alpha == 0) return dst;
    if (alpha == 255) return 0xFF000000u | (src & 0x00FFFFFFu);
    uint32_t sr = (src >> 16) & 0xFFu;
    uint32_t sg = (src >> 8) & 0xFFu;
    uint32_t sb = src & 0xFFu;
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8) & 0xFFu;
    uint32_t db = dst & 0xFFu;
    uint32_t ia = 255u - alpha;
    uint32_t r = m0_div255(sr * alpha + dr * ia);
    uint32_t g = m0_div255(sg * alpha + dg * ia);
    uint32_t b = m0_div255(sb * alpha + db * ia);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static inline void fill_span_u32(uint32_t *row, int x0, int x1, uint32_t color, uint32_t a8) {
    if (x0 >= x1 || a8 == 0) return;
    if (a8 >= 255u) {
        uint32_t solid = 0xFF000000u | (color & 0x00FFFFFFu);
        for (int px = x0; px < x1; px++) row[px] = solid;
        return;
    }
    uint32_t ia = 255u - a8;
    uint32_t sr = ((color >> 16) & 0xFFu) * a8;
    uint32_t sg = ((color >> 8) & 0xFFu) * a8;
    uint32_t sb = (color & 0xFFu) * a8;
    for (int px = x0; px < x1; px++) {
        uint32_t dst = row[px];
        uint32_t r = m0_div255(sr + ((dst >> 16) & 0xFFu) * ia);
        uint32_t g = m0_div255(sg + ((dst >> 8) & 0xFFu) * ia);
        uint32_t b = m0_div255(sb + (dst & 0xFFu) * ia);
        row[px] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}

static inline void blend_at(m0_gfx *g, int x, int y, uint32_t color, float cov) {
    if (x < g->clip_x0 || x >= g->clip_x1 || y < g->clip_y0 || y >= g->clip_y1) return;
    if (cov <= 0.0f) return;
    uint32_t a0 = (color >> 24) & 0xFFu;
    if (a0 == 0) return;
    int a = (int)(a0 * clampf(cov, 0.0f, 1.0f) + 0.5f);
    if (a <= 0) return;
    if (a > 255) a = 255;
    g->fb[y * M0_W + x] = blend_pixel(g->fb[y * M0_W + x], color, (uint8_t)a);
}

static inline float sdf_rrect(float px, float py, float cx, float cy, float hx, float hy, float r) {
    float qx = fabsf(px - cx) - (hx - r);
    float qy = fabsf(py - cy) - (hy - r);
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = (qx > qy) ? qx : qy;
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

void m0_gfx_init(m0_gfx *g, m0_font_provider font) {
    memset(g, 0, sizeof(*g));
    g->font = font;
    g->dirty_y0 = 0;
    g->dirty_y1 = M0_H;
    m0_gfx_reset_clip(g);
}

void m0_gfx_set_clip(m0_gfx *g, int x0, int y0, int x1, int y1) {
    g->clip_x0 = clampi(x0, 0, M0_W);
    g->clip_y0 = clampi(y0, 0, M0_H);
    g->clip_x1 = clampi(x1, 0, M0_W);
    g->clip_y1 = clampi(y1, 0, M0_H);
}

void m0_gfx_reset_clip(m0_gfx *g) {
    g->clip_x0 = 0;
    g->clip_y0 = 0;
    g->clip_x1 = M0_W;
    g->clip_y1 = M0_H;
}

void m0_gfx_clear(m0_gfx *g, uint32_t color) {
    uint32_t c = 0xFF000000u | (color & 0x00FFFFFFu);
    for (int i = 0; i < M0_W * M0_H; i++) {
        g->fb[i] = c;
    }
}

void m0_gfx_fill_rrect(m0_gfx *g, float x, float y, float w, float h, float r, uint32_t color) {
    uint32_t a8 = (color >> 24) & 0xFFu;
    if (w <= 0.0f || h <= 0.0f || a8 == 0) return;
    float max_r = (w < h ? w : h) * 0.5f;
    if (r > max_r) r = max_r;
    if (r < 0.0f) r = 0.0f;

    /* Fast path: unrounded rectangle (scrims, full-screen dimmers, bars) — zero sqrtf/float per pixel */
    if (r <= 0.05f) {
        int x0 = clampi((int)floorf(x + 0.5f), g->clip_x0, g->clip_x1);
        int y0 = clampi((int)floorf(y + 0.5f), g->clip_y0, g->clip_y1);
        int x1 = clampi((int)floorf(x + w + 0.5f), g->clip_x0, g->clip_x1);
        int y1 = clampi((int)floorf(y + h + 0.5f), g->clip_y0, g->clip_y1);
        if (x0 >= x1 || y0 >= y1) return;
        for (int py = y0; py < y1; py++) {
            fill_span_u32(g->fb + py * M0_W, x0, x1, color, a8);
        }
        return;
    }

    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float hx = w * 0.5f;
    float hy = h * 0.5f;

    int x0 = clampi((int)floorf(x) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(y) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(x + w) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(y + h) + 1, g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;

    /* 3-band fast split: run SDF only on the 4 corner regions; fill interior/edges with integer spans */
    int ix0 = clampi((int)ceilf(x + r + 0.6f), x0, x1);
    int ix1 = clampi((int)floorf(x + w - r - 0.6f), ix0, x1);
    int sx0 = clampi((int)ceilf(x + 0.6f), x0, x1);
    int sx1 = clampi((int)floorf(x + w - 0.6f), sx0, x1);
    int iy0 = clampi((int)ceilf(y + r + 0.6f), y0, y1);
    int iy1 = clampi((int)floorf(y + h - r - 0.6f), iy0, y1);

    for (int py = y0; py < y1; py++) {
        uint32_t *row = g->fb + py * M0_W;
        if (py >= iy0 && py < iy1 && sx0 < sx1) {
            /* Straight middle band: 1px AA on left/right edges, pure integer fill across center */
            float fy = (float)py + 0.5f;
            for (int px = x0; px < sx0; px++) {
                float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
            fill_span_u32(row, sx0, sx1, color, a8);
            for (int px = sx1; px < x1; px++) {
                float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else if (ix0 < ix1 && py >= (int)ceilf(y + 0.6f) && py < (int)floorf(y + h - 0.6f)) {
            /* Top/bottom cap rows: SDF only on left/right rounded corners, solid span in between */
            float fy = (float)py + 0.5f;
            for (int px = x0; px < ix0; px++) {
                float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
            fill_span_u32(row, ix0, ix1, color, a8);
            for (int px = ix1; px < x1; px++) {
                float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else {
            float fy = (float)py + 0.5f;
            for (int px = x0; px < x1; px++) {
                float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_gfx_fill_rrect_corners(m0_gfx *g,
                               float x,
                               float y,
                               float w,
                               float h,
                               float r_tl,
                               float r_tr,
                               float r_br,
                               float r_bl,
                               uint32_t color) {
    uint32_t a8 = (color >> 24) & 0xFFu;
    if (w <= 0.0f || h <= 0.0f || a8 == 0) return;
    float max_r = (w < h ? w : h) * 0.5f;
    r_tl = clampf(r_tl, 0.0f, max_r);
    r_tr = clampf(r_tr, 0.0f, max_r);
    r_br = clampf(r_br, 0.0f, max_r);
    r_bl = clampf(r_bl, 0.0f, max_r);

    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float hx = w * 0.5f;
    float hy = h * 0.5f;

    int x0 = clampi((int)floorf(x) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(y) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(x + w) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(y + h) + 1, g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;

    float top_rm = (r_tl > r_tr) ? r_tl : r_tr;
    float bot_rm = (r_bl > r_br) ? r_bl : r_br;
    int iy0 = clampi((int)ceilf(y + top_rm + 0.6f), y0, y1);
    int iy1 = clampi((int)floorf(y + h - bot_rm - 0.6f), iy0, y1);
    int sx0 = clampi((int)ceilf(x + 0.6f), x0, x1);
    int sx1 = clampi((int)floorf(x + w - 0.6f), sx0, x1);
    int tx0 = clampi((int)ceilf(x + r_tl + 0.6f), x0, x1);
    int tx1 = clampi((int)floorf(x + w - r_tr - 0.6f), tx0, x1);
    int bx0 = clampi((int)ceilf(x + r_bl + 0.6f), x0, x1);
    int bx1 = clampi((int)floorf(x + w - r_br - 0.6f), bx0, x1);
    int top_solid_y = (int)ceilf(y + 0.6f);
    int bot_solid_y = (int)floorf(y + h - 0.6f);

    for (int py = y0; py < y1; py++) {
        float fy = (float)py + 0.5f;
        bool top = (fy < cy);
        uint32_t *row = g->fb + py * M0_W;
        if (py >= iy0 && py < iy1 && sx0 < sx1) {
            for (int px = x0; px < sx0; px++) {
                float fx = (float)px + 0.5f;
                float r = top ? r_tl : r_bl;
                float d = sdf_rrect(fx, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
            fill_span_u32(row, sx0, sx1, color, a8);
            for (int px = sx1; px < x1; px++) {
                float fx = (float)px + 0.5f;
                float r = top ? r_tr : r_br;
                float d = sdf_rrect(fx, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else if (py >= top_solid_y && py < bot_solid_y) {
            int lx = top ? tx0 : bx0;
            int rx = top ? tx1 : bx1;
            if (lx < rx) {
                for (int px = x0; px < lx; px++) {
                    float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, top ? r_tl : r_bl);
                    if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                }
                fill_span_u32(row, lx, rx, color, a8);
                for (int px = rx; px < x1; px++) {
                    float d = sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, top ? r_tr : r_br);
                    if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                }
                continue;
            }
            for (int px = x0; px < x1; px++) {
                float fx = (float)px + 0.5f;
                float r = (fx < cx) ? (top ? r_tl : r_bl) : (top ? r_tr : r_br);
                float d = sdf_rrect(fx, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else {
            for (int px = x0; px < x1; px++) {
                float fx = (float)px + 0.5f;
                float r = (fx < cx) ? (top ? r_tl : r_bl) : (top ? r_tr : r_br);
                float d = sdf_rrect(fx, fy, cx, cy, hx, hy, r);
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_gfx_stroke_rrect(m0_gfx *g, float x, float y, float w, float h, float r, float thickness, uint32_t color) {
    if (w <= 0.0f || h <= 0.0f || thickness <= 0.0f || ((color >> 24) & 0xFFu) == 0) return;
    float max_r = (w < h ? w : h) * 0.5f;
    if (r > max_r) r = max_r;
    if (r < 0.0f) r = 0.0f;

    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float hx = w * 0.5f;
    float hy = h * 0.5f;
    float half_t = thickness * 0.5f;

    int x0 = clampi((int)floorf(x - thickness) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(y - thickness) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(x + w + thickness) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(y + h + thickness) + 1, g->clip_y0, g->clip_y1);
    /* Skip the empty interior box completely (~90% fewer pixels evaluated!) */
    int ix0 = (int)ceilf(x + thickness + 1.5f);
    int ix1 = (int)floorf(x + w - thickness - 1.5f);
    int iy0 = (int)ceilf(y + r + 0.6f);
    int iy1 = (int)floorf(y + h - r - 0.6f);

    for (int py = y0; py < y1; py++) {
        float fy = (float)py + 0.5f;
        bool skip_mid = (py >= iy0 && py < iy1 && ix0 < ix1);
        if (skip_mid) {
            int lx1 = (ix0 < x1) ? ix0 : x1;
            int rx0 = (ix1 > x0) ? ix1 : x0;
            for (int px = x0; px < lx1; px++) {
                float d = fabsf(sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r) + half_t) - half_t;
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
            for (int px = rx0; px < x1; px++) {
                float d = fabsf(sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r) + half_t) - half_t;
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else {
            for (int px = x0; px < x1; px++) {
                float d = fabsf(sdf_rrect((float)px + 0.5f, fy, cx, cy, hx, hy, r) + half_t) - half_t;
                if (d < 0.6f) blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_gfx_fill_circle(m0_gfx *g, float cx, float cy, float r, uint32_t color) {
    if (r <= 0.0f || ((color >> 24) & 0xFFu) == 0) return;
    int x0 = clampi((int)floorf(cx - r) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - r) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(cx + r) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(cy + r) + 1, g->clip_y0, g->clip_y1);

    for (int py = y0; py < y1; py++) {
        float dy = (float)py + 0.5f - cy;
        for (int px = x0; px < x1; px++) {
            float dx = (float)px + 0.5f - cx;
            float d = sqrtf(dx * dx + dy * dy) - r;
            if (d < 0.6f) {
                float cov = clampf(0.5f - d, 0.0f, 1.0f);
                blend_at(g, px, py, color, cov);
            }
        }
    }
}

void m0_gfx_fill_wavy_track(m0_gfx *g,
                            float x0,
                            float x1,
                            float cy,
                            float thickness,
                            float amp,
                            float wavelength,
                            float phase,
                            uint32_t color) {
    if (x1 <= x0 || thickness <= 0.0f || ((color >> 24) & 0xFFu) == 0) return;
    float half_t = thickness * 0.5f;
    if (amp < 0.04f || wavelength < 4.0f) {
        m0_gfx_fill_rrect(g, x0, cy - half_t, x1 - x0, thickness, half_t, color);
        return;
    }

    const float k = 6.28318530718f / wavelength;
    float u_start = x0 + half_t;
    float u_end = x1 - half_t;
    if (u_end < u_start) {
        float mid = 0.5f * (x0 + x1);
        u_start = mid;
        u_end = mid;
    }

    int ix0 = clampi((int)floorf(x0 - 1.5f), g->clip_x0, g->clip_x1);
    int ix1 = clampi((int)ceilf(x1 + 1.5f), g->clip_x0, g->clip_x1);
    if (ix1 <= ix0) return;

    /* Precompute per-column sine y & normal slope factor (1 trig/sqrt per column vs ~120 per pixel!). */
    float y_col[M0_W];
    float inv_sec[M0_W];
    for (int px = ix0; px < ix1; px++) {
        float fx = (float)px + 0.5f;
        float u = clampf(fx, u_start, u_end);
        float arg = k * (u - x0) - phase;
        float s = sinf(arg);
        float c = cosf(arg);
        y_col[px] = cy + amp * s;
        float dy_dx = amp * k * c;
        inv_sec[px] = 1.0f / sqrtf(1.0f + dy_dx * dy_dx);
    }

    float y_end0 = cy + amp * sinf(k * (u_start - x0) - phase);
    float y_end1 = cy + amp * sinf(k * (u_end - x0) - phase);
    float r_aa = half_t + 1.5f;
    float r_aa_cap = half_t + 1.5f;

    for (int px = ix0; px < ix1; px++) {
        float fx = (float)px + 0.5f;
        if (fx < u_start || fx > u_end) {
            float ex = (fx < u_start) ? u_start : u_end;
            float ey = (fx < u_start) ? y_end0 : y_end1;
            float dx = fx - ex;
            if (fabsf(dx) > r_aa_cap) continue;
            int iy0 = clampi((int)floorf(ey - r_aa_cap), g->clip_y0, g->clip_y1);
            int iy1 = clampi((int)ceilf(ey + r_aa_cap), g->clip_y0, g->clip_y1);
            for (int py = iy0; py < iy1; py++) {
                float dy = ((float)py + 0.5f) - ey;
                float d = sqrtf(dx * dx + dy * dy) - half_t;
                if (d < 0.6f) {
                    blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                }
            }
        } else {
            float yc = y_col[px];
            float isec = inv_sec[px];
            float span = r_aa / isec;
            if (span > amp + r_aa) span = amp + r_aa;
            int iy0 = clampi((int)floorf(yc - span), g->clip_y0, g->clip_y1);
            int iy1 = clampi((int)ceilf(yc + span), g->clip_y0, g->clip_y1);
            for (int py = iy0; py < iy1; py++) {
                float d = fabsf(((float)py + 0.5f) - yc) * isec - half_t;
                if (d < 0.6f) {
                    blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                }
            }
        }
    }
}

void m0_gfx_fill_morph_cookie(m0_gfx *g,
                              float cx,
                              float cy,
                              float rect_w,
                              float rect_h,
                              float rect_r,
                              float cookie_r,
                              int lobes,
                              float lobe_amp,
                              float rot_rad,
                              float morph_t,
                              uint32_t color) {
    uint32_t a8 = (color >> 24) & 0xFFu;
    if (a8 == 0) return;
    float m = clampf(morph_t, -0.08f, 1.08f);
    float hx = rect_w * 0.5f;
    float hy = rect_h * 0.5f;

    /* Fast path: paused state (pure rounded rectangle, zero trig/sqrt per pixel) */
    if (m <= 0.001f && m >= -0.001f) {
        m0_gfx_fill_rrect(g, cx - hx, cy - hy, rect_w, rect_h, rect_r, color);
        return;
    }

    float max_ext_x = (hx > (cookie_r + lobe_amp)) ? hx : (cookie_r + lobe_amp);
    float max_ext_y = (hy > (cookie_r + lobe_amp)) ? hy : (cookie_r + lobe_amp);

    int x0 = clampi((int)floorf(cx - max_ext_x - 3.0f), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - max_ext_y - 3.0f), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(cx + max_ext_x + 3.0f), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(cy + max_ext_y + 3.0f), g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;

    float flobes = (float)lobes;
    bool pure_cookie = (m >= 0.999f && m <= 1.001f);
    bool fast_8lobe = (lobes == 8);
    float cr8 = fast_8lobe ? cosf(8.0f * rot_rad) : 0.0f;
    float sr8 = fast_8lobe ? sinf(8.0f * rot_rad) : 0.0f;

    /* Fast path: settled playing state (pure cookie).
     * Fill interior circle with solid integer span (skips ~75% pixels);
     * on the thin AA rim, compute cos/sin(8*(theta-rot)) algebraically with ZERO atan2f/sinf/cosf! */
    if (pure_cookie) {
        float r_in = cookie_r - lobe_amp - 1.5f;
        if (r_in < 0.0f) r_in = 0.0f;
        float r_out = cookie_r + lobe_amp + 1.5f;
        float r_in2 = r_in * r_in;
        float r_out2 = r_out * r_out;
        float amp_lobes = lobe_amp * flobes;

        for (int py = y0; py < y1; py++) {
            float dy = ((float)py + 0.5f) - cy;
            float dy2 = dy * dy;
            if (dy2 >= r_out2) continue;
            float out_dx = sqrtf(r_out2 - dy2);
            int rx0 = clampi((int)floorf(cx - out_dx) - 1, x0, x1);
            int rx1 = clampi((int)ceilf(cx + out_dx) + 1, x0, x1);
            if (rx0 >= rx1) continue;

            int ix0 = rx1, ix1 = rx0;
            if (dy2 < r_in2) {
                float in_dx = sqrtf(r_in2 - dy2);
                ix0 = clampi((int)ceilf(cx - in_dx), rx0, rx1);
                ix1 = clampi((int)floorf(cx + in_dx), ix0, rx1);
                if (ix0 < ix1) {
                    fill_span_u32(g->fb + py * M0_W, ix0, ix1, color, a8);
                }
            }
            for (int seg = 0; seg < 2; seg++) {
                int sx = (seg == 0) ? rx0 : ((ix0 < ix1) ? ix1 : rx1);
                int ex = (seg == 0) ? ((ix0 < ix1) ? ix0 : rx1) : rx1;
                for (int px = sx; px < ex; px++) {
                    float dx = ((float)px + 0.5f) - cx;
                    float r2 = dx * dx + dy2;
                    if (r2 >= r_out2) continue;
                    float rad = sqrtf(r2);
                    float c_na, s_na;
                    if (fast_8lobe && rad > 1e-4f) {
                        float inv_r = 1.0f / rad;
                        float c1 = dx * inv_r;
                        float s1 = dy * inv_r;
                        float c2 = c1 * c1 - s1 * s1;
                        float s2 = 2.0f * c1 * s1;
                        float c4 = c2 * c2 - s2 * s2;
                        float s4 = 2.0f * c2 * s2;
                        float c8 = c4 * c4 - s4 * s4;
                        float s8 = 2.0f * c4 * s4;
                        c_na = c8 * cr8 + s8 * sr8;
                        s_na = s8 * cr8 - c8 * sr8;
                    } else {
                        float ang = atan2f(dy, dx) - rot_rad;
                        c_na = cosf(flobes * ang);
                        s_na = sinf(flobes * ang);
                    }
                    float f = rad - (cookie_r + lobe_amp * c_na);
                    float dr_dth = -amp_lobes * s_na;
                    float grad = sqrtf(1.0f + (dr_dth * dr_dth) / (r2 + 9.0f));
                    float d = f / grad;
                    if (d < 0.6f) {
                        blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                    }
                }
            }
        }
        return;
    }

    float amp_lobes = lobe_amp * flobes;
    float r_solid = (cookie_r - lobe_amp < (hx < hy ? hx : hy)) ? (cookie_r - lobe_amp) : (hx < hy ? hx : hy);
    r_solid -= 1.8f;
    float r_solid2 = (r_solid > 0.0f) ? (r_solid * r_solid) : 0.0f;

    for (int py = y0; py < y1; py++) {
        float fy = (float)py + 0.5f;
        float dy = fy - cy;
        float dy2 = dy * dy;
        for (int px = x0; px < x1; px++) {
            float fx = (float)px + 0.5f;
            float dx = fx - cx;
            float r2 = dx * dx + dy2;
            if (r_solid2 > 0.0f && r2 <= r_solid2) {
                g->fb[py * M0_W + px] = blend_pixel(g->fb[py * M0_W + px], color, (uint8_t)a8);
                continue;
            }

            float d_rect = sdf_rrect(fx, fy, cx, cy, hx, hy, rect_r);
            float rad = sqrtf(r2);
            float c_na, s_na;
            if (fast_8lobe && rad > 1e-4f) {
                float inv_r = 1.0f / rad;
                float c1 = dx * inv_r;
                float s1 = dy * inv_r;
                float c2 = c1 * c1 - s1 * s1;
                float s2 = 2.0f * c1 * s1;
                float c4 = c2 * c2 - s2 * s2;
                float s4 = 2.0f * c2 * s2;
                float c8 = c4 * c4 - s4 * s4;
                float s8 = 2.0f * c4 * s4;
                c_na = c8 * cr8 + s8 * sr8;
                s_na = s8 * cr8 - c8 * sr8;
            } else {
                float ang = atan2f(dy, dx) - rot_rad;
                c_na = cosf(flobes * ang);
                s_na = sinf(flobes * ang);
            }
            float f = rad - (cookie_r + lobe_amp * c_na);
            float dr_dth = -amp_lobes * s_na;
            float grad = sqrtf(1.0f + (dr_dth * dr_dth) / (r2 + 9.0f));
            float d_cookie = f / grad;

            float d = lerpf(d_rect, d_cookie, m);
            if (d < 0.6f) {
                blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_gfx_fill_line_aa(m0_gfx *g, float x0, float y0, float x1, float y1, float thickness, uint32_t color) {
    uint32_t a8 = (color >> 24) & 0xFFu;
    if (thickness <= 0.0f || a8 == 0) return;
    float r = thickness * 0.5f;
    float bx0 = (x0 < x1 ? x0 : x1) - r - 1.5f;
    float by0 = (y0 < y1 ? y0 : y1) - r - 1.5f;
    float bx1 = (x0 > x1 ? x0 : x1) + r + 1.5f;
    float by1 = (y0 > y1 ? y0 : y1) + r + 1.5f;

    int ix0 = clampi((int)floorf(bx0), g->clip_x0, g->clip_x1);
    int iy0 = clampi((int)floorf(by0), g->clip_y0, g->clip_y1);
    int ix1 = clampi((int)ceilf(bx1), g->clip_x0, g->clip_x1);
    int iy1 = clampi((int)ceilf(by1), g->clip_y0, g->clip_y1);
    if (ix0 >= ix1 || iy0 >= iy1) return;

    float vx = x1 - x0;
    float vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    float inv_len2 = (len2 > 1e-5f) ? (1.0f / len2) : 0.0f;
    float r_out = r + 0.6f;
    float r_out2 = r_out * r_out;
    float r_in = r - 0.5f;
    float r_in2 = (r_in > 0.0f) ? (r_in * r_in) : -1.0f;

    for (int py = iy0; py < iy1; py++) {
        float fy = (float)py + 0.5f;
        float py_y0 = fy - y0;
        uint32_t *row = g->fb + py * M0_W;
        for (int px = ix0; px < ix1; px++) {
            float fx = (float)px + 0.5f;
            float t = (inv_len2 > 0.0f) ? clampf(((fx - x0) * vx + py_y0 * vy) * inv_len2, 0.0f, 1.0f) : 0.0f;
            float dx = fx - (x0 + vx * t);
            float dy = fy - (y0 + vy * t);
            float d2 = dx * dx + dy * dy;
            if (d2 >= r_out2) continue;
            if (d2 <= r_in2) {
                row[px] = blend_pixel(row[px], color, (uint8_t)a8);
            } else {
                float d = sqrtf(d2) - r;
                if (d < 0.6f) {
                    blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
                }
            }
        }
    }
}

void m0_gfx_fill_tri_aa(m0_gfx *g, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t color) {
    uint32_t a8 = (color >> 24) & 0xFFu;
    if (a8 == 0) return;
    /* Ensure consistent winding (clockwise in screen coords). */
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabsf(area) < 1e-4f) return;
    if (area < 0.0f) {
        float tx = x1, ty = y1;
        x1 = x2; y1 = y2;
        x2 = tx; y2 = ty;
    }

    /* Precompute 3 edge unit normals ONCE (eliminates 3x sqrtf per pixel!) */
    float e0x = x1 - x0, e0y = y1 - y0, l0 = sqrtf(e0x * e0x + e0y * e0y);
    float e1x = x2 - x1, e1y = y2 - y1, l1 = sqrtf(e1x * e1x + e1y * e1y);
    float e2x = x0 - x2, e2y = y0 - y2, l2 = sqrtf(e2x * e2x + e2y * e2y);
    if (l0 < 1e-5f || l1 < 1e-5f || l2 < 1e-5f) return;
    float nx0 = e0y / l0, ny0 = -e0x / l0;
    float nx1 = e1y / l1, ny1 = -e1x / l1;
    float nx2 = e2y / l2, ny2 = -e2x / l2;

    float minx = x0; if (x1 < minx) minx = x1; if (x2 < minx) minx = x2;
    float maxx = x0; if (x1 > maxx) maxx = x1; if (x2 > maxx) maxx = x2;
    float miny = y0; if (y1 < miny) miny = y1; if (y2 < miny) miny = y2;
    float maxy = y0; if (y1 > maxy) maxy = y1; if (y2 > maxy) maxy = y2;

    int ix0 = clampi((int)floorf(minx) - 1, g->clip_x0, g->clip_x1);
    int iy0 = clampi((int)floorf(miny) - 1, g->clip_y0, g->clip_y1);
    int ix1 = clampi((int)ceilf(maxx) + 1, g->clip_x0, g->clip_x1);
    int iy1 = clampi((int)ceilf(maxy) + 1, g->clip_y0, g->clip_y1);

    for (int py = iy0; py < iy1; py++) {
        float fy = (float)py + 0.5f;
        float row_d0 = (fy - y0) * ny0;
        float row_d1 = (fy - y1) * ny1;
        float row_d2 = (fy - y2) * ny2;
        uint32_t *row = g->fb + py * M0_W;
        for (int px = ix0; px < ix1; px++) {
            float fx = (float)px + 0.5f;
            float d0 = (fx - x0) * nx0 + row_d0;
            float d1 = (fx - x1) * nx1 + row_d1;
            float d2 = (fx - x2) * nx2 + row_d2;
            float d = d0;
            if (d1 > d) d = d1;
            if (d2 > d) d = d2;
            if (d <= -0.5f) {
                row[px] = blend_pixel(row[px], color, (uint8_t)a8);
            } else if (d < 0.6f) {
                blend_at(g, px, py, color, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_gfx_fill_radial_glow(m0_gfx *g, float cx, float cy, float radius, uint32_t rgb_color, float max_alpha) {
    if (radius <= 1.0f || max_alpha <= 0.001f) return;
    int x0 = clampi((int)floorf(cx - radius), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - radius), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(cx + radius), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(cy + radius), g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;

    uint32_t col = 0xFF000000u | (rgb_color & 0x00FFFFFFu);
    uint32_t cr = (col >> 16) & 0xFFu;
    uint32_t cg = (col >> 8) & 0xFFu;
    uint32_t cb = col & 0xFFu;
    int32_t max_a = (int32_t)(clampf(max_alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    if (max_a <= 0) return;
    float inv_r2 = 1.0f / (radius * radius);
    for (int py = y0; py < y1; py++) {
        float dy = (float)py + 0.5f - cy;
        float dy2 = dy * dy;
        float rem = radius * radius - dy2;
        if (rem <= 0.0f) continue;
        uint32_t *row = g->fb + py * M0_W;
        for (int px = x0; px < x1; px++) {
            float dx = (float)px + 0.5f - cx;
            float d2 = (dx * dx + dy2) * inv_r2;
            if (d2 < 1.0f) {
                /* Zero sqrtf: smooth quadratic radial falloff in integer blend */
                float f = 1.0f - d2;
                uint32_t a8 = (uint32_t)(f * f * (float)max_a + 0.5f);
                if (a8 == 0) continue;
                uint32_t ia = 255u - a8;
                uint32_t dst = row[px];
                uint32_t r = m0_div255(cr * a8 + ((dst >> 16) & 0xFFu) * ia);
                uint32_t gr = m0_div255(cg * a8 + ((dst >> 8) & 0xFFu) * ia);
                uint32_t b = m0_div255(cb * a8 + (dst & 0xFFu) * ia);
                row[px] = 0xFF000000u | (r << 16) | (gr << 8) | b;
            }
        }
    }
}

void m0_gfx_fill_vfade(m0_gfx *g, float x, float y, float w, float h, uint32_t rgb_color, float a_top, float a_bot) {
    if (w <= 0.0f || h <= 0.5f) return;
    int x0 = clampi((int)floorf(x), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(y), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(x + w), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(y + h), g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;
    uint32_t col = 0xFF000000u | (rgb_color & 0x00FFFFFFu);
    float inv_h = 1.0f / h;
    for (int py = y0; py < y1; py++) {
        float t = clampf(((float)py + 0.5f - y) * inv_h, 0.0f, 1.0f);
        float a = lerpf(a_top, a_bot, t);
        uint32_t a8 = (uint32_t)(clampf(a, 0.0f, 1.0f) * 255.0f + 0.5f);
        if (a8 == 0) continue;
        fill_span_u32(g->fb + py * M0_W, x0, x1, col, a8);
    }
}

void m0_gfx_draw_shadow_rrect(m0_gfx *g, float x, float y, float w, float h, float r, float spread, float off_y, float max_alpha) {
    if (spread <= 0.5f || max_alpha <= 0.001f) return;
    float cx = x + w * 0.5f;
    float cy = y + off_y + h * 0.5f;
    float hx = w * 0.5f;
    float hy = h * 0.5f;

    int x0 = clampi((int)floorf(x - spread), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(y + off_y - spread), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(x + w + spread), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(y + off_y + h + spread), g->clip_y0, g->clip_y1);

    for (int py = y0; py < y1; py++) {
        float fy = (float)py + 0.5f;
        for (int px = x0; px < x1; px++) {
            float fx = (float)px + 0.5f;
            float d = sdf_rrect(fx, fy, cx, cy, hx, hy, r);
            if (d < spread) {
                float t = clampf(1.0f - (d > 0.0f ? d / spread : 0.0f), 0.0f, 1.0f);
                float a = t * t * max_alpha;
                blend_at(g, px, py, 0xFF000000u, a);
            }
        }
    }
}

static uint32_t sample_bilinear(const uint32_t *src, int w, int h, float u, float v) {
    float sx = clampf(u * (float)(w - 1), 0.0f, (float)(w - 1));
    float sy = clampf(v * (float)(h - 1), 0.0f, (float)(h - 1));
    int x0 = (int)sx;
    int y0 = (int)sy;
    int x1 = (x0 + 1 < w) ? x0 + 1 : x0;
    int y1 = (y0 + 1 < h) ? y0 + 1 : y0;
    float fx = sx - (float)x0;
    float fy = sy - (float)y0;

    uint32_t c00 = src[y0 * w + x0];
    uint32_t c10 = src[y0 * w + x1];
    uint32_t c01 = src[y1 * w + x0];
    uint32_t c11 = src[y1 * w + x1];

    float w00 = (1.0f - fx) * (1.0f - fy);
    float w10 = fx * (1.0f - fy);
    float w01 = (1.0f - fx) * fy;
    float w11 = fx * fy;

    uint32_t r = (uint32_t)(((c00 >> 16) & 0xFFu) * w00 + ((c10 >> 16) & 0xFFu) * w10 +
                            ((c01 >> 16) & 0xFFu) * w01 + ((c11 >> 16) & 0xFFu) * w11 + 0.5f);
    uint32_t g = (uint32_t)(((c00 >> 8) & 0xFFu) * w00 + ((c10 >> 8) & 0xFFu) * w10 +
                            ((c01 >> 8) & 0xFFu) * w01 + ((c11 >> 8) & 0xFFu) * w11 + 0.5f);
    uint32_t b = (uint32_t)((c00 & 0xFFu) * w00 + (c10 & 0xFFu) * w10 +
                            (c01 & 0xFFu) * w01 + (c11 & 0xFFu) * w11 + 0.5f);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void m0_gfx_blit_rrect_scaled(m0_gfx *g,
                              const uint32_t *src,
                              int src_w,
                              int src_h,
                              float dst_x,
                              float dst_y,
                              float dst_w,
                              float dst_h,
                              float dst_r,
                              float alpha,
                              bool specular_rim) {
    if (!src || dst_w <= 1.0f || dst_h <= 1.0f || alpha <= 0.004f) return;
    alpha = clampf(alpha, 0.0f, 1.0f);

    /* Fast path: unrounded axis-aligned blit (full-screen cover backgrounds on X1000E).
     * Pure integer Q16 fixed-point bilinear sampling: zero sqrtf/sdf_rrect/float per pixel. */
    if (dst_r <= 0.01f && !specular_rim && src_w >= 2 && src_h >= 2) {
        int x0 = clampi((int)floorf(dst_x + 0.5f), g->clip_x0, g->clip_x1);
        int y0 = clampi((int)floorf(dst_y + 0.5f), g->clip_y0, g->clip_y1);
        int x1 = clampi((int)floorf(dst_x + dst_w + 0.5f), g->clip_x0, g->clip_x1);
        int y1 = clampi((int)floorf(dst_y + dst_h + 0.5f), g->clip_y0, g->clip_y1);
        if (x0 >= x1 || y0 >= y1) return;
        int32_t max_sx = (src_w - 1) << 16;
        int32_t max_sy = (src_h - 1) << 16;
        int32_t step_x = (int32_t)((double)max_sx / (double)dst_w);
        int32_t step_y = (int32_t)((double)max_sy / (double)dst_h);
        uint32_t a8 = (uint32_t)(alpha * 255.0f + 0.5f);
        uint32_t inv_a = 255u - a8;
        int32_t base_sx = (int32_t)((((double)x0 + 0.5 - (double)dst_x) / (double)dst_w) * (double)max_sx);
        int32_t sy = (int32_t)((((double)y0 + 0.5 - (double)dst_y) / (double)dst_h) * (double)max_sy);
        for (int py = y0; py < y1; py++, sy += step_y) {
            int32_t csy = (sy < 0) ? 0 : ((sy > max_sy) ? max_sy : sy);
            int iy = csy >> 16;
            int iy1 = (iy + 1 < src_h) ? (iy + 1) : iy;
            uint32_t fy = (uint32_t)((csy >> 8) & 0xFF);
            uint32_t ify = 256u - fy;
            const uint32_t *srow0 = src + iy * src_w;
            const uint32_t *srow1 = src + iy1 * src_w;
            uint32_t *drow = g->fb + py * M0_W;
            int32_t sx = base_sx;
            if (a8 >= 254u) {
                for (int px = x0; px < x1; px++, sx += step_x) {
                    int32_t csx = (sx < 0) ? 0 : ((sx > max_sx) ? max_sx : sx);
                    int ix = csx >> 16;
                    int ix1 = (ix + 1 < src_w) ? (ix + 1) : ix;
                    uint32_t fx = (uint32_t)((csx >> 8) & 0xFF);
                    uint32_t ifx = 256u - fx;
                    uint32_t w00 = ifx * ify, w10 = fx * ify, w01 = ifx * fy, w11 = fx * fy;
                    uint32_t c00 = srow0[ix], c10 = srow0[ix1], c01 = srow1[ix], c11 = srow1[ix1];
                    uint32_t r = (((c00 >> 16) & 0xFFu) * w00 + ((c10 >> 16) & 0xFFu) * w10 +
                                  ((c01 >> 16) & 0xFFu) * w01 + ((c11 >> 16) & 0xFFu) * w11) >> 16;
                    uint32_t gr = (((c00 >> 8) & 0xFFu) * w00 + ((c10 >> 8) & 0xFFu) * w10 +
                                   ((c01 >> 8) & 0xFFu) * w01 + ((c11 >> 8) & 0xFFu) * w11) >> 16;
                    uint32_t b = ((c00 & 0xFFu) * w00 + (c10 & 0xFFu) * w10 +
                                  (c01 & 0xFFu) * w01 + (c11 & 0xFFu) * w11) >> 16;
                    drow[px] = 0xFF000000u | (r << 16) | (gr << 8) | b;
                }
            } else {
                for (int px = x0; px < x1; px++, sx += step_x) {
                    int32_t csx = (sx < 0) ? 0 : ((sx > max_sx) ? max_sx : sx);
                    int ix = csx >> 16;
                    int ix1 = (ix + 1 < src_w) ? (ix + 1) : ix;
                    uint32_t fx = (uint32_t)((csx >> 8) & 0xFF);
                    uint32_t ifx = 256u - fx;
                    uint32_t w00 = ifx * ify, w10 = fx * ify, w01 = ifx * fy, w11 = fx * fy;
                    uint32_t c00 = srow0[ix], c10 = srow0[ix1], c01 = srow1[ix], c11 = srow1[ix1];
                    uint32_t r = (((c00 >> 16) & 0xFFu) * w00 + ((c10 >> 16) & 0xFFu) * w10 +
                                  ((c01 >> 16) & 0xFFu) * w01 + ((c11 >> 16) & 0xFFu) * w11) >> 16;
                    uint32_t gr = (((c00 >> 8) & 0xFFu) * w00 + ((c10 >> 8) & 0xFFu) * w10 +
                                   ((c01 >> 8) & 0xFFu) * w01 + ((c11 >> 8) & 0xFFu) * w11) >> 16;
                    uint32_t b = ((c00 & 0xFFu) * w00 + (c10 & 0xFFu) * w10 +
                                  (c01 & 0xFFu) * w01 + (c11 & 0xFFu) * w11) >> 16;
                    uint32_t dst = drow[px];
                    uint32_t dr = m0_div255(r * a8 + ((dst >> 16) & 0xFFu) * inv_a);
                    uint32_t dg = m0_div255(gr * a8 + ((dst >> 8) & 0xFFu) * inv_a);
                    uint32_t db = m0_div255(b * a8 + (dst & 0xFFu) * inv_a);
                    drow[px] = 0xFF000000u | (dr << 16) | (dg << 8) | db;
                }
            }
        }
        return;
    }

    float max_r = (dst_w < dst_h ? dst_w : dst_h) * 0.5f;
    if (dst_r > max_r) dst_r = max_r;

    float cx = dst_x + dst_w * 0.5f;
    float cy = dst_y + dst_h * 0.5f;
    float hx = dst_w * 0.5f;
    float hy = dst_h * 0.5f;

    int x0 = clampi((int)floorf(dst_x) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(dst_y) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(dst_x + dst_w) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(dst_y + dst_h) + 1, g->clip_y0, g->clip_y1);
    if (x0 >= x1 || y0 >= y1) return;

    /* Fast Q16 integer sampling + skip SDF inside the straight interior of rounded thumbnails */
    int32_t max_sx = (src_w - 1) << 16;
    int32_t max_sy = (src_h - 1) << 16;
    int32_t step_x = (int32_t)((double)max_sx / (double)dst_w);
    int32_t step_y = (int32_t)((double)max_sy / (double)dst_h);
    int32_t base_sx = (int32_t)((((double)x0 + 0.5 - (double)dst_x) / (double)dst_w) * (double)max_sx);
    int32_t sy = (int32_t)((((double)y0 + 0.5 - (double)dst_y) / (double)dst_h) * (double)max_sy);
    uint32_t a8 = (uint32_t)(alpha * 255.0f + 0.5f);
    uint32_t inv_a = 255u - a8;
    int iy0 = (int)ceilf(dst_y + dst_r + 0.6f);
    int iy1 = (int)floorf(dst_y + dst_h - dst_r - 0.6f);
    int sx0 = (int)ceilf(dst_x + (specular_rim ? 1.5f : 0.6f));
    int sx1 = (int)floorf(dst_x + dst_w - (specular_rim ? 1.5f : 0.6f));
    int ix0 = (int)ceilf(dst_x + dst_r + 0.6f);
    int ix1 = (int)floorf(dst_x + dst_w - dst_r - 0.6f);

    for (int py = y0; py < y1; py++, sy += step_y) {
        float fy = (float)py + 0.5f;
        float v = (fy - dst_y) / dst_h;
        int32_t csy = (sy < 0) ? 0 : ((sy > max_sy) ? max_sy : sy);
        int iy = csy >> 16;
        int iy1s = (iy + 1 < src_h) ? (iy + 1) : iy;
        uint32_t fyf = (uint32_t)((csy >> 8) & 0xFF);
        uint32_t ifyf = 256u - fyf;
        const uint32_t *srow0 = src + iy * src_w;
        const uint32_t *srow1 = src + iy1s * src_w;
        uint32_t *drow = g->fb + py * M0_W;
        int32_t sx = base_sx;
        int mid_x0 = (py >= iy0 && py < iy1) ? sx0 : ix0;
        int mid_x1 = (py >= iy0 && py < iy1) ? sx1 : ix1;
        bool has_mid = (!specular_rim && mid_x0 < mid_x1 &&
                        py >= (int)ceilf(dst_y + 0.6f) && py < (int)floorf(dst_y + dst_h - 0.6f));
        for (int px = x0; px < x1; px++, sx += step_x) {
            int32_t csx = (sx < 0) ? 0 : ((sx > max_sx) ? max_sx : sx);
            int ix = csx >> 16;
            int ix1s = (ix + 1 < src_w) ? (ix + 1) : ix;
            uint32_t fx = (uint32_t)((csx >> 8) & 0xFF);
            uint32_t ifx = 256u - fx;
            uint32_t w00 = ifx * ifyf, w10 = fx * ifyf, w01 = ifx * fyf, w11 = fx * fyf;
            uint32_t c00 = srow0[ix], c10 = srow0[ix1s], c01 = srow1[ix], c11 = srow1[ix1s];
            uint32_t r = (((c00 >> 16) & 0xFFu) * w00 + ((c10 >> 16) & 0xFFu) * w10 +
                          ((c01 >> 16) & 0xFFu) * w01 + ((c11 >> 16) & 0xFFu) * w11) >> 16;
            uint32_t gr = (((c00 >> 8) & 0xFFu) * w00 + ((c10 >> 8) & 0xFFu) * w10 +
                           ((c01 >> 8) & 0xFFu) * w01 + ((c11 >> 8) & 0xFFu) * w11) >> 16;
            uint32_t b = ((c00 & 0xFFu) * w00 + (c10 & 0xFFu) * w10 +
                          (c01 & 0xFFu) * w01 + (c11 & 0xFFu) * w11) >> 16;
            if (has_mid && px >= mid_x0 && px < mid_x1) {
                if (a8 >= 254u) {
                    drow[px] = 0xFF000000u | (r << 16) | (gr << 8) | b;
                } else {
                    uint32_t dst = drow[px];
                    drow[px] = 0xFF000000u |
                               (m0_div255(r * a8 + ((dst >> 16) & 0xFFu) * inv_a) << 16) |
                               (m0_div255(gr * a8 + ((dst >> 8) & 0xFFu) * inv_a) << 8) |
                               m0_div255(b * a8 + (dst & 0xFFu) * inv_a);
                }
                continue;
            }
            float fxf = (float)px + 0.5f;
            float d = sdf_rrect(fxf, fy, cx, cy, hx, hy, dst_r);
            if (d < 0.6f) {
                uint32_t col = 0xFF000000u | (r << 16) | (gr << 8) | b;
                if (specular_rim && d > -1.35f && d < 0.1f) {
                    float rim = clampf(1.0f - fabsf(d + 0.55f) / 0.8f, 0.0f, 1.0f);
                    float top_boost = (v < 0.35f) ? 1.4f : 0.85f;
                    col = blend_pixel(col, 0xFFFFFFFFu, (uint8_t)(rim * 34.0f * top_boost));
                }
                uint32_t ca8 = (uint32_t)(clampf(0.5f - d, 0.0f, 1.0f) * alpha * 255.0f + 0.5f);
                if (ca8 > 0) drow[px] = blend_pixel(drow[px], col, (uint8_t)ca8);
            }
        }
    }
}

void m0_gfx_blit_rrect_feathered_x(m0_gfx *g,
                                   const uint32_t *src,
                                   int src_w,
                                   int src_h,
                                   float dst_x,
                                   float dst_y,
                                   float dst_w,
                                   float dst_h,
                                   float dst_r,
                                   float alpha,
                                   float edge_x0,
                                   float edge_x1,
                                   float feather_w) {
    if (!src || dst_w <= 1.0f || dst_h <= 1.0f || alpha <= 0.004f) return;
    alpha = clampf(alpha, 0.0f, 1.0f);
    if (feather_w < 1.0f) feather_w = 1.0f;
    float max_r = (dst_w < dst_h ? dst_w : dst_h) * 0.5f;
    if (dst_r > max_r) dst_r = max_r;

    float cx = dst_x + dst_w * 0.5f;
    float cy = dst_y + dst_h * 0.5f;
    float hx = dst_w * 0.5f;
    float hy = dst_h * 0.5f;

    int x0 = clampi((int)floorf(dst_x) - 1, g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(dst_y) - 1, g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(dst_x + dst_w) + 1, g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(dst_y + dst_h) + 1, g->clip_y0, g->clip_y1);
    if (x0 < (int)floorf(edge_x0)) x0 = (int)floorf(edge_x0);
    if (x1 > (int)ceilf(edge_x1)) x1 = (int)ceilf(edge_x1);

    for (int py = y0; py < y1; py++) {
        float fy = (float)py + 0.5f;
        float v = (fy - dst_y) / dst_h;
        for (int px = x0; px < x1; px++) {
            float fx = (float)px + 0.5f;
            float tl = clampf((fx - edge_x0) / feather_w, 0.0f, 1.0f);
            float tr = clampf((edge_x1 - fx) / feather_w, 0.0f, 1.0f);
            float mask = (tl * tl * (3.0f - 2.0f * tl)) * (tr * tr * (3.0f - 2.0f * tr));
            if (mask <= 0.004f) continue;

            float d = sdf_rrect(fx, fy, cx, cy, hx, hy, dst_r);
            if (d < 0.6f) {
                float cov = clampf(0.5f - d, 0.0f, 1.0f) * alpha * mask;
                float u = (fx - dst_x) / dst_w;
                uint32_t col = sample_bilinear(src, src_w, src_h, u, v);
                blend_at(g, px, py, col, cov);
            }
        }
    }
}

void m0_gfx_dim_screen(m0_gfx *g, float brightness) {
    brightness = clampf(brightness, 0.20f, 1.0f);
    if (brightness >= 0.995f) return;
    uint32_t scale = (uint32_t)(brightness * 256.0f + 0.5f);
    for (int i = 0; i < M0_W * M0_H; i++) {
        uint32_t c = g->fb[i];
        uint32_t r = (((c >> 16) & 0xFFu) * scale) >> 8;
        uint32_t gr = (((c >> 8) & 0xFFu) * scale) >> 8;
        uint32_t b = ((c & 0xFFu) * scale) >> 8;
        g->fb[i] = 0xFF000000u | (r << 16) | (gr << 8) | b;
    }
}

void m0_gfx_convert_to_rgb565(m0_gfx *g) {
    const uint32_t *src = g->fb;
    uint16_t *dst = g->fb565;
    for (int i = 0; i < M0_W * M0_H; i++) {
        uint32_t c = src[i];
        dst[i] = (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
    }
    g->dirty_y0 = 0;
    g->dirty_y1 = M0_H;
}

void m0_gfx_dim_and_convert_rgb565(m0_gfx *g, float brightness) {
    brightness = clampf(brightness, 0.20f, 1.0f);
    if (brightness >= 0.995f) {
        m0_gfx_convert_to_rgb565(g);
        return;
    }
    uint32_t scale = (uint32_t)(brightness * 256.0f + 0.5f);
    uint32_t *fb = g->fb;
    uint16_t *dst = g->fb565;
    for (int i = 0; i < M0_W * M0_H; i++) {
        uint32_t c = fb[i];
        uint32_t r = (((c >> 16) & 0xFFu) * scale) >> 8;
        uint32_t gr = (((c >> 8) & 0xFFu) * scale) >> 8;
        uint32_t b = ((c & 0xFFu) * scale) >> 8;
        fb[i] = 0xFF000000u | (r << 16) | (gr << 8) | b;
        dst[i] = (uint16_t)(((r >> 3) << 11) | ((gr >> 2) << 5) | (b >> 3));
    }
    g->dirty_y0 = 0;
    g->dirty_y1 = M0_H;
}

void m0_gfx_dim_and_convert_rgb565_rect(m0_gfx *g, int x0, int y0, int x1, int y1, float brightness) {
    x0 = clampi(x0, 0, M0_W);
    y0 = clampi(y0, 0, M0_H);
    x1 = clampi(x1, 0, M0_W);
    y1 = clampi(y1, 0, M0_H);
    if (x0 >= x1 || y0 >= y1) return;
    if (y0 < g->dirty_y0) g->dirty_y0 = y0;
    if (y1 > g->dirty_y1) g->dirty_y1 = y1;
    brightness = clampf(brightness, 0.20f, 1.0f);
    if (brightness >= 0.995f) {
        for (int py = y0; py < y1; py++) {
            const uint32_t *src = g->fb + py * M0_W;
            uint16_t *dst = g->fb565 + py * M0_W;
            for (int px = x0; px < x1; px++) {
                uint32_t c = src[px];
                dst[px] = (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
            }
        }
        return;
    }
    uint32_t scale = (uint32_t)(brightness * 256.0f + 0.5f);
    for (int py = y0; py < y1; py++) {
        uint32_t *src = g->fb + py * M0_W;
        uint16_t *dst = g->fb565 + py * M0_W;
        for (int px = x0; px < x1; px++) {
            uint32_t c = src[px];
            uint32_t r = (((c >> 16) & 0xFFu) * scale) >> 8;
            uint32_t gr = (((c >> 8) & 0xFFu) * scale) >> 8;
            uint32_t b = ((c & 0xFFu) * scale) >> 8;
            src[px] = 0xFF000000u | (r << 16) | (gr << 8) | b;
            dst[px] = (uint16_t)(((r >> 3) << 11) | ((gr >> 2) << 5) | (b >> 3));
        }
    }
}

/* -------------------- UTF-8 & Glyph Cache -------------------- */

static uint32_t utf8_next(const char **p) {
    const uint8_t *s = (const uint8_t *)(*p);
    if (!s || *s == 0) return 0;
    uint32_t cp = 0;
    if (s[0] < 0x80) {
        cp = s[0];
        *p += 1;
    } else if ((s[0] & 0xE0) == 0xC0 && s[1]) {
        cp = ((uint32_t)(s[0] & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *p += 2;
    } else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
        *p += 3;
    } else if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) {
        cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
             ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
        *p += 4;
    } else {
        cp = '?';
        *p += 1;
    }
    return cp;
}

static inline uint32_t glyph_hash_key(uint32_t cp, uint16_t px_size, uint8_t weight) {
    uint32_t h = cp * 2654435761u;
    h ^= ((uint32_t)px_size * 40503u) ^ ((uint32_t)weight * 2246822519u);
    h ^= h >> 16;
    return h & (M0_GLYPH_HT_SIZE - 1u);
}

static void glyph_ht_rebuild(m0_gfx *g) {
    memset(g->glyph_ht, 0, sizeof(g->glyph_ht));
    for (int i = 0; i < M0_GLYPH_CACHE_CAP; i++) {
        const m0_glyph_slot *s = &g->glyph_cache[i];
        if (!s->valid) continue;
        uint32_t b = glyph_hash_key(s->codepoint, s->px_size, s->weight);
        while (g->glyph_ht[b] != 0) b = (b + 1u) & (M0_GLYPH_HT_SIZE - 1u);
        g->glyph_ht[b] = (uint16_t)(i + 1);
    }
}

static const m0_glyph_bitmap *fetch_glyph(m0_gfx *g, uint32_t cp, int px_size, m0_font_weight weight) {
    g->glyph_clock++;
    uint16_t px16 = (uint16_t)px_size;
    uint8_t w8 = (uint8_t)weight;

    /* O(1) open-address hash lookup: avoids scanning 265 KB of glyph bitmaps per character! */
    uint32_t b = glyph_hash_key(cp, px16, w8);
    uint16_t ent;
    while ((ent = g->glyph_ht[b]) != 0) {
        m0_glyph_slot *slot = &g->glyph_cache[ent - 1u];
        if (slot->valid && slot->codepoint == cp && slot->px_size == px16 && slot->weight == w8) {
            slot->last_used = g->glyph_clock;
            g->glyph_hits++;
            return &slot->bmp;
        }
        b = (b + 1u) & (M0_GLYPH_HT_SIZE - 1u);
    }

    int idx;
    bool evicted = false;
    if (g->glyph_used < M0_GLYPH_CACHE_CAP) {
        idx = (int)g->glyph_used;
    } else {
        int lru_idx = 0;
        uint32_t lru_time = UINT32_MAX;
        for (int i = 0; i < M0_GLYPH_CACHE_CAP; i++) {
            if (g->glyph_cache[i].last_used < lru_time) {
                lru_time = g->glyph_cache[i].last_used;
                lru_idx = i;
            }
        }
        idx = lru_idx;
        evicted = true;
    }

    m0_glyph_slot *slot = &g->glyph_cache[idx];
    g->glyph_misses++;
    m0_glyph_bitmap tmp_bmp;
    if (!g->font.rasterize || !g->font.rasterize(g->font.ctx, cp, px_size, weight, &tmp_bmp)) {
        return NULL;
    }
    if (!evicted) g->glyph_used++;
    slot->bmp = tmp_bmp;
    slot->codepoint = cp;
    slot->px_size = px16;
    slot->weight = w8;
    slot->valid = 1;
    slot->last_used = g->glyph_clock;
    if (evicted) {
        glyph_ht_rebuild(g);
    } else {
        g->glyph_ht[b] = (uint16_t)(idx + 1);
    }
    return &slot->bmp;
}

int m0_gfx_measure_utf8(m0_gfx *g, const char *utf8, int px_size, m0_font_weight weight) {
    if (!utf8) return 0;
    int total = 0;
    const char *p = utf8;
    uint32_t cp;
    while ((cp = utf8_next(&p)) != 0) {
        const m0_glyph_bitmap *bmp = fetch_glyph(g, cp, px_size, weight);
        if (bmp) total += bmp->advance_x;
    }
    return total;
}

static void draw_glyph_to_buf(uint32_t *dst,
                              int dst_w,
                              int dst_h,
                              int cx0,
                              int cy0,
                              int cx1,
                              int cy1,
                              const m0_glyph_bitmap *bmp,
                              int pen_x,
                              int baseline_y,
                              uint32_t color) {
    if (!bmp || bmp->width <= 0 || bmp->height <= 0 || dst_h <= 0) return;
    if (cy1 > dst_h) cy1 = dst_h;
    if (cx1 > dst_w) cx1 = dst_w;
    uint32_t col_a = (color >> 24) & 0xFFu;
    if (col_a == 0) return;
    int gx0 = pen_x + bmp->bearing_x;
    int gy0 = baseline_y - bmp->bearing_y;

    int r0 = (gy0 < cy0) ? (cy0 - gy0) : 0;
    int r1 = (gy0 + bmp->height > cy1) ? (cy1 - gy0) : bmp->height;
    int c0 = (gx0 < cx0) ? (cx0 - gx0) : 0;
    int c1 = (gx0 + bmp->width > cx1) ? (cx1 - gx0) : bmp->width;
    if (r0 >= r1 || c0 >= c1) return;

    uint32_t sr = (color >> 16) & 0xFFu;
    uint32_t sg = (color >> 8) & 0xFFu;
    uint32_t sb = color & 0xFFu;
    uint32_t solid = 0xFF000000u | (color & 0x00FFFFFFu);
    int bw = bmp->width;

    for (int row = r0; row < r1; row++) {
        uint32_t *drow = dst + (gy0 + row) * dst_w + gx0;
        const uint8_t *arow = bmp->alpha + row * bw;
        for (int col = c0; col < c1; col++) {
            uint32_t ga = arow[col];
            if (ga == 0) continue;
            uint32_t a = (col_a >= 255u) ? ga : m0_div255(ga * col_a);
            if (a == 0) continue;
            if (a >= 255u) {
                drow[col] = solid;
            } else {
                uint32_t d = drow[col];
                uint32_t ia = 255u - a;
                uint32_t r = m0_div255(sr * a + ((d >> 16) & 0xFFu) * ia);
                uint32_t gr = m0_div255(sg * a + ((d >> 8) & 0xFFu) * ia);
                uint32_t b = m0_div255(sb * a + (d & 0xFFu) * ia);
                drow[col] = 0xFF000000u | (r << 16) | (gr << 8) | b;
            }
        }
    }
}

void m0_gfx_draw_utf8(m0_gfx *g,
                      float x,
                      float y_top,
                      float max_w,
                      const char *utf8,
                      int px_size,
                      m0_font_weight weight,
                      uint32_t color,
                      m0_text_align align) {
    if (!utf8 || !*utf8 || ((color >> 24) & 0xFFu) == 0) return;
    g->text_draw_calls++;

    const m0_glyph_bitmap *bmps[96];
    int advs[96];
    int count = 0;
    int total_w = 0;
    const char *p = utf8;
    uint32_t cp;
    while ((cp = utf8_next(&p)) != 0 && count < 95) {
        const m0_glyph_bitmap *bmp = fetch_glyph(g, cp, px_size, weight);
        int adv = bmp ? bmp->advance_x : px_size / 2;
        bmps[count] = bmp;
        advs[count] = adv;
        total_w += adv;
        count++;
    }

    bool ellipsize = false;
    int draw_count = count;
    int draw_w = total_w;
    int ell_w = 0;
    const m0_glyph_bitmap *ell_bmp = NULL;

    if (max_w > 0.0f && (float)total_w > max_w) {
        ell_bmp = fetch_glyph(g, 0x2026u, px_size, weight);
        ell_w = ell_bmp ? ell_bmp->advance_x : px_size;
        draw_w = 0;
        draw_count = 0;
        for (int i = 0; i < count; i++) {
            if ((float)(draw_w + advs[i] + ell_w) > max_w) break;
            draw_w += advs[i];
            draw_count++;
        }
        draw_w += ell_w;
        ellipsize = true;
    }

    float start_x = x;
    if (align == M0_ALIGN_CENTER) {
        start_x = x - (float)draw_w * 0.5f;
    } else if (align == M0_ALIGN_RIGHT) {
        start_x = x - (float)draw_w;
    }

    int pen_x = (int)floorf(start_x + 0.5f);
    int baseline_y = (int)floorf(y_top + (float)px_size * 0.86f + 0.5f);

    for (int i = 0; i < draw_count; i++) {
        draw_glyph_to_buf(g->fb, M0_W, M0_H, g->clip_x0, g->clip_y0, g->clip_x1, g->clip_y1,
                          bmps[i], pen_x, baseline_y, color);
        pen_x += advs[i];
    }
    if (ellipsize) {
        draw_glyph_to_buf(g->fb, M0_W, M0_H, g->clip_x0, g->clip_y0, g->clip_x1, g->clip_y1,
                          ell_bmp, pen_x, baseline_y, color);
    }
}

void m0_gfx_draw_utf8_to_buf(m0_gfx *g,
                             uint32_t *dst,
                             int dst_w,
                             int dst_h,
                             float x,
                             float y_top,
                             const char *utf8,
                             int px_size,
                             m0_font_weight weight,
                             uint32_t color,
                             m0_text_align align) {
    if (!utf8 || !*utf8 || !dst) return;
    int total_w = m0_gfx_measure_utf8(g, utf8, px_size, weight);
    float start_x = x;
    if (align == M0_ALIGN_CENTER) start_x = x - (float)total_w * 0.5f;
    else if (align == M0_ALIGN_RIGHT) start_x = x - (float)total_w;

    int pen_x = (int)floorf(start_x + 0.5f);
    int baseline_y = (int)floorf(y_top + (float)px_size * 0.86f + 0.5f);

    const char *p = utf8;
    uint32_t cp;
    while ((cp = utf8_next(&p)) != 0) {
        const m0_glyph_bitmap *bmp = fetch_glyph(g, cp, px_size, weight);
        draw_glyph_to_buf(dst, dst_w, dst_h, 0, 0, dst_w, dst_h, bmp, pen_x, baseline_y, color);
        if (bmp) pen_x += bmp->advance_x;
    }
}

/* -------------------- Procedural Vinyl-Sleeve Album Artwork -------------------- */

typedef struct {
    float r0, g0, b0; /* top-left / sky */
    float r1, g1, b1; /* bottom-right / ground */
    float ar, ag, ab; /* accent orb / motif */
    uint32_t ambient;
} cover_palette;

static const cover_palette g_palettes[5] = {
    /* 0: 晚潮 — Warm golden-hour sunset & twilight horizon (Amber hue ~54 deg) */
    {32, 46, 82,   216, 128, 56,  255, 224, 152, 0xFFE8A849u},
    /* 1: 午夜站台 — Deep dusk ocean teal & glacier horizon (Cyan-Teal hue ~216 deg) */
    {12, 42, 62,   28, 128, 146,  156, 238, 240, 0xFF3CB8C8u},
    /* 2: 旧唱片机 — Velvet burgundy & plum rose (Crimson-Rose hue ~5 deg) */
    {52, 16, 40,   172, 42, 76,   252, 168, 174, 0xFFD04A70u},
    /* 3: 山间雨声 — Moss forest emerald & misty pine (Sage-Emerald hue ~156 deg) */
    {18, 58, 44,   54, 134, 84,   194, 240, 188, 0xFF5EA876u},
    /* 4: 北风与纸船 — Twilight amethyst & starlight violet (Violet-Lavender hue ~285 deg) */
    {34, 22, 76,   112, 78, 186,  226, 214, 255, 0xFF967AD8u},
};

uint32_t m0_gfx_cover_ambient_color(int album_idx) {
    if (album_idx < 0 || album_idx >= 5) album_idx = 0;
    return g_palettes[album_idx].ambient;
}

static float hash2d(int x, int y) {
    uint32_t h = (uint32_t)(x * 374761393u + y * 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFu) / 255.0f - 0.5f;
}

void m0_gfx_gen_cover(uint32_t *buf, int size, int album_idx) {
    if (!buf || size <= 0) return;
    int idx = ((album_idx % 5) + 5) % 5;
    const cover_palette *pal = &g_palettes[idx];

    for (int y = 0; y < size; y++) {
        float v = ((float)y + 0.5f) / (float)size;
        for (int x = 0; x < size; x++) {
            float u = ((float)x + 0.5f) / (float)size;

            /* Diagonal silk gradient */
            float t = clampf(u * 0.35f + v * 0.78f - 0.06f, 0.0f, 1.0f);
            float r = lerpf(pal->r0, pal->r1, t);
            float g = lerpf(pal->g0, pal->g1, t);
            float b = lerpf(pal->b0, pal->b1, t);

            /* Bespoke minimalist geometric motif per album */
            if (idx == 0) {
                /* 晚潮: Warm sun disc + horizon glow */
                float dx = u - 0.54f, dy = v - 0.40f;
                float d = sqrtf(dx * dx + dy * dy);
                float halo = expf(-d * 4.2f) * 0.45f;
                float disc = clampf((0.20f - d) * 32.0f, 0.0f, 1.0f);
                float mix = clampf(halo + disc * 0.78f, 0.0f, 1.0f);
                r = lerpf(r, pal->ar, mix);
                g = lerpf(g, pal->ag, mix);
                b = lerpf(b, pal->ab, mix);
                if (v > 0.70f) {
                    float f = clampf((v - 0.70f) * 8.0f, 0.0f, 0.65f);
                    r *= (1.0f - f * 0.55f);
                    g *= (1.0f - f * 0.58f);
                    b *= (1.0f - f * 0.45f);
                }
            } else if (idx == 1) {
                /* 午夜站台: Winding neon-teal horizon arc + lantern orb */
                float arc_y = 0.58f + 0.14f * sinf(u * 4.2f + 0.6f);
                float d = fabsf(v - arc_y);
                float ribbon = expf(-d * 18.0f) * 0.65f;
                r = lerpf(r, pal->ar, ribbon);
                g = lerpf(g, pal->ag, ribbon);
                b = lerpf(b, pal->ab, ribbon);
                float dx = u - 0.28f, dy = v - 0.30f;
                float orb = expf(-sqrtf(dx * dx + dy * dy) * 5.0f) * 0.5f;
                r = lerpf(r, pal->ar, orb);
                g = lerpf(g, pal->ag, orb);
                b = lerpf(b, pal->ab, orb);
            } else if (idx == 2) {
                /* 旧唱片机: Concentric vinyl sleeve rings + soft crimson orb */
                float dx = u - 0.50f, dy = v - 0.48f;
                float d = sqrtf(dx * dx + dy * dy);
                float ring = expf(-fabsf(d - 0.30f) * 42.0f) * 0.28f +
                             expf(-fabsf(d - 0.19f) * 48.0f) * 0.22f;
                float core = clampf((0.12f - d) * 28.0f, 0.0f, 1.0f) * 0.75f;
                float mix = clampf(ring + core, 0.0f, 1.0f);
                r = lerpf(r, pal->ar, mix);
                g = lerpf(g, pal->ag, mix);
                b = lerpf(b, pal->ab, mix);
            } else if (idx == 3) {
                /* 山间雨声: Minimalist layered forest ridges + misty sun */
                float dx = u - 0.68f, dy = v - 0.28f;
                float sun = clampf((0.13f - sqrtf(dx * dx + dy * dy)) * 32.0f, 0.0f, 1.0f) * 0.8f;
                r = lerpf(r, pal->ar, sun);
                g = lerpf(g, pal->ag, sun);
                b = lerpf(b, pal->ab, sun);
                float ridge1 = 0.62f + 0.08f * sinf(u * 5.4f);
                float ridge2 = 0.74f + 0.07f * cosf(u * 4.1f + 1.0f);
                if (v > ridge1) { r *= 0.68f; g *= 0.72f; b *= 0.68f; }
                if (v > ridge2) { r *= 0.58f; g *= 0.62f; b *= 0.58f; }
            } else {
                /* 北风与纸船: Crescent moon + diagonal twilight beam + night wave */
                float d1 = sqrtf((u - 0.56f) * (u - 0.56f) + (v - 0.36f) * (v - 0.36f));
                float d2 = sqrtf((u - 0.63f) * (u - 0.63f) + (v - 0.32f) * (v - 0.32f));
                float moon = clampf((0.17f - d1) * 36.0f, 0.0f, 1.0f) *
                             (1.0f - clampf((0.15f - d2) * 32.0f, 0.0f, 1.0f));
                float glow = expf(-d1 * 4.2f) * 0.38f;
                float wave_y = 0.72f + 0.06f * sinf(u * 5.5f + 0.4f);
                float beam = expf(-fabsf((u - 0.48f) - (v - 0.38f) * 0.52f) * 6.0f) * 0.14f;
                float mix = clampf(moon * 0.92f + glow + beam, 0.0f, 1.0f);
                r = lerpf(r, pal->ar, mix);
                g = lerpf(g, pal->ag, mix);
                b = lerpf(b, pal->ab, mix);
                if (v > wave_y) {
                    float crest = expf(-(v - wave_y) * 18.0f) * 0.45f;
                    r = lerpf(r * 0.62f, pal->ar, crest);
                    g = lerpf(g * 0.60f, pal->ag, crest);
                    b = lerpf(b * 0.72f, pal->ab, crest);
                }
            }

            /* Subtle vinyl sleeve corner vignette + 1-unit micro-dither to prevent banding */
            float vx = u - 0.5f, vy = v - 0.5f;
            float vig = 1.0f - (vx * vx + vy * vy) * 0.38f;
            float n = hash2d(x + idx * 17, y) * 2.2f;
            int ri = clampi((int)(r * vig + n + 0.5f), 0, 255);
            int gi = clampi((int)(g * vig + n + 0.5f), 0, 255);
            int bi = clampi((int)(b * vig + n + 0.5f), 0, 255);
            buf[y * size + x] = m0_rgb((uint8_t)ri, (uint8_t)gi, (uint8_t)bi);
        }
    }
}

/* -------------------- Crisp SDF Vector Icons -------------------- */

void m0_icon_bluetooth(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    float t = (size >= 14.0f) ? 1.55f : 1.25f;
    /* Vertical spine */
    m0_gfx_fill_line_aa(g, cx, cy - s, cx, cy + s, t, color);
    /* Upper diamond & diagonal */
    m0_gfx_fill_line_aa(g, cx, cy - s, cx + s * 0.68f, cy - s * 0.42f, t, color);
    m0_gfx_fill_line_aa(g, cx + s * 0.68f, cy - s * 0.42f, cx - s * 0.58f, cy + s * 0.42f, t, color);
    /* Lower diamond & diagonal */
    m0_gfx_fill_line_aa(g, cx - s * 0.58f, cy - s * 0.42f, cx + s * 0.68f, cy + s * 0.42f, t, color);
    m0_gfx_fill_line_aa(g, cx + s * 0.68f, cy + s * 0.42f, cx, cy + s, t, color);
}

void m0_icon_battery(m0_gfx *g, float x, float y, int pct, uint32_t frame_color, uint32_t fill_color) {
    pct = clampi(pct, 0, 100);
    float w = 16.0f, h = 9.0f;
    m0_gfx_stroke_rrect(g, x, y, w, h, 2.2f, 1.1f, frame_color);
    /* Positive terminal cap */
    m0_gfx_fill_rrect(g, x + w + 1.0f, y + 2.5f, 1.8f, 4.0f, 0.8f, frame_color);
    float inner_w = (w - 4.0f) * ((float)pct / 100.0f);
    if (inner_w > 1.0f) {
        m0_gfx_fill_rrect(g, x + 2.0f, y + 2.0f, inner_w, h - 4.0f, 1.0f, fill_color);
    }
}

/* 7-segment battery threshold mapping (non-zero clamped to >=1):
 *   0%        -> 0 segments
 *   1..21%    -> 1 segment  (<=20% uses warm low-battery warning color)
 *   22..35%   -> 2 segments
 *   36..49%   -> 3 segments
 *   50..64%   -> 4 segments
 *   65..78%   -> 5 segments
 *   79..92%   -> 6 segments
 *   93..100%  -> 7 segments */
int m0_battery_ring_segments(int pct) {
    if (pct <= 0) return 0;
    if (pct >= 93) return 7;
    int seg = (pct * 7 + 50) / 100;
    if (seg < 1) seg = 1;
    if (seg > 7) seg = 7;
    return seg;
}

void m0_icon_battery_ring(m0_gfx *g,
                          float cx,
                          float cy,
                          float radius,
                          float thickness,
                          int pct,
                          bool charging,
                          uint32_t lit_color,
                          uint32_t track_color,
                          uint32_t low_color,
                          uint32_t charge_color) {
    if (radius <= 1.0f || thickness <= 0.4f) return;
    int lit_segs = m0_battery_ring_segments(pct);
    bool is_low = (!charging && pct > 0 && pct <= 20);
    uint32_t active_col = charging ? charge_color : (is_low ? low_color : lit_color);

    const float pi = 3.14159265359f;
    const float two_pi = 6.28318530718f;
    const float sector = two_pi / 7.0f;         /* ~51.4 deg per segment */
    const float gap_rad = 16.0f * (pi / 180.0f);/* crisp 16 deg visual gap between 7 arcs */
    const float half_span = (sector - gap_rad) * 0.5f;
    const float half_t = thickness * 0.5f;

    float outer = radius + half_t + 1.5f;
    int x0 = clampi((int)floorf(cx - outer), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - outer), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(cx + outer), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(cy + outer), g->clip_y0, g->clip_y1);

    float r_min = radius - half_t - 0.8f;
    float r_min2 = (r_min > 0.5f) ? (r_min * r_min) : 0.25f;
    float r_max = radius + half_t + 0.8f;
    float r_max2 = r_max * r_max;

    for (int py = y0; py < y1; py++) {
        float dy = (float)py + 0.5f - cy;
        float dy2 = dy * dy;
        for (int px = x0; px < x1; px++) {
            float dx = (float)px + 0.5f - cx;
            float r2 = dx * dx + dy2;
            if (r2 < r_min2 || r2 > r_max2) continue;
            float rad = sqrtf(r2);
            float dr = fabsf(rad - radius) - half_t;
            if (dr > 0.8f) continue;

            /* Clockwise angle starting from 12 o'clock (-pi/2) in [0, 2*pi) */
            float ang = atan2f(dy, dx) + pi * 0.5f;
            if (ang < 0.0f) ang += two_pi;
            if (ang >= two_pi) ang -= two_pi;

            int seg = (int)(ang / sector);
            if (seg < 0) seg = 0;
            if (seg > 6) seg = 6;

            float seg_mid = ((float)seg + 0.5f) * sector;
            float d_ang = fabsf(ang - seg_mid) - half_span;
            /* Exact signed Euclidean distance to radial cut ray (accurate for small d_ang) */
            float da = (d_ang > 0.0f) ? (rad * sinf(d_ang)) : (rad * d_ang);

            float d;
            if (dr > 0.0f && da > 0.0f) {
                d = sqrtf(dr * dr + da * da);
            } else {
                d = (dr > da) ? dr : da;
            }

            if (d < 0.6f) {
                uint32_t col = (seg < lit_segs) ? active_col : track_color;
                blend_at(g, px, py, col, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }

    if (charging) {
        m0_icon_bolt(g, cx, cy, radius * 1.15f, charge_color);
    }
}

void m0_icon_bolt(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    m0_gfx_fill_tri_aa(g, cx + s * 0.22f, cy - s * 1.05f,
                       cx - s * 0.65f, cy + s * 0.12f,
                       cx + s * 0.10f, cy + s * 0.12f, color);
    m0_gfx_fill_tri_aa(g, cx - s * 0.10f, cy - s * 0.12f,
                       cx + s * 0.65f, cy - s * 0.12f,
                       cx - s * 0.22f, cy + s * 1.05f, color);
}

void m0_icon_heart(m0_gfx *g, float cx, float cy, float size, bool filled, uint32_t color) {
    float r = size * 0.26f;
    float ox = size * 0.22f;
    float oy = -size * 0.11f;
    float stroke = clampf(size * 0.11f, 1.5f, 2.0f);
    float half_stroke = stroke * 0.5f;
    /* Unified heart SDF: filled & outlined share the exact same smooth silhouette. */
    float rad = size * 0.62f;
    int x0 = clampi((int)floorf(cx - rad), g->clip_x0, g->clip_x1);
    int y0 = clampi((int)floorf(cy - rad), g->clip_y0, g->clip_y1);
    int x1 = clampi((int)ceilf(cx + rad), g->clip_x0, g->clip_x1);
    int y1 = clampi((int)ceilf(cy + rad), g->clip_y0, g->clip_y1);
    float tri_y0 = cy + oy + r * 0.22f;
    float tri_y1 = cy + size * 0.44f;
    float half_top = ox + r * 0.90f;
    for (int py = y0; py < y1; py++) {
        float y = (float)py + 0.5f;
        for (int px = x0; px < x1; px++) {
            float x = (float)px + 0.5f;
            float dl = sqrtf((x - (cx - ox)) * (x - (cx - ox)) + (y - (cy + oy)) * (y - (cy + oy))) - r;
            float dr = sqrtf((x - (cx + ox)) * (x - (cx + ox)) + (y - (cy + oy)) * (y - (cy + oy))) - r;
            float d_circ = (dl < dr) ? dl : dr;
            float d_tri = 10.0f;
            if (y >= tri_y0 - 1.5f && y <= tri_y1 + 1.5f) {
                float t = clampf((y - tri_y0) / (tri_y1 - tri_y0), 0.0f, 1.0f);
                float hw = half_top * (1.0f - t);
                float dx_e = fabsf(x - cx) - hw;
                float dy_top = tri_y0 - y;
                float dy_bot = y - tri_y1;
                float dy_e = (dy_top > dy_bot) ? dy_top : dy_bot;
                d_tri = (dx_e > dy_e) ? dx_e : dy_e;
            }
            float d = (d_circ < d_tri) ? d_circ : d_tri;
            float draw_d = filled ? d : (fabsf(d) - half_stroke);
            if (draw_d < 0.7f) {
                blend_at(g, px, py, color, clampf(0.5f - draw_d, 0.0f, 1.0f));
            }
        }
    }
}

void m0_icon_repeat(m0_gfx *g, float cx, float cy, float size, bool single, uint32_t color) {
    float hw = size * 0.40f;
    float hh = size * 0.26f;
    float t = clampf(size * 0.11f, 1.3f, 1.8f);
    /* Top rail going right + arrowhead */
    m0_gfx_fill_line_aa(g, cx - hw, cy - hh, cx + hw * 0.72f, cy - hh, t, color);
    m0_gfx_fill_line_aa(g, cx - hw, cy - hh, cx - hw, cy + hh * 0.20f, t, color);
    m0_gfx_fill_tri_aa(g, cx + hw * 0.52f, cy - hh - size * 0.19f,
                       cx + hw * 0.52f, cy - hh + size * 0.19f,
                       cx + hw * 1.05f, cy - hh, color);
    /* Bottom rail going left + arrowhead */
    m0_gfx_fill_line_aa(g, cx + hw, cy + hh, cx - hw * 0.72f, cy + hh, t, color);
    m0_gfx_fill_line_aa(g, cx + hw, cy + hh, cx + hw, cy - hh * 0.20f, t, color);
    m0_gfx_fill_tri_aa(g, cx - hw * 0.52f, cy + hh - size * 0.19f,
                       cx - hw * 0.52f, cy + hh + size * 0.19f,
                       cx - hw * 1.05f, cy + hh, color);
    if (single) {
        /* Centered "1" badge dot for Repeat One */
        m0_gfx_fill_line_aa(g, cx, cy - size * 0.14f, cx, cy + size * 0.15f, t, color);
        m0_gfx_fill_line_aa(g, cx - size * 0.09f, cy - size * 0.07f, cx, cy - size * 0.14f, t * 0.85f, color);
    }
}

void m0_icon_shuffle(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float hw = size * 0.42f;
    float hh = size * 0.26f;
    float t = clampf(size * 0.11f, 1.3f, 1.8f);
    m0_gfx_fill_line_aa(g, cx - hw, cy - hh, cx - hw * 0.25f, cy - hh, t, color);
    m0_gfx_fill_line_aa(g, cx - hw, cy + hh, cx - hw * 0.25f, cy + hh, t, color);
    m0_gfx_fill_line_aa(g, cx - hw * 0.25f, cy - hh, cx + hw * 0.25f, cy + hh, t, color);
    m0_gfx_fill_line_aa(g, cx - hw * 0.25f, cy + hh, cx + hw * 0.25f, cy - hh, t, color);
    m0_gfx_fill_line_aa(g, cx + hw * 0.25f, cy - hh, cx + hw * 0.72f, cy - hh, t, color);
    m0_gfx_fill_line_aa(g, cx + hw * 0.25f, cy + hh, cx + hw * 0.72f, cy + hh, t, color);
    m0_gfx_fill_tri_aa(g, cx + hw * 0.56f, cy - hh - size * 0.17f,
                       cx + hw * 0.56f, cy - hh + size * 0.17f,
                       cx + hw * 1.04f, cy - hh, color);
    m0_gfx_fill_tri_aa(g, cx + hw * 0.56f, cy + hh - size * 0.17f,
                       cx + hw * 0.56f, cy + hh + size * 0.17f,
                       cx + hw * 1.04f, cy + hh, color);
}

void m0_icon_folder(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float w = size * 0.90f;
    float h = size * 0.62f;
    float x = cx - w * 0.5f;
    float y = cy - h * 0.42f;
    m0_gfx_fill_rrect(g, x, y - size * 0.14f, w * 0.44f, size * 0.24f, size * 0.08f, color);
    m0_gfx_fill_rrect(g, x, y, w, h, size * 0.14f, color);
}

void m0_icon_queue(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float hw = size * 0.42f;
    float th = clampf(size * 0.13f, 1.4f, 2.0f);
    float dy = size * 0.28f;
    m0_gfx_fill_rrect(g, cx - hw, cy - dy - th * 0.5f, hw * 2.0f, th, th * 0.5f, color);
    m0_gfx_fill_rrect(g, cx - hw, cy - th * 0.5f, hw * 2.0f, th, th * 0.5f, color);
    m0_gfx_fill_rrect(g, cx - hw, cy + dy - th * 0.5f, hw * 1.32f, th, th * 0.5f, color);
    /* Mini play triangle nestled at bottom-right */
    m0_gfx_fill_tri_aa(g, cx + hw * 0.56f, cy + dy - size * 0.16f,
                       cx + hw * 0.56f, cy + dy + size * 0.16f,
                       cx + hw * 1.02f, cy + dy, color);
}

void m0_icon_lyrics(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float hw = size * 0.40f;
    float th = clampf(size * 0.13f, 1.4f, 2.0f);
    float dy = size * 0.27f;
    m0_gfx_fill_rrect(g, cx - hw, cy - dy - th * 0.5f, hw * 1.95f, th, th * 0.5f, color);
    m0_gfx_fill_rrect(g, cx - hw, cy - th * 0.5f, hw * 1.40f, th, th * 0.5f, color);
    m0_gfx_fill_rrect(g, cx - hw, cy + dy - th * 0.5f, hw * 1.72f, th, th * 0.5f, color);
}

void m0_icon_pin_up(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float t = clampf(size * 0.15f, 1.2f, 1.7f);
    float hh = size * 0.36f;
    float hw = size * 0.30f;
    m0_gfx_fill_line_aa(g, cx, cy + hh, cx, cy - hh * 0.65f, t, color);
    m0_gfx_fill_line_aa(g, cx - hw, cy - hh * 0.05f, cx, cy - hh * 0.85f, t, color);
    m0_gfx_fill_line_aa(g, cx + hw, cy - hh * 0.05f, cx, cy - hh * 0.85f, t, color);
}

void m0_icon_play(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    /* Optically nudge right by 1.2px so triangle feels centered in a circle. */
    float ox = cx + size * 0.08f;
    float hw = size * 0.46f;
    float hh = size * 0.52f;
    m0_gfx_fill_tri_aa(g, ox - hw, cy - hh, ox - hw, cy + hh, ox + hw, cy, color);
}

void m0_icon_pause(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float bw = size * 0.24f;
    float bh = size * 0.86f;
    float gap = size * 0.22f;
    m0_gfx_fill_rrect(g, cx - gap * 0.5f - bw, cy - bh * 0.5f, bw, bh, 1.5f, color);
    m0_gfx_fill_rrect(g, cx + gap * 0.5f, cy - bh * 0.5f, bw, bh, 1.5f, color);
}

void m0_icon_prev(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    m0_gfx_fill_rrect(g, cx - s, cy - s * 0.78f, 2.4f, s * 1.56f, 1.0f, color);
    m0_gfx_fill_tri_aa(g, cx + s * 0.95f, cy - s * 0.78f,
                          cx + s * 0.95f, cy + s * 0.78f,
                          cx - s * 0.62f, cy, color);
}

void m0_icon_next(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    m0_gfx_fill_rrect(g, cx + s - 2.4f, cy - s * 0.78f, 2.4f, s * 1.56f, 1.0f, color);
    m0_gfx_fill_tri_aa(g, cx - s * 0.95f, cy - s * 0.78f,
                          cx - s * 0.95f, cy + s * 0.78f,
                          cx + s * 0.62f, cy, color);
}

void m0_icon_speaker(m0_gfx *g, float cx, float cy, int vol_0_100, uint32_t color) {
    /* Speaker body + horn */
    m0_gfx_fill_rrect(g, cx - 7.0f, cy - 2.6f, 3.6f, 5.2f, 1.0f, color);
    m0_gfx_fill_tri_aa(g, cx - 4.2f, cy - 2.5f, cx + 0.8f, cy - 6.0f, cx + 0.8f, cy + 6.0f, color);
    m0_gfx_fill_tri_aa(g, cx - 4.2f, cy - 2.5f, cx - 4.2f, cy + 2.5f, cx + 0.8f, cy + 6.0f, color);

    if (vol_0_100 <= 0) {
        /* Crisp diagonal mute slash across speaker */
        m0_gfx_fill_line_aa(g, cx - 6.8f, cy - 6.2f, cx + 6.6f, cy + 6.2f, 1.65f, color);
    } else {
        /* Smooth curved sound-wave arcs (8 segments each for silky AA) */
        const int segs = 8;
        float a_start = -0.82f;
        float a_end = 0.82f;
        float r1 = 4.6f;
        for (int i = 0; i < segs; i++) {
            float t0 = a_start + (a_end - a_start) * ((float)i / (float)segs);
            float t1 = a_start + (a_end - a_start) * ((float)(i + 1) / (float)segs);
            m0_gfx_fill_line_aa(g, cx + 0.6f + cosf(t0) * r1, cy + sinf(t0) * r1,
                                   cx + 0.6f + cosf(t1) * r1, cy + sinf(t1) * r1, 1.5f, color);
        }
        if (vol_0_100 >= 45) {
            float r2 = 7.7f;
            float b_start = -0.88f;
            float b_end = 0.88f;
            for (int i = 0; i < segs; i++) {
                float t0 = b_start + (b_end - b_start) * ((float)i / (float)segs);
                float t1 = b_start + (b_end - b_start) * ((float)(i + 1) / (float)segs);
                m0_gfx_fill_line_aa(g, cx + 0.6f + cosf(t0) * r2, cy + sinf(t0) * r2,
                                       cx + 0.6f + cosf(t1) * r2, cy + sinf(t1) * r2, 1.5f, color);
            }
        }
    }
}

void m0_icon_note(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    float t = (size >= 12.0f) ? 1.55f : 1.3f;
    /* Note head */
    m0_gfx_fill_circle(g, cx - s * 0.25f, cy + s * 0.50f, s * 0.36f, color);
    /* Vertical stem */
    m0_gfx_fill_line_aa(g, cx + s * 0.05f, cy + s * 0.44f, cx + s * 0.05f, cy - s * 0.72f, t, color);
    /* Flag beam */
    m0_gfx_fill_line_aa(g, cx + s * 0.05f, cy - s * 0.72f, cx + s * 0.72f, cy - s * 0.38f, t * 1.15f, color);
}

void m0_icon_back_arrow(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.5f;
    float t = 1.65f;
    m0_gfx_fill_line_aa(g, cx - s * 0.72f, cy, cx + s * 0.78f, cy, t, color);
    m0_gfx_fill_line_aa(g, cx - s * 0.72f, cy, cx - s * 0.08f, cy - s * 0.64f, t, color);
    m0_gfx_fill_line_aa(g, cx - s * 0.72f, cy, cx - s * 0.08f, cy + s * 0.64f, t, color);
}

void m0_icon_sun(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float r = size * 0.25f;
    m0_gfx_fill_circle(g, cx, cy, r, color);
    float r0 = size * 0.40f;
    float r1 = size * 0.56f;
    for (int i = 0; i < 8; i++) {
        float ang = (float)i * 0.78539816f;
        float ca = cosf(ang), sa = sinf(ang);
        m0_gfx_fill_line_aa(g, cx + ca * r0, cy + sa * r0, cx + ca * r1, cy + sa * r1, 1.4f, color);
    }
}

void m0_icon_output_jack(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    /* Minimalist headphone arc + earcups */
    float r = size * 0.42f;
    const int segs = 10;
    for (int i = 0; i < segs; i++) {
        float a0 = 3.1415926f + (3.1415926f * (float)i) / (float)segs;
        float a1 = 3.1415926f + (3.1415926f * (float)(i + 1)) / (float)segs;
        m0_gfx_fill_line_aa(g, cx + cosf(a0) * r, cy + sinf(a0) * r + 1.0f,
                               cx + cosf(a1) * r, cy + sinf(a1) * r + 1.0f, 1.6f, color);
    }
    m0_gfx_fill_rrect(g, cx - r - 1.4f, cy + 0.2f, 3.0f, 5.4f, 1.4f, color);
    m0_gfx_fill_rrect(g, cx + r - 1.6f, cy + 0.2f, 3.0f, 5.4f, 1.4f, color);
}

void m0_icon_chevron_right(m0_gfx *g, float cx, float cy, float size, uint32_t color) {
    float s = size * 0.42f;
    m0_gfx_fill_line_aa(g, cx - s * 0.5f, cy - s, cx + s * 0.5f, cy, 1.6f, color);
    m0_gfx_fill_line_aa(g, cx + s * 0.5f, cy, cx - s * 0.5f, cy + s, 1.6f, color);
}

void m0_icon_eq_bars(m0_gfx *g, float x, float y, float phase, bool playing, uint32_t color) {
    float h0 = playing ? (5.0f + 5.0f * (0.5f + 0.5f * sinf(phase * 5.2f))) : 4.0f;
    float h1 = playing ? (7.0f + 5.0f * (0.5f + 0.5f * sinf(phase * 6.8f + 1.9f))) : 7.0f;
    float h2 = playing ? (4.0f + 5.0f * (0.5f + 0.5f * sinf(phase * 4.6f + 3.7f))) : 5.0f;
    float base = y + 12.0f;
    m0_gfx_fill_rrect(g, x,        base - h0, 2.4f, h0, 1.1f, color);
    m0_gfx_fill_rrect(g, x + 4.2f, base - h1, 2.4f, h1, 1.1f, color);
    m0_gfx_fill_rrect(g, x + 8.4f, base - h2, 2.4f, h2, 1.1f, color);
}

/* -------------------- Minimal Pure-C PNG Writer (zlib) -------------------- */
#ifdef M0_NO_PNG
bool m0_gfx_write_png(const char *path, const uint32_t *argb, int w, int h) {
    (void)path;
    (void)argb;
    (void)w;
    (void)h;
    return false;
}
#else

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static bool write_png_chunk(FILE *f, const char type[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    write_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return false;
    if (len > 0 && fwrite(data, 1, len, f) != len) return false;

    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, (const Bytef *)type, 4);
    if (len > 0) crc = crc32(crc, data, len);
    uint8_t crc_be[4];
    write_be32(crc_be, (uint32_t)crc);
    return fwrite(crc_be, 1, 4, f) == 4;
}

bool m0_gfx_write_png(const char *path, const uint32_t *argb, int w, int h) {
    if (!path || !argb || w <= 0 || h <= 0) return false;
    size_t row_bytes = (size_t)w * 3u + 1u;
    size_t raw_len = row_bytes * (size_t)h;
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) return false;

    for (int y = 0; y < h; y++) {
        uint8_t *dst = raw + (size_t)y * row_bytes;
        dst[0] = 0; /* filter type 0 (None) */
        for (int x = 0; x < w; x++) {
            uint32_t c = argb[y * w + x];
            dst[1 + x * 3 + 0] = (uint8_t)((c >> 16) & 0xFFu);
            dst[1 + x * 3 + 1] = (uint8_t)((c >> 8) & 0xFFu);
            dst[1 + x * 3 + 2] = (uint8_t)(c & 0xFFu);
        }
    }

    uLongf comp_len = compressBound((uLong)raw_len);
    uint8_t *comp = (uint8_t *)malloc(comp_len);
    if (!comp) {
        free(raw);
        return false;
    }

    int zrc = compress2(comp, &comp_len, raw, (uLong)raw_len, Z_BEST_COMPRESSION);
    free(raw);
    if (zrc != Z_OK) {
        free(comp);
        return false;
    }

    FILE *f = fopen(path, "wb");
    if (!f) {
        free(comp);
        return false;
    }

    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    bool ok = (fwrite(sig, 1, 8, f) == 8);

    uint8_t ihdr[13];
    write_be32(ihdr + 0, (uint32_t)w);
    write_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* color type: RGB */
    ihdr[10] = 0; /* compression */
    ihdr[11] = 0; /* filter */
    ihdr[12] = 0; /* interlace */

    if (ok) ok = write_png_chunk(f, "IHDR", ihdr, 13);
    if (ok) ok = write_png_chunk(f, "IDAT", comp, (uint32_t)comp_len);
    if (ok) ok = write_png_chunk(f, "IEND", NULL, 0);

    fclose(f);
    free(comp);
    return ok;
}
#endif /* M0_NO_PNG */
