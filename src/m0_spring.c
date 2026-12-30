#include "m0_spring.h"

#include <math.h>

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void m0_spring_init(m0_spring *s, float value, float stiffness, float damping) {
    s->value = value;
    s->velocity = 0.0f;
    s->target = value;
    s->stiffness = stiffness;
    s->damping = damping;
    s->active = false;
}

void m0_spring_init_preset(m0_spring *s, float value, m0_spring_preset preset) {
    switch (preset) {
        case M0_SPRING_SPATIAL_FAST:
            /* k=500, zeta=0.75 -> crisp playful overshoot (~2.8%) */
            m0_spring_init(s, value, 500.0f, 33.54f);
            break;
        case M0_SPRING_SPATIAL_DEFAULT:
            /* k=340, zeta=0.78 -> lively yet controlled (~2.0% overshoot) */
            m0_spring_init(s, value, 340.0f, 28.76f);
            break;
        case M0_SPRING_SPATIAL_SLOW:
            /* k=240, zeta=0.80 -> soft weighted rebound */
            m0_spring_init(s, value, 240.0f, 24.78f);
            break;
        case M0_SPRING_EFFECTS_FAST:
            /* k=520, zeta=1.00 -> critically damped, strictly zero overshoot */
            m0_spring_init(s, value, 520.0f, 45.61f);
            break;
        case M0_SPRING_EFFECTS_DEFAULT:
        default:
            /* k=280, zeta=1.00 -> smooth color crossfade, strictly zero overshoot */
            m0_spring_init(s, value, 280.0f, 33.47f);
            break;
    }
}

void m0_spring_set_target(m0_spring *s, float target) {
    s->target = target;
    if (fabsf(s->value - target) > 0.0005f || fabsf(s->velocity) > 0.0005f) {
        s->active = true;
    }
}

void m0_spring_snap(m0_spring *s, float value) {
    s->value = value;
    s->target = value;
    s->velocity = 0.0f;
    s->active = false;
}

bool m0_spring_step(m0_spring *s, float dt) {
    if (!s->active) return false;
    if (dt <= 0.0f) return true;
    if (dt > 0.05f) dt = 0.05f;

    /* 4 sub-steps keep semi-implicit Euler unconditionally crisp at 60Hz. */
    const int steps = 4;
    const float h = dt / (float)steps;
    for (int i = 0; i < steps; i++) {
        float disp = s->value - s->target;
        float accel = -s->stiffness * disp - s->damping * s->velocity;
        s->velocity += accel * h;
        s->value += s->velocity * h;
    }

    if (fabsf(s->value - s->target) < 0.0008f && fabsf(s->velocity) < 0.004f) {
        s->value = s->target;
        s->velocity = 0.0f;
        s->active = false;
        return false;
    }
    return true;
}

void m0_scroller_init(m0_scroller *sc, float min_pos, float max_pos) {
    sc->pos = min_pos;
    sc->vel = 0.0f;
    sc->min_pos = min_pos;
    sc->max_pos = (max_pos < min_pos) ? min_pos : max_pos;
    sc->dragging = false;
    sc->drag_start_pos = min_pos;
    sc->drag_start_y = 0.0f;
    sc->last_y = 0.0f;
}

void m0_scroller_begin_drag(m0_scroller *sc, float pointer_y) {
    sc->dragging = true;
    sc->drag_start_pos = sc->pos;
    sc->drag_start_y = pointer_y;
    sc->last_y = pointer_y;
    sc->vel = 0.0f;
}

void m0_scroller_drag(m0_scroller *sc, float pointer_y, float dt) {
    if (!sc->dragging) return;
    float raw_target = sc->drag_start_pos - (pointer_y - sc->drag_start_y);
    float new_pos = raw_target;

    /* Soft rubber-band resistance beyond list bounds. */
    if (new_pos < sc->min_pos) {
        float over = sc->min_pos - new_pos;
        new_pos = sc->min_pos - (over * 0.36f) / (1.0f + over * 0.008f);
    } else if (new_pos > sc->max_pos) {
        float over = new_pos - sc->max_pos;
        new_pos = sc->max_pos + (over * 0.36f) / (1.0f + over * 0.008f);
    }

    if (dt > 0.0005f) {
        float inst_v = (new_pos - sc->pos) / dt;
        sc->vel = sc->vel * 0.55f + inst_v * 0.45f;
        sc->vel = clampf(sc->vel, -1800.0f, 1800.0f);
    }
    sc->pos = new_pos;
    sc->last_y = pointer_y;
}

