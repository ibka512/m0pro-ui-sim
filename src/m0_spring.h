#ifndef M0_SPRING_H
#define M0_SPRING_H

#include <stdbool.h>

typedef struct {
    float value;
    float velocity;
    float target;
    float stiffness;
    float damping;
    bool active;
} m0_spring;

typedef struct {
    float pos;
    float vel;
    float min_pos;
    float max_pos;
    bool dragging;
    float drag_start_pos;
    float drag_start_y;
    float last_y;
} m0_scroller;

/* Material 3 Expressive dual-spring tokens:
 * - Spatial springs: slight expressive overshoot (zeta ~0.75-0.80) for motion, morphs, rebound.
 * - Effects springs: critically damped (zeta = 1.0, ZERO overshoot) for color, alpha, wave amp. */
typedef enum {
    M0_SPRING_SPATIAL_FAST = 0,    /* play/pause shape morph, toggle thumb */
    M0_SPRING_SPATIAL_DEFAULT = 1, /* cover morph, swipe, quick settings sheet */
    M0_SPRING_SPATIAL_SLOW = 2,    /* soft overscroll rebound */
    M0_SPRING_EFFECTS_FAST = 3,    /* volume HUD alpha, wave amplitude, button tint */
    M0_SPRING_EFFECTS_DEFAULT = 4  /* dynamic tonal theme crossfade */
} m0_spring_preset;

void m0_spring_init(m0_spring *s, float value, float stiffness, float damping);
void m0_spring_init_preset(m0_spring *s, float value, m0_spring_preset preset);
void m0_spring_set_target(m0_spring *s, float target);
void m0_spring_snap(m0_spring *s, float value);
bool m0_spring_step(m0_spring *s, float dt);

void m0_scroller_init(m0_scroller *sc, float min_pos, float max_pos);
void m0_scroller_begin_drag(m0_scroller *sc, float pointer_y);
void m0_scroller_drag(m0_scroller *sc, float pointer_y, float dt);
void m0_scroller_end_drag(m0_scroller *sc);
void m0_scroller_nudge(m0_scroller *sc, float delta);
bool m0_scroller_step(m0_scroller *sc, float dt);

/* Self-check assertions for spring convergence and rubber-band overscroll. */
bool m0_spring_self_check(void);

#endif
