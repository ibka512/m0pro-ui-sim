#include "m0_lyrics_tag.h"
#include "m0_platform.h"
#include "m0_spring.h"
#include "m0_theme.h"
#include "m0_ui.h"

#include <emscripten/emscripten.h>
#include <stdint.h>
#include <string.h>

static m0_ui g_ui;
static uint8_t g_rgba_out[M0_W * M0_H * 4];

/* Zero-download glyph rasterizer backed by the browser's native Canvas 2D font stack
 * (renders crisp CJK / Japanese Kana / English using system PingFang / Noto / Sans). */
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