void m0_scroller_end_drag(m0_scroller *sc) {
    sc->dragging = false;
}

void m0_scroller_nudge(m0_scroller *sc, float delta) {
    sc->vel += delta * 6.5f;
    sc->vel = clampf(sc->vel, -1200.0f, 1200.0f);
}

bool m0_scroller_step(m0_scroller *sc, float dt) {
    if (sc->dragging) return true;
    if (dt <= 0.0f) return false;
    if (dt > 0.05f) dt = 0.05f;

    const int steps = 4;
    const float h = dt / (float)steps;
    for (int i = 0; i < steps; i++) {
        if (sc->pos < sc->min_pos || sc->pos > sc->max_pos) {
            float bound = (sc->pos < sc->min_pos) ? sc->min_pos : sc->max_pos;
            float disp = sc->pos - bound;
            float accel = -260.0f * disp - 28.0f * sc->vel;
            sc->vel += accel * h;
            sc->pos += sc->vel * h;
        } else {
            sc->pos += sc->vel * h;
            sc->vel *= expf(-4.6f * h);
        }
    }

    if (sc->pos >= sc->min_pos && sc->pos <= sc->max_pos && fabsf(sc->vel) < 2.0f) {
        sc->vel = 0.0f;
        return false;
    }
    if ((sc->pos < sc->min_pos || sc->pos > sc->max_pos)) {
        float bound = (sc->pos < sc->min_pos) ? sc->min_pos : sc->max_pos;
        if (fabsf(sc->pos - bound) < 0.25f && fabsf(sc->vel) < 2.0f) {
            sc->pos = bound;
            sc->vel = 0.0f;
            return false;
        }
    }
    return true;
}

bool m0_spring_self_check(void) {
    /* 1. Spatial spring: mild expressive overshoot + clean convergence */
    m0_spring sp_spatial;
    m0_spring_init_preset(&sp_spatial, 0.0f, M0_SPRING_SPATIAL_FAST);
    m0_spring_set_target(&sp_spatial, 1.0f);
    float max_spatial = 0.0f;
    for (int i = 0; i < 120; i++) {
        m0_spring_step(&sp_spatial, 1.0f / 60.0f);
        if (sp_spatial.value > max_spatial) max_spatial = sp_spatial.value;
    }
    if (fabsf(sp_spatial.value - 1.0f) > 0.01f) return false;
    if (max_spatial <= 1.005f || max_spatial > 1.08f) return false;

    /* 2. Effects spring: strictly zero overshoot + clean convergence */
    m0_spring sp_effects;
    m0_spring_init_preset(&sp_effects, 0.0f, M0_SPRING_EFFECTS_DEFAULT);
    m0_spring_set_target(&sp_effects, 1.0f);
    for (int i = 0; i < 150; i++) {
        m0_spring_step(&sp_effects, 1.0f / 60.0f);
        if (sp_effects.value > 1.0008f) return false;
    }
    if (fabsf(sp_effects.value - 1.0f) > 0.01f) return false;

    /* 3. Scroller overscroll rubber-band rebound */
    m0_scroller sc;
    m0_scroller_init(&sc, 0.0f, 200.0f);
    m0_scroller_begin_drag(&sc, 100.0f);
    m0_scroller_drag(&sc, 180.0f, 1.0f / 60.0f); /* drag down past top bound */
    if (sc.pos >= 0.0f) return false;            /* must allow rubber-band < 0 */
    m0_scroller_end_drag(&sc);
    for (int i = 0; i < 120; i++) {
        m0_scroller_step(&sc, 1.0f / 60.0f);
    }
    if (fabsf(sc.pos) > 0.5f) return false;      /* must rebound cleanly to 0 */
    return true;
}
