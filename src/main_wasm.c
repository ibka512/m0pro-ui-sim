#include "m0_lyrics_tag.h"
#include "m0_platform.h"
#include "m0_spring.h"
#include "m0_theme.h"
#include "m0_ui.h"

#include <emscripten/emscripten.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_WEB_TRACKS 32

static m0_ui g_ui;
static uint8_t g_rgba_out[M0_W * M0_H * 4];

/* Real track catalog loaded from web/tracks.json (sorted with m0_sort_alpha_cmp!) */
static int g_wt_count = 0;
static char g_wt_paths[MAX_WEB_TRACKS][24];
static const char *g_wt_ptrs[MAX_WEB_TRACKS];
static char g_wt_titles[MAX_WEB_TRACKS][96];
static char g_wt_artists[MAX_WEB_TRACKS][64];
static char g_wt_albums[MAX_WEB_TRACKS][64];
static int g_wt_orig_idx[MAX_WEB_TRACKS];
static int g_wt_dur[MAX_WEB_TRACKS];
static char g_wt_artist_names[M0_REAL_MAX_GROUPS][64];
static char g_wt_album_names[M0_REAL_MAX_GROUPS][64];
static m0_real_catalog g_wt_cat;

/* Pre-decoded 112x112 real cover buffers supplied by JS Image/Canvas */
static uint32_t g_wt_covers[MAX_WEB_TRACKS][M0_COVER_SIZE * M0_COVER_SIZE];
static bool g_wt_cover_ok[MAX_WEB_TRACKS];

/* Zero-download glyph rasterizer backed by the browser's native Canvas 2D font stack */
EM_JS(int, js_rasterize_glyph, (uint32_t cp, int px, int weight,
                                int *out_w, int *out_h,
                                int *out_bx, int *out_by,
                                int *out_adv, uint8_t *out_alpha,
                                int max_w, int max_h), {
    if (!self._m0GlyphCanvas) {
        var c = document.createElement('canvas');
        c.width = 48;
        c.height = 48;
        self._m0GlyphCanvas = c;
        self._m0GlyphCtx = c.getContext('2d', { willReadFrequently: true });
    }
    var ctx = self._m0GlyphCtx;
    var wStr = (weight >= 2) ? '600' : ((weight === 1) ? '500' : '400');
    var fontStr = wStr + ' ' + px + 'px "PingFang SC","Hiragino Sans","Noto Sans CJK SC","Microsoft YaHei",system-ui,sans-serif';
    ctx.font = fontStr;
    ctx.textBaseline = 'alphabetic';
    ctx.textAlign = 'left';

    var ch = String.fromCodePoint(cp);
    var m = ctx.measureText(ch);
    var adv = Math.round(m.width || (px * 0.5));
    HEAP32[out_adv >> 2] = adv;

    var left = Math.floor(m.actualBoundingBoxLeft !== undefined ? -m.actualBoundingBoxLeft : 0) - 1;
    var right = Math.ceil(m.actualBoundingBoxRight !== undefined ? m.actualBoundingBoxRight : m.width) + 1;
    var asc = Math.ceil(m.actualBoundingBoxAscent !== undefined ? m.actualBoundingBoxAscent : px * 0.82) + 1;
    var desc = Math.ceil(m.actualBoundingBoxDescent !== undefined ? m.actualBoundingBoxDescent : px * 0.20) + 1;

    var bw = right - left;
    var bh = asc + desc;
    if (bw <= 0 || bh <= 0) {
        HEAP32[out_w >> 2] = 0;
        HEAP32[out_h >> 2] = 0;
        return 1;
    }
    if (bw > max_w) bw = max_w;
    if (bh > max_h) bh = max_h;

    ctx.clearRect(0, 0, 48, 48);
    ctx.font = fontStr;
    ctx.textBaseline = 'alphabetic';
    ctx.textAlign = 'left';
    ctx.fillStyle = '#ffffff';
    ctx.fillText(ch, -left, asc);

    var img = ctx.getImageData(0, 0, bw, bh).data;
    for (var i = 0; i < bw * bh; i++) {
        HEAPU8[out_alpha + i] = img[i * 4 + 3];
    }
    HEAP32[out_w >> 2] = bw;
    HEAP32[out_h >> 2] = bh;
    HEAP32[out_bx >> 2] = left;
    HEAP32[out_by >> 2] = asc;
    return 1;
});

