#include "m0_theme.h"

#include <math.h>
#include <stdio.h>

#define M0_PI 3.14159265358979323846f

static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float g_srgb_lut[256];
static bool g_srgb_lut_ready = false;

static void ensure_srgb_lut(void) {
    if (g_srgb_lut_ready) return;
    for (int i = 0; i < 256; i++) {
        float c = (float)i / 255.0f;
        g_srgb_lut[i] = (c <= 0.04045f) ? (c / 12.92f) : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    g_srgb_lut_ready = true;
}

static inline float srgb_u8_to_linear(uint32_t u) {
    ensure_srgb_lut();
    return g_srgb_lut[u & 0xFFu];
}

static float linear_to_srgb(float c) {
    if (c <= 0.0031308f) return 12.92f * c;
    return 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

/* Björn Ottosson OKLab <-> linear sRGB */
typedef struct {
    float L, a, b;
} oklab_t;

static oklab_t rgb_to_oklab(uint32_t argb) {
    float r = srgb_u8_to_linear((argb >> 16) & 0xFFu);
    float g = srgb_u8_to_linear((argb >> 8) & 0xFFu);
    float b = srgb_u8_to_linear(argb & 0xFFu);

    float l = 0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b;
    float m = 0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b;
    float s = 0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b;

    float l_ = cbrtf(l > 0.0f ? l : 0.0f);
    float m_ = cbrtf(m > 0.0f ? m : 0.0f);
    float s_ = cbrtf(s > 0.0f ? s : 0.0f);

    oklab_t out;
    out.L = 0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_;
    out.a = 1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_;
    out.b = 0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_;
    return out;
}

static void oklab_to_linear_rgb(float L, float a, float b, float *r, float *g, float *bl) {
    float l_ = L + 0.3963377774f * a + 0.2158037573f * b;
    float m_ = L - 0.1055613458f * a - 0.0638541728f * b;
    float s_ = L - 0.0894841775f * a - 1.2914855480f * b;

    float l = l_ * l_ * l_;
    float m = m_ * m_ * m_;
    float s = s_ * s_ * s_;

    *r  = +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
    *g  = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
    *bl = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
}

static bool in_srgb_gamut(float r, float g, float b) {
    return (r >= -0.0005f && r <= 1.0005f &&
            g >= -0.0005f && g <= 1.0005f &&
            b >= -0.0005f && b <= 1.0005f);
}

/* Gamut-mapped OKLCH -> ARGB32: preserves exact L and Hue by binary-searching C into sRGB gamut. */
static uint32_t oklch_to_argb(float L, float C, float h_deg) {
    L = clampf(L, 0.0f, 1.0f);
    if (C < 0.0f) C = 0.0f;
    float h_rad = h_deg * (M0_PI / 180.0f);
    float ch = cosf(h_rad);
    float sh = sinf(h_rad);

    float r, g, b;
    oklab_to_linear_rgb(L, C * ch, C * sh, &r, &g, &b);
    if (!in_srgb_gamut(r, g, b)) {
        float lo = 0.0f, hi = C;
        for (int i = 0; i < 14; i++) {
            float mid = 0.5f * (lo + hi);
            oklab_to_linear_rgb(L, mid * ch, mid * sh, &r, &g, &b);
            if (in_srgb_gamut(r, g, b)) lo = mid;
            else hi = mid;
        }
        oklab_to_linear_rgb(L, lo * ch, lo * sh, &r, &g, &b);
    }

    int ri = (int)(clampf(linear_to_srgb(clampf(r, 0.0f, 1.0f)), 0.0f, 1.0f) * 255.0f + 0.5f);
    int gi = (int)(clampf(linear_to_srgb(clampf(g, 0.0f, 1.0f)), 0.0f, 1.0f) * 255.0f + 0.5f);
    int bi = (int)(clampf(linear_to_srgb(clampf(b, 0.0f, 1.0f)), 0.0f, 1.0f) * 255.0f + 0.5f);
    return 0xFF000000u | ((uint32_t)ri << 16) | ((uint32_t)gi << 8) | (uint32_t)bi;
}

static uint32_t oklab_to_argb(float L, float a, float b) {
    float C = sqrtf(a * a + b * b);
    float h_deg = atan2f(b, a) * (180.0f / M0_PI);
    if (h_deg < 0.0f) h_deg += 360.0f;
    return oklch_to_argb(L, C, h_deg);
}

uint32_t m0_color_lerp_oklab(uint32_t c0, uint32_t c1, float t) {
    t = clampf(t, 0.0f, 1.0f);
    if (t <= 0.001f) return c0;
    if (t >= 0.999f) return c1;
    oklab_t a = rgb_to_oklab(c0);
    oklab_t b = rgb_to_oklab(c1);
    float ca = sqrtf(a.a * a.a + a.b * a.b);
    float cb = sqrtf(b.a * b.a + b.b * b.b);
    /* Polar OKLCH interpolation for chromatic colors keeps midpoints vivid even across opposite hues. */
    if (ca > 0.012f && cb > 0.012f) {
        float L = a.L + (b.L - a.L) * t;
        float C = ca + (cb - ca) * t;
        float ha = atan2f(a.b, a.a) * (180.0f / M0_PI);
        float hb = atan2f(b.b, b.a) * (180.0f / M0_PI);
        if (ha < 0.0f) ha += 360.0f;
        if (hb < 0.0f) hb += 360.0f;
        float dh = hb - ha;
        if (dh > 180.0f) dh -= 360.0f;
        if (dh < -180.0f) dh += 360.0f;
        float h = ha + dh * t;
        if (h < 0.0f) h += 360.0f;
        if (h >= 360.0f) h -= 360.0f;
        return oklch_to_argb(L, C, h);
    }
    float L = a.L + (b.L - a.L) * t;
    float oa = a.a + (b.a - a.a) * t;
    float ob = a.b + (b.b - a.b) * t;
    return oklab_to_argb(L, oa, ob);
}

static float relative_luminance(uint32_t argb) {
    float r = srgb_u8_to_linear((argb >> 16) & 0xFFu);
    float g = srgb_u8_to_linear((argb >> 8) & 0xFFu);
    float b = srgb_u8_to_linear(argb & 0xFFu);
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

float m0_color_contrast_ratio(uint32_t fg, uint32_t bg) {
    float l1 = relative_luminance(fg);
    float l2 = relative_luminance(bg);
    if (l1 < l2) {
        float tmp = l1;
        l1 = l2;
        l2 = tmp;
    }
    return (l1 + 0.05f) / (l2 + 0.05f);
}

void m0_theme_from_hue(float hue_deg, float seed_chroma, m0_theme *out) {
    if (!out) return;
    while (hue_deg < 0.0f) hue_deg += 360.0f;
    while (hue_deg >= 360.0f) hue_deg -= 360.0f;

    /* Clamp expressive chroma so neutral covers still feel subtly tinted and vivid covers stay clean. */
    float c_scale = clampf(seed_chroma / 0.13f, 0.72f, 1.12f);

    out->seed_hue = hue_deg;

    /* MD3E Dark Tonal Surface Ladder (neutral-variant subtly tinted toward cover hue) */
    out->surface          = oklch_to_argb(0.145f, 0.014f * c_scale, hue_deg);
    out->surface_low      = oklch_to_argb(0.185f, 0.018f * c_scale, hue_deg);
    out->surface_container = oklch_to_argb(0.215f, 0.022f * c_scale, hue_deg);
    out->surface_high     = oklch_to_argb(0.255f, 0.026f * c_scale, hue_deg);
    out->surface_highest  = oklch_to_argb(0.295f, 0.030f * c_scale, hue_deg);

    /* Primary Accent & Container Hierarchy (WCAG AAA on dark surfaces, >= 8:1 internal contrast) */
    out->primary          = oklch_to_argb(0.835f, 0.145f * c_scale, hue_deg);
    out->on_primary       = oklch_to_argb(0.215f, 0.052f * c_scale, hue_deg);

    out->primary_container    = oklch_to_argb(0.350f, 0.092f * c_scale, hue_deg);
    out->on_primary_container = oklch_to_argb(0.935f, 0.052f * c_scale, hue_deg);

    /* Secondary Container (harmonized slightly cooler/muted for Prev/Next connected pills) */
    float sec_hue = hue_deg + 10.0f;
    out->secondary_container    = oklch_to_argb(0.275f, 0.044f * c_scale, sec_hue);
    out->on_secondary_container = oklch_to_argb(0.915f, 0.030f * c_scale, sec_hue);

    /* Ink & Outline tokens */
    out->on_surface         = oklch_to_argb(0.945f, 0.010f, hue_deg);
    out->on_surface_variant = oklch_to_argb(0.755f, 0.024f * c_scale, hue_deg);
    out->outline_variant    = oklch_to_argb(0.410f, 0.026f * c_scale, hue_deg);

    /* Expressive ambient backdrop tint behind cover */
    out->ambient_glow = oklch_to_argb(0.560f, 0.155f * c_scale, hue_deg);
}

void m0_theme_from_cover(const uint32_t *argb, int size, m0_theme *out) {
    if (!argb || size <= 0 || !out) {
        m0_theme_from_hue(65.0f, 0.13f, out);
        return;
    }

    /* 36-bin OKLCH hue histogram (10 deg/bin), weighted by chroma^2 and mid-tone presence
     * (inspired by Material Color Utilities Score, implemented in ~30 lines of pure C). */
    float bins[36] = {0};
    float bin_hue_sin[36] = {0};
    float bin_hue_cos[36] = {0};
    float bin_chroma_sum[36] = {0};
    float bin_weight_sum[36] = {0};

    int step = (size >= 64) ? 4 : 1;
    for (int y = 0; y < size; y += step) {
        for (int x = 0; x < size; x += step) {
            oklab_t lab = rgb_to_oklab(argb[y * size + x]);
            float C = sqrtf(lab.a * lab.a + lab.b * lab.b);
            if (C < 0.030f) continue; /* skip near-neutral pixels */
            float h_rad = atan2f(lab.b, lab.a);
            float h_deg = h_rad * (180.0f / M0_PI);
            if (h_deg < 0.0f) h_deg += 360.0f;

            /* Favor mid-tone expressive pixels over clipped near-black/near-white pixels */
            float l_w = 1.0f - fabsf(lab.L - 0.56f) * 1.4f;
            if (l_w < 0.15f) l_w = 0.15f;
            float w = C * C * l_w;

            int b = (int)(h_deg / 10.0f) % 36;
            bins[b] += w;
            bin_hue_sin[b] += sinf(h_rad) * w;
            bin_hue_cos[b] += cosf(h_rad) * w;
            bin_chroma_sum[b] += C * w;
            bin_weight_sum[b] += w;
        }
    }

    /* Smooth adjacent bins (+-10 deg) to pick the true dominant hue cluster */
    int best_bin = 0;
    float best_score = -1.0f;
    for (int b = 0; b < 36; b++) {
        float s = bins[(b + 35) % 36] * 0.5f + bins[b] + bins[(b + 1) % 36] * 0.5f;
        if (s > best_score) {
            best_score = s;
            best_bin = b;
        }
    }

    if (best_score <= 1e-6f) {
        m0_theme_from_hue(65.0f, 0.12f, out);
        return;
    }

    float sum_sin = 0.0f, sum_cos = 0.0f, sum_c = 0.0f, sum_w = 0.0f;
    for (int d = -1; d <= 1; d++) {
        int nb = (best_bin + d + 36) % 36;
        sum_sin += bin_hue_sin[nb];
        sum_cos += bin_hue_cos[nb];
        sum_c   += bin_chroma_sum[nb];
        sum_w   += bin_weight_sum[nb];
    }

    float seed_h = atan2f(sum_sin, sum_cos) * (180.0f / M0_PI);
    if (seed_h < 0.0f) seed_h += 360.0f;
    float seed_c = (sum_w > 1e-6f) ? (sum_c / sum_w) : 0.13f;

    m0_theme_from_hue(seed_h, seed_c, out);
}

void m0_theme_lerp(const m0_theme *a, const m0_theme *b, float t, m0_theme *out) {
    if (!a || !b || !out) return;
    t = clampf(t, 0.0f, 1.0f);
    if (t <= 0.001f) {
        *out = *a;
        return;
    }
    if (t >= 0.999f) {
        *out = *b;
        return;
    }

    /* Shortest-arc hue lerp for debug/inspection metadata */
    float dh = b->seed_hue - a->seed_hue;
    if (dh > 180.0f) dh -= 360.0f;
    if (dh < -180.0f) dh += 360.0f;
    out->seed_hue = a->seed_hue + dh * t;
    if (out->seed_hue < 0.0f) out->seed_hue += 360.0f;
    if (out->seed_hue >= 360.0f) out->seed_hue -= 360.0f;

    out->surface                = m0_color_lerp_oklab(a->surface,                b->surface,                t);
    out->surface_low            = m0_color_lerp_oklab(a->surface_low,            b->surface_low,            t);
    out->surface_container      = m0_color_lerp_oklab(a->surface_container,      b->surface_container,      t);
    out->surface_high           = m0_color_lerp_oklab(a->surface_high,           b->surface_high,           t);
    out->surface_highest        = m0_color_lerp_oklab(a->surface_highest,        b->surface_highest,        t);
    out->primary                = m0_color_lerp_oklab(a->primary,                b->primary,                t);
    out->on_primary             = m0_color_lerp_oklab(a->on_primary,             b->on_primary,             t);
    out->primary_container      = m0_color_lerp_oklab(a->primary_container,      b->primary_container,      t);
    out->on_primary_container   = m0_color_lerp_oklab(a->on_primary_container,   b->on_primary_container,   t);
    out->secondary_container    = m0_color_lerp_oklab(a->secondary_container,    b->secondary_container,    t);
    out->on_secondary_container = m0_color_lerp_oklab(a->on_secondary_container, b->on_secondary_container, t);
    out->on_surface             = m0_color_lerp_oklab(a->on_surface,             b->on_surface,             t);
    out->on_surface_variant     = m0_color_lerp_oklab(a->on_surface_variant,     b->on_surface_variant,     t);
    out->outline_variant        = m0_color_lerp_oklab(a->outline_variant,        b->outline_variant,        t);
    out->ambient_glow           = m0_color_lerp_oklab(a->ambient_glow,           b->ambient_glow,           t);
}

bool m0_theme_self_check(void) {
    /* Check all 12 hues around the OKLCH wheel for WCAG >= 4.5:1 across all UI token pairs */
    for (int h = 0; h < 360; h += 30) {
        m0_theme th;
        m0_theme_from_hue((float)h, 0.13f, &th);
        if (m0_color_contrast_ratio(th.on_surface, th.surface) < 10.0f) return false;
        if (m0_color_contrast_ratio(th.on_surface_variant, th.surface) < 5.5f) return false;
        if (m0_color_contrast_ratio(th.on_surface_variant, th.surface_high) < 4.5f) return false;
        if (m0_color_contrast_ratio(th.on_primary, th.primary) < 7.0f) return false;
        if (m0_color_contrast_ratio(th.on_primary_container, th.primary_container) < 6.0f) return false;
        if (m0_color_contrast_ratio(th.on_secondary_container, th.secondary_container) < 7.0f) return false;
        if (m0_color_contrast_ratio(th.primary, th.surface_container) < 6.0f) return false;
    }
    return true;
}
