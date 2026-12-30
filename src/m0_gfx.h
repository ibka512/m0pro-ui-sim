#ifndef M0_GFX_H
#define M0_GFX_H

#include "m0_platform.h"

#include <stddef.h>

#define M0_GLYPH_CACHE_CAP 256
#define M0_GLYPH_HT_SIZE   512

typedef enum {
    M0_ALIGN_LEFT = 0,
    M0_ALIGN_CENTER = 1,
    M0_ALIGN_RIGHT = 2
} m0_text_align;

typedef struct {
    uint32_t codepoint;
    uint16_t px_size;
    uint8_t weight;
    uint8_t valid;
    uint32_t last_used;
    m0_glyph_bitmap bmp;
} m0_glyph_slot;

typedef struct {
    uint32_t fb[M0_W * M0_H];     /* 240x240 ARGB32 logical framebuffer */
    uint16_t fb565[M0_W * M0_H];  /* 240x240 RGB565 hardware-ready output buffer */
    int clip_x0, clip_y0, clip_x1, clip_y1;
    int dirty_y0, dirty_y1;       /* vertical row span updated in fb565 this frame */
    m0_font_provider font;
    m0_glyph_slot glyph_cache[M0_GLYPH_CACHE_CAP];
    uint16_t glyph_ht[M0_GLYPH_HT_SIZE]; /* O(1) open-address index (slot_idx + 1, 0 = empty) */
    uint16_t glyph_used;
    uint32_t glyph_clock;
    uint32_t glyph_hits;
    uint32_t glyph_misses;
    uint32_t text_draw_calls;
} m0_gfx;

void m0_gfx_init(m0_gfx *g, m0_font_provider font);
void m0_gfx_set_clip(m0_gfx *g, int x0, int y0, int x1, int y1);
void m0_gfx_reset_clip(m0_gfx *g);
void m0_gfx_clear(m0_gfx *g, uint32_t color);

void m0_gfx_fill_rrect(m0_gfx *g, float x, float y, float w, float h, float r, uint32_t color);
void m0_gfx_fill_rrect_corners(m0_gfx *g,
                               float x,
                               float y,
                               float w,
                               float h,
                               float r_tl,
                               float r_tr,
                               float r_br,
                               float r_bl,
                               uint32_t color);
void m0_gfx_stroke_rrect(m0_gfx *g, float x, float y, float w, float h, float r, float thickness, uint32_t color);
void m0_gfx_fill_circle(m0_gfx *g, float cx, float cy, float r, uint32_t color);
void m0_gfx_fill_wavy_track(m0_gfx *g,
                            float x0,
                            float x1,
                            float cy,
                            float thickness,
                            float amp,
                            float wavelength,
                            float phase,
                            uint32_t color);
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
                              uint32_t color);
void m0_gfx_fill_line_aa(m0_gfx *g, float x0, float y0, float x1, float y1, float thickness, uint32_t color);
void m0_gfx_fill_tri_aa(m0_gfx *g, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t color);
void m0_gfx_fill_radial_glow(m0_gfx *g, float cx, float cy, float radius, uint32_t rgb_color, float max_alpha);
void m0_gfx_fill_vfade(m0_gfx *g, float x, float y, float w, float h, uint32_t rgb_color, float a_top, float a_bot);
void m0_gfx_draw_shadow_rrect(m0_gfx *g, float x, float y, float w, float h, float r, float spread, float off_y, float max_alpha);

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
                              bool specular_rim);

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
                                   float feather_w);

void m0_gfx_dim_screen(m0_gfx *g, float brightness);
void m0_gfx_convert_to_rgb565(m0_gfx *g);
void m0_gfx_dim_and_convert_rgb565(m0_gfx *g, float brightness);
void m0_gfx_dim_and_convert_rgb565_rect(m0_gfx *g, int x0, int y0, int x1, int y1, float brightness);

/* UTF-8 text measurement & rendering (draws directly into g->fb or arbitrary argb target). */
int m0_gfx_measure_utf8(m0_gfx *g, const char *utf8, int px_size, m0_font_weight weight);
void m0_gfx_draw_utf8(m0_gfx *g,
                      float x,
                      float y_top,
                      float max_w,
                      const char *utf8,
                      int px_size,
                      m0_font_weight weight,
                      uint32_t color,
                      m0_text_align align);

/* Also render UTF-8 onto an arbitrary ARGB buffer (used for 00-montage.png header labels). */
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
                             m0_text_align align);

/* Procedural album cover generator + dominant accent color lookup (5 shared albums). */
void m0_gfx_gen_cover(uint32_t *buf, int size, int album_idx);
uint32_t m0_gfx_cover_ambient_color(int album_idx);

/* Vector icons (SDF anti-aliased). */
void m0_icon_bluetooth(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_battery(m0_gfx *g, float x, float y, int pct, uint32_t frame_color, uint32_t fill_color);
int m0_battery_ring_segments(int pct);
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
                          uint32_t charge_color);
void m0_icon_heart(m0_gfx *g, float cx, float cy, float size, bool filled, uint32_t color);
void m0_icon_repeat(m0_gfx *g, float cx, float cy, float size, bool single, uint32_t color);
void m0_icon_shuffle(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_folder(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_bolt(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_queue(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_lyrics(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_pin_up(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_play(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_pause(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_prev(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_next(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_speaker(m0_gfx *g, float cx, float cy, int vol_0_100, uint32_t color);
void m0_icon_note(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_back_arrow(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_sun(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_output_jack(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_chevron_right(m0_gfx *g, float cx, float cy, float size, uint32_t color);
void m0_icon_eq_bars(m0_gfx *g, float x, float y, float phase, bool playing, uint32_t color);

/* Minimal zlib-backed PNG writer (24-bit RGB, zero external image lib dependency). */
bool m0_gfx_write_png(const char *path, const uint32_t *argb, int w, int h);

#endif
