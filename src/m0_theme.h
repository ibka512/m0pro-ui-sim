#ifndef M0_THEME_H
#define M0_THEME_H

#include <stdbool.h>
#include <stdint.h>

/* Material 3 Expressive (MD3E) dark tonal color scheme derived from album art.
 * Generated in perceptual OKLCH space and interpolated in OKLab (zero muddy midpoints). */
typedef struct {
    float seed_hue;                /* extracted dominant hue in OKLCH degrees [0..360) */
    uint32_t surface;              /* deep hue-tinted canvas */
    uint32_t surface_low;          /* surfaceContainerLow */
    uint32_t surface_container;    /* surfaceContainer */
    uint32_t surface_high;         /* surfaceContainerHigh */
    uint32_t surface_highest;      /* surfaceContainerHighest */
    uint32_t primary;              /* Tone 80 vivid accent (Play active, wavy bar, slider) */
    uint32_t on_primary;           /* Tone 20 dark icon/text on primary */
    uint32_t primary_container;    /* Tone 30 rich tonal fill (active row, paused Play, BT on) */
    uint32_t on_primary_container; /* Tone 90 high-contrast ink on primaryContainer */
    uint32_t secondary_container;  /* muted tonal pill (Prev/Next connected group) */
    uint32_t on_secondary_container;
    uint32_t on_surface;           /* primary text */
    uint32_t on_surface_variant;   /* secondary text (artist, timestamps) */
    uint32_t outline_variant;      /* subtle drag handles / inactive affordances */
    uint32_t ambient_glow;         /* soft radial backdrop tint behind hero cover */
} m0_theme;

/* Extract dominant chroma-weighted OKLCH hue from an ARGB32 cover bitmap and build a dark MD3E palette. */
void m0_theme_from_cover(const uint32_t *argb, int size, m0_theme *out);

/* Build a dark MD3E tonal palette directly from an OKLCH hue angle (0..360) and source chroma. */
void m0_theme_from_hue(float hue_deg, float seed_chroma, m0_theme *out);

/* Perceptually uniform OKLab interpolation between two themes (never gray/muddy). */
void m0_theme_lerp(const m0_theme *a, const m0_theme *b, float t, m0_theme *out);

/* Perceptually uniform OKLab interpolation between two ARGB32 colors. */
uint32_t m0_color_lerp_oklab(uint32_t c0, uint32_t c1, float t);

/* WCAG 2.1 sRGB contrast ratio (1.0 .. 21.0). */
float m0_color_contrast_ratio(uint32_t fg, uint32_t bg);

/* Verify WCAG >= 4.5:1 contrast across full hue wheel and OKLab midpoint vividness. */
bool m0_theme_self_check(void);

#endif