static bool wasm_font_rasterize(void *ctx,
                                uint32_t codepoint,
                                int px_size,
                                m0_font_weight weight,
                                m0_glyph_bitmap *out) {
    (void)ctx;
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    int w = 0, h = 0, bx = 0, by = 0, adv = 0;
    int ok = js_rasterize_glyph(codepoint, px_size, (int)weight,
                                &w, &h, &bx, &by, &adv,
                                out->alpha, M0_GLYPH_MAX_W, M0_GLYPH_MAX_H);
    if (!ok) return false;
    out->width = w;
    out->height = h;
    out->bearing_x = bx;
    out->bearing_y = by;
    out->advance_x = adv;
    return true;
}

static bool wasm_cover_loader(void *ctx, const char *audio_path, uint32_t *out_argb, int dst_size) {
    (void)ctx;
    if (!audio_path || !out_argb || dst_size <= 0) return false;
    if (strncmp(audio_path, "ibka:", 5) != 0) return false;
    int orig = atoi(audio_path + 5);
    if (orig < 0 || orig >= MAX_WEB_TRACKS || !g_wt_cover_ok[orig]) return false;
    const uint32_t *src = g_wt_covers[orig];
    if (dst_size == M0_COVER_SIZE) {
        memcpy(out_argb, src, sizeof(uint32_t) * M0_COVER_SIZE * M0_COVER_SIZE);
        return true;
    }
    for (int dy = 0; dy < dst_size; dy++) {
        int sy = (dy * M0_COVER_SIZE) / dst_size;
        for (int dx = 0; dx < dst_size; dx++) {
            int sx = (dx * M0_COVER_SIZE) / dst_size;
            out_argb[dy * dst_size + dx] = src[sy * M0_COVER_SIZE + sx];
        }
    }
    return true;
}

static int wt_intern_group(char names[M0_REAL_MAX_GROUPS][64], int *count, const char *val) {
    if (!val || !val[0]) return -1;
    for (int i = 0; i < *count; i++) {
        if (strcmp(names[i], val) == 0) return i;
    }
    if (*count >= M0_REAL_MAX_GROUPS) return -1;
    int id = (*count)++;
    snprintf(names[id], 64, "%s", val);
    return id;
}

static int cmp_str_idx_alpha(const void *a, const void *b) {
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    return m0_sort_alpha_cmp(g_wt_titles[ia], g_wt_titles[ib]);
}

static char (*g_sort_grp_p)[64] = NULL;
static int cmp_grp_idx_alpha(const void *a, const void *b) {
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    return m0_sort_alpha_cmp(g_sort_grp_p[ia], g_sort_grp_p[ib]);
}

static void wt_sort_groups(char names[M0_REAL_MAX_GROUPS][64], int count, uint16_t *t_ids) {
    if (count <= 1) return;
    int order[256], remap[256];
    char tmp[256][64];
    int n = (count < 256) ? count : 256;
    for (int i = 0; i < n; i++) order[i] = i;
    g_sort_grp_p = names;
    qsort(order, (size_t)n, sizeof(int), cmp_grp_idx_alpha);
    for (int ni = 0; ni < n; ni++) {
        memcpy(tmp[ni], names[order[ni]], 64);
        remap[order[ni]] = ni;
    }
    memcpy(names, tmp, sizeof(tmp[0]) * (size_t)n);
    for (int i = 0; i < g_wt_count; i++) {
        if (t_ids[i] < (uint16_t)n) t_ids[i] = (uint16_t)remap[t_ids[i]];
    }
}

EMSCRIPTEN_KEEPALIVE
void wasm_reset_tracks(void) {
    g_wt_count = 0;
    memset(g_wt_cover_ok, 0, sizeof(g_wt_cover_ok));
    memset(&g_wt_cat, 0, sizeof(g_wt_cat));
}

EMSCRIPTEN_KEEPALIVE
void wasm_add_track(int orig_idx, const char *title, const char *artist, const char *album, int dur_sec) {
    if (g_wt_count >= MAX_WEB_TRACKS) return;
    int i = g_wt_count++;
    g_wt_orig_idx[i] = orig_idx;
    g_wt_dur[i] = (dur_sec > 0) ? dur_sec : 180;
    snprintf(g_wt_paths[i], sizeof(g_wt_paths[i]), "ibka:%d", orig_idx);
    snprintf(g_wt_titles[i], sizeof(g_wt_titles[i]), "%s", title ? title : "");
    snprintf(g_wt_artists[i], sizeof(g_wt_artists[i]), "%s", artist ? artist : "ib_ka");
    snprintf(g_wt_albums[i], sizeof(g_wt_albums[i]), "%s", album ? album : "");
}

