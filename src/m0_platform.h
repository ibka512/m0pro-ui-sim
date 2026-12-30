#ifndef M0_PLATFORM_H
#define M0_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

#define M0_W 240
#define M0_H 240

#define M0_GLYPH_MAX_W 32
#define M0_GLYPH_MAX_H 32

typedef enum {
    M0_WEIGHT_REGULAR = 0,
    M0_WEIGHT_MEDIUM = 1,
    M0_WEIGHT_SEMIBOLD = 2
} m0_font_weight;

typedef struct {
    int width;
    int height;
    int bearing_x;
    int bearing_y;   /* distance from baseline to top of bitmap (positive up) */
    int advance_x;
    uint8_t alpha[M0_GLYPH_MAX_W * M0_GLYPH_MAX_H];
} m0_glyph_bitmap;

/* Platform font backend contract:
 * Mac simulator implements this with CoreText (PingFang SC).
 * M0 Pro Linux (/dev/fb0) swaps this single callback for FreeType2 or bitmap font. */
typedef bool (*m0_font_rasterize_fn)(void *ctx,
                                     uint32_t codepoint,
                                     int px_size,
                                     m0_font_weight weight,
                                     m0_glyph_bitmap *out);

typedef struct {
    void *ctx;
    m0_font_rasterize_fn rasterize;
} m0_font_provider;

typedef enum {
    M0_IN_POINTER_DOWN = 0,
    M0_IN_POINTER_MOVE,
    M0_IN_POINTER_UP,
    M0_IN_WHEEL,
    M0_IN_KEY
} m0_input_type;

typedef enum {
    M0_KEY_NONE = 0,
    M0_KEY_UP,
    M0_KEY_DOWN,
    M0_KEY_LEFT,
    M0_KEY_RIGHT,
    M0_KEY_SPACE,
    M0_KEY_ESC,
    M0_KEY_TAB,
    M0_KEY_ENTER,
    M0_KEY_REDUCED_MOTION,
    M0_KEY_POWER,
    M0_KEY_LYRICS,
    M0_KEY_PLAY_MODE,
    M0_KEY_FAVORITE,
    M0_KEY_CHARGING,
    M0_KEY_QUEUE,
    M0_KEY_SETTINGS,
    M0_KEY_CLOCK_FACE,
    M0_KEY_ONTHEGO,
    M0_KEY_WHEEL_DBL,
    M0_KEY_WHEEL_TPL,
    M0_KEY_READER
} m0_key;

typedef struct {
    m0_input_type type;
    float x;
    float y;
    int wheel_delta; /* +1 = wheel up / volume up, -1 = wheel down / volume down */
    m0_key key;
} m0_input_event;

static inline uint32_t m0_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static inline uint32_t m0_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return m0_rgba(r, g, b, 255);
}

#endif