EMSCRIPTEN_KEEPALIVE
void wasm_set_cover(int orig_idx, const uint8_t *rgba_112) {
    if (orig_idx < 0 || orig_idx >= MAX_WEB_TRACKS || !rgba_112) return;
    const int n = M0_COVER_SIZE * M0_COVER_SIZE;
    for (int i = 0; i < n; i++) {
        uint32_t r = rgba_112[i * 4 + 0];
        uint32_t g = rgba_112[i * 4 + 1];
        uint32_t b = rgba_112[i * 4 + 2];
        g_wt_covers[orig_idx][i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    g_wt_cover_ok[orig_idx] = true;
}

EMSCRIPTEN_KEEPALIVE
void wasm_commit_tracks(void) {
    if (g_wt_count <= 0) return;
    int order[MAX_WEB_TRACKS];
    for (int i = 0; i < g_wt_count; i++) order[i] = i;
    qsort(order, (size_t)g_wt_count, sizeof(int), cmp_str_idx_alpha);

    char tmp_p[MAX_WEB_TRACKS][24];
    char tmp_t[MAX_WEB_TRACKS][96];
    char tmp_a[MAX_WEB_TRACKS][64];
    char tmp_al[MAX_WEB_TRACKS][64];
    int tmp_o[MAX_WEB_TRACKS], tmp_d[MAX_WEB_TRACKS];
    for (int ni = 0; ni < g_wt_count; ni++) {
        int oi = order[ni];
        memcpy(tmp_p[ni], g_wt_paths[oi], sizeof(tmp_p[0]));
        memcpy(tmp_t[ni], g_wt_titles[oi], sizeof(tmp_t[0]));
        memcpy(tmp_a[ni], g_wt_artists[oi], sizeof(tmp_a[0]));
        memcpy(tmp_al[ni], g_wt_albums[oi], sizeof(tmp_al[0]));
        tmp_o[ni] = g_wt_orig_idx[oi];
        tmp_d[ni] = g_wt_dur[oi];
    }
    memcpy(g_wt_paths, tmp_p, sizeof(tmp_p[0]) * (size_t)g_wt_count);
    memcpy(g_wt_titles, tmp_t, sizeof(tmp_t[0]) * (size_t)g_wt_count);
    memcpy(g_wt_artists, tmp_a, sizeof(tmp_a[0]) * (size_t)g_wt_count);
    memcpy(g_wt_albums, tmp_al, sizeof(tmp_al[0]) * (size_t)g_wt_count);
    memcpy(g_wt_orig_idx, tmp_o, sizeof(int) * (size_t)g_wt_count);
    memcpy(g_wt_dur, tmp_d, sizeof(int) * (size_t)g_wt_count);

    memset(&g_wt_cat, 0, sizeof(g_wt_cat));
    g_wt_cat.track_count = g_wt_count;
    for (int i = 0; i < g_wt_count; i++) {
        g_wt_ptrs[i] = g_wt_paths[i];
        int aid = wt_intern_group(g_wt_artist_names, &g_wt_cat.artist_count, g_wt_artists[i]);
        int alid = wt_intern_group(g_wt_album_names, &g_wt_cat.album_count, g_wt_albums[i]);
        g_wt_cat.track_artist[i] = (aid >= 0) ? (uint16_t)aid : 0xFFFFu;
        g_wt_cat.track_album[i] = (alid >= 0) ? (uint16_t)alid : 0xFFFFu;
    }
    wt_sort_groups(g_wt_artist_names, g_wt_cat.artist_count, g_wt_cat.track_artist);
    wt_sort_groups(g_wt_album_names, g_wt_cat.album_count, g_wt_cat.track_album);

    for (int i = 0; i < g_wt_cat.artist_count; i++) {
        g_wt_cat.artist_names[i] = g_wt_artist_names[i];
        g_wt_cat.artist_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < g_wt_cat.album_count; i++) {
        g_wt_cat.album_names[i] = g_wt_album_names[i];
        g_wt_cat.album_artist[i] = 0xFFFFu;
        g_wt_cat.album_rep_track[i] = 0xFFFFu;
    }
    for (int i = 0; i < g_wt_count; i++) {
        g_wt_cat.track_titles[i] = g_wt_titles[i];
        uint16_t ai = g_wt_cat.track_artist[i];
        uint16_t ali = g_wt_cat.track_album[i];
        if (ai < (uint16_t)g_wt_cat.artist_count) {
            g_wt_cat.artist_track_cnt[ai]++;
            if (g_wt_cat.artist_rep_track[ai] == 0xFFFFu) g_wt_cat.artist_rep_track[ai] = (uint16_t)i;
        }
        if (ali < (uint16_t)g_wt_cat.album_count) {
            g_wt_cat.album_track_cnt[ali]++;
            if (g_wt_cat.album_rep_track[ali] == 0xFFFFu) g_wt_cat.album_rep_track[ali] = (uint16_t)i;
            if (g_wt_cat.album_artist[ali] == 0xFFFFu && ai < (uint16_t)g_wt_cat.artist_count) {
                g_wt_cat.album_artist[ali] = ai;
            }
        }
    }
    for (int i = 0; i < g_wt_cat.album_count; i++) {
        uint16_t ai = g_wt_cat.album_artist[i];
        if (ai < (uint16_t)g_wt_cat.artist_count) g_wt_cat.artist_album_cnt[ai]++;
    }

    m0_ui_load_real_tracks(&g_ui, g_wt_ptrs, g_wt_count);
    m0_ui_set_real_catalog(&g_ui, &g_wt_cat);
    m0_ui_set_cover_loader(&g_ui, wasm_cover_loader, NULL);
    g_ui.playing = false;
    g_ui.real_duration_sec = g_wt_dur[0];
}

EMSCRIPTEN_KEEPALIVE
int wasm_init(void) {
    m0_spring_self_check();
    m0_theme_self_check();
    m0_lyrics_tag_self_check();
    m0_font_provider fp = {NULL, wasm_font_rasterize};
    m0_ui_init(&g_ui, fp);
    return 1;
}

EMSCRIPTEN_KEEPALIVE
uint8_t *wasm_frame(float dt) {
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.05f) dt = 0.05f;
    if (g_ui.active_track >= 0 && g_ui.active_track < g_wt_count) {
        g_ui.real_duration_sec = g_wt_dur[g_ui.active_track];
    }
    m0_ui_update(&g_ui, dt);
    m0_ui_render(&g_ui);
    const int n = M0_W * M0_H;
    for (int i = 0; i < n; i++) {
        uint32_t px = g_ui.gfx.fb[i];
        g_rgba_out[i * 4 + 0] = (uint8_t)((px >> 16) & 0xFFu);
        g_rgba_out[i * 4 + 1] = (uint8_t)((px >> 8) & 0xFFu);
        g_rgba_out[i * 4 + 2] = (uint8_t)(px & 0xFFu);
        g_rgba_out[i * 4 + 3] = 255u;
    }
    return g_rgba_out;
}

EMSCRIPTEN_KEEPALIVE
void wasm_ptr(int type, float x, float y) {
    m0_input_event ev = {(m0_input_type)type, x, y, 0, M0_KEY_NONE};
    m0_ui_handle_input(&g_ui, &ev, 1.0f / 60.0f);
}

EMSCRIPTEN_KEEPALIVE
void wasm_wheel(int delta) {
    if (delta == 0) return;
    m0_input_event ev = {M0_IN_WHEEL, 0.0f, 0.0f, (delta > 0) ? 1 : -1, M0_KEY_NONE};
    m0_ui_handle_input(&g_ui, &ev, 1.0f / 60.0f);
}

EMSCRIPTEN_KEEPALIVE
void wasm_key(int key_id) {
    if (key_id <= 0) return;
    m0_input_event ev = {M0_IN_KEY, 0.0f, 0.0f, 0, (m0_key)key_id};
    m0_ui_handle_input(&g_ui, &ev, 1.0f / 60.0f);
}

EMSCRIPTEN_KEEPALIVE
int wasm_active_orig_idx(void) {
    if (g_ui.active_track >= 0 && g_ui.active_track < g_wt_count) {
        return g_wt_orig_idx[g_ui.active_track];
    }
    return -1;
}

EMSCRIPTEN_KEEPALIVE
int wasm_is_playing(void) { return g_ui.playing ? 1 : 0; }

EMSCRIPTEN_KEEPALIVE
int wasm_volume(void) { return g_ui.volume; }

EMSCRIPTEN_KEEPALIVE
float wasm_track_pos(void) { return g_ui.track_pos_sec; }

EMSCRIPTEN_KEEPALIVE
void wasm_sync_audio_time(float pos_sec, float dur_sec) {
    if (pos_sec >= 0.0f) g_ui.track_pos_sec = pos_sec;
    if (dur_sec > 1.0f && g_ui.active_track >= 0 && g_ui.active_track < g_wt_count) {
        g_wt_dur[g_ui.active_track] = (int)(dur_sec + 0.5f);
        g_ui.real_duration_sec = g_wt_dur[g_ui.active_track];
    }
}

EMSCRIPTEN_KEEPALIVE
void wasm_audio_ended(void) {
    m0_input_event ev = {M0_IN_KEY, 0.0f, 0.0f, 0, M0_KEY_RIGHT};
    m0_ui_handle_input(&g_ui, &ev, 1.0f / 60.0f);
}
