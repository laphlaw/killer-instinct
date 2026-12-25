/* The background scenes of the projected stages (the rooftops and Sky
 * Platform): their animated parts, sorting, checks on loaded state, and the
 * feedback image some of them draw into. */

#ifndef KI_PROJECTED_SCENE_H
#define KI_PROJECTED_SCENE_H
#include "layered_projection.h"
#include "projected_motion.h"
#include "projected_world.h"
#include "projected_screen.h"
#include "projected_fall.h"
#include <string.h>

/* The including file may define this to check two points at a time. */
#ifndef KI_PROJECTED_PAIRED_BOUNDS
#define KI_PROJECTED_PAIRED_BOUNDS 0
#endif

#define KI_SKY_PLATFORM_POINTS 73

/* Copyable game-owned Sky Platform scene. Source world is static; retaining its seed
 * here keeps the platform-independent tick/checkpoint API free of asset pointers.
 * Projected x/y must survive near-plane rejection, including checkpoint restore. */
typedef struct {
    float world[KI_SKY_PLATFORM_POINTS][3];
    int32_t projected[KI_SKY_PLATFORM_POINTS][3];
    unsigned initialized;
} KiProjectedScene9;

static inline void ki_projected_scene9_tick(KiProjectedScene9 *s, const KiLayeredCamera *c) {
    assert(s->initialized);
    ki_layered_project_count(c, s->world, s->projected, KI_SKY_PLATFORM_POINTS);
}

#define KI_DESERT_ROOFTOP_STATIC_POINTS 435
#define KI_DESERT_ROOFTOP_POINTS 443

/* Mode 2 has four paired vertices, scrolling descriptors and a sort carry
 * that keeps the order stable. order[] holds child slots of root 0, not
 * pointers. Assets and draw counters are not part of the game state. */
typedef struct {
    float world[KI_DESERT_ROOFTOP_POINTS][3];
    int32_t projected[KI_DESERT_ROOFTOP_POINTS][3];
    KiProjectedWorld8 objects;
    KiProjectedScreen8 screen;
    uint32_t order[8];
    unsigned initialized;
} KiProjectedScene8;

static inline unsigned ki_projected_scene8_anchor(unsigned slot) {
    static const unsigned anchor[8] = {32, 65, 98, 131, 329, 364, 399, 434};
    assert(slot < 8);
    return anchor[slot];
}

static inline void ki_projected_scene8_sort(KiProjectedScene8 *s) {
    int swapped;
    do {
        swapped = 0;
        for (unsigned i = 1; i < 8; ++i) {
            unsigned x = ki_projected_scene8_anchor(s->order[i - 1]),
                     y = ki_projected_scene8_anchor(s->order[i]);
            if (s->projected[y][2] < s->projected[x][2]) {
                uint32_t t = s->order[i - 1];
                s->order[i - 1] = s->order[i];
                s->order[i] = t;
                swapped = 1;
            }
        }
    } while (swapped);
}

/* Check a copied or loaded scene before any indexed use. Right after boot the
 * projected words can hold anything; only after a tick is the scale known
 * to be bounded and nonnegative. */
static inline int ki_projected_scene8_valid(const KiProjectedScene8 *z, int projected) {
    if (z->initialized != 1) {
        return 0;
    }
    for (unsigned i = 0; i < KI_DESERT_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!isfinite(z->world[i][j]) || fabsf(z->world[i][j]) > 1024.0f) {
                return 0;
            }
        }
        if (projected && (z->projected[i][2] < 0 || z->projected[i][2] > 144500000)) {
            return 0;
        }
    }
    unsigned seen = 0;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned slot = z->order[i];
        if (slot >= 8 || (seen & (1u << slot))) {
            return 0;
        }
        seen |= 1u << slot;
    }
    if (z->objects.yaw_frame < -10 || z->objects.yaw_frame > 30) {
        return 0;
    }
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *r = z->objects.object[i].value;
        if (r[3] != KI_DESERT_ROOFTOP_STATIC_POINTS + (int32_t)i * 2 || r[4] < 0 || r[4] >= 124 ||
            (r[4] & 1) || r[5] < 0 || r[5] >= 256 || r[8] < 0 || r[8] >= 256 || r[11] != 1 ||
            r[14] < 0 || r[14] > 1 || r[16] < 0 || r[16] >= 20 || r[6] < 0 || r[6] > 4096 ||
            r[9] < 0 || r[9] > 4096 || r[7] < -255 || r[7] > 255 || r[10] < -255 || r[10] > 255) {
            return 0;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (z->screen.x[i] < 0 || z->screen.x[i] >= 960) {
            return 0;
        }
    }
    return 1;
}

/* 19c3c writes only the height and paired-point index; other descriptor words
 * stay. Called after the scene bundle reloads, not on every draw. */
static inline void ki_projected_scene8_objects_reset(KiProjectedScene8 *s) {
    for (unsigned i = 0; i < 4; ++i) {
        s->objects.object[i].value[1] = 917504 + 0x4ccc;
        s->objects.object[i].value[3] = KI_DESERT_ROOFTOP_STATIC_POINTS + (int32_t)i * 2;
    }
}

/* Motion is advanced by simulation first; skew is from its preceding basis.
 * This is the single scene advancement path for native ticks and replay. */
static inline void ki_projected_scene8_advance(KiProjectedScene8 *s, const KiProjectedMotion *m,
                                               int32_t skew, int32_t shake) {
    assert(s->initialized);
    ki_projected_screen8_tick(&s->screen, m->yaw_base + m->yaw_delta,
                              m->pitch_base + m->pitch_delta, skew, shake);
    ki_projected_world8_tick(&s->objects, &m->camera);
    ki_projected_world8_points(&s->objects, s->world, KI_DESERT_ROOFTOP_POINTS, 1.4f, 14.0f);
}

static inline void ki_projected_scene8_tick(KiProjectedScene8 *s, const KiProjectedMotion *m,
                                            int32_t skew, int32_t shake) {
    ki_projected_scene8_advance(s, m, skew, shake);
    ki_layered_project_count(&m->camera, s->world, s->projected, KI_DESERT_ROOFTOP_POINTS);
    ki_projected_scene8_sort(s);
}

#define KI_CASTLE_ROOFTOP_STATIC_POINTS 446
#define KI_CASTLE_ROOFTOP_POINTS 462

/* Mode1 owns eight object pairs, the screen effect and nine-slot mixed sort
 * carry. Actor sort key is supplied from the preceding camera's raw projections.
 * Slot8 is the actor leaf; all point/slot references are indices, not pointers. */
typedef struct {
    float world[KI_CASTLE_ROOFTOP_POINTS][3];
    int32_t projected[KI_CASTLE_ROOFTOP_POINTS][3];
    KiProjectedWorld6 objects;
    KiProjectedScreen6 screen;
    uint32_t order[9];
    int32_t actor_scale;
    unsigned initialized;
} KiProjectedScene6;

static inline int32_t ki_projected_scene6_scale(const KiProjectedScene6 *s, unsigned slot) {
    static const unsigned anchor[8] = {216, 442, 218, 443, 344, 444, 342, 445};
    assert(slot < 9);
    return slot == 8 ? s->actor_scale : s->projected[anchor[slot]][2];
}

static inline void ki_projected_scene6_sort(KiProjectedScene6 *s) {
    int swapped;
    do {
        swapped = 0;
        for (unsigned i = 1; i < 9; ++i) {
            if (ki_projected_scene6_scale(s, s->order[i]) <
                ki_projected_scene6_scale(s, s->order[i - 1])) {
                uint32_t t = s->order[i - 1];
                s->order[i - 1] = s->order[i];
                s->order[i] = t;
                swapped = 1;
            }
        }
    } while (swapped);
}

static inline int ki_projected_scene6_valid(const KiProjectedScene6 *s, int projected) {
    if (s->initialized != 1) {
        return 0;
    }
    for (unsigned i = 0; i < KI_CASTLE_ROOFTOP_POINTS; ++i) {
        /* Positive binary32 encodings are ordered by magnitude. This also
         * rejects infinities and NaNs without a separate FPU comparison. */
        uint32_t bits[3];
        memcpy(bits, s->world[i], sizeof bits);
        for (unsigned j = 0; j < 3; ++j) {
            if ((bits[j] & UINT32_C(0x7fffffff)) > UINT32_C(0x44800000)) {
                return 0;
            }
        }
        if (projected && (s->projected[i][2] < 0 || s->projected[i][2] > 144500000)) {
            return 0;
        }
    }
    unsigned seen = 0;
    for (unsigned i = 0; i < 9; ++i) {
        unsigned slot = s->order[i];
        if (slot >= 9 || (seen & (1u << slot))) {
            return 0;
        }
        seen |= 1u << slot;
    }
    if (s->objects.elapsed < 0 || s->objects.elapsed >= 240 || s->objects.target_index < 0 ||
        s->objects.target_index >= 9 || s->objects.reset_counter) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t *r = s->objects.object[i].value;
        if (r[3] != KI_CASTLE_ROOFTOP_STATIC_POINTS + (int32_t)i * 2 || r[4] < 0 || r[4] >= 40 ||
            r[5] < 0 || r[5] >= 256 || r[8] < 0 || r[8] >= 256 || r[11] != 2 || r[6] < 0 ||
            r[6] > 4096 || r[9] < 0 || r[9] > 4096 || r[7] < -255 || r[7] > 255 || r[10] < -255 ||
            r[10] > 255) {
            return 0;
        }
    }
    const KiProjectedScreen6 *z = &s->screen;
    return z->center >= -320 && z->center < 960 && z->vertical_shift >= -4096 &&
           z->vertical_shift <= 4096 && z->y >= -4096 && z->y <= 4096 && z->pan[0] >= -4096 &&
           z->pan[0] <= 4096 && z->pan[1] >= -4096 && z->pan[1] <= 4096 && z->x >= 0 &&
           z->x < 960 && z->elapsed >= 0 && z->elapsed < 3 && z->frame >= 0 && z->frame < 3 &&
           z->delay >= 0 && z->delay <= 250 && z->draw_frame >= 0 && z->draw_frame < 3 &&
           z->draw_enabled >= 0 && z->draw_enabled <= 1 &&
           (z->flash_latch == 0 || z->flash_latch == 10) &&
           (z->flash_request == 0 || z->flash_request == 10);
}

static inline void ki_projected_scene6_advance(KiProjectedScene6 *s, KiProjectedMotion *m,
                                               int32_t skew, int32_t shake,
                                               const int32_t actor_x[2], const int32_t actor_z[2]) {
    assert(s->initialized);
    ki_projected_screen6_tick(&s->screen, m->yaw_base + m->yaw_delta,
                              m->pitch_base + m->pitch_delta, skew, shake);
    ki_projected_world6_tick(&s->objects);
    m->camera.value[12] = KI_CASTLE_ROOFTOP_POINTS; /* 1993c, restored by motion_finish. */
    ki_projected_world6_points(&s->objects, s->world, KI_CASTLE_ROOFTOP_POINTS, actor_x, actor_z,
                               2.4f, 14.0f);
}

static inline void ki_projected_scene6_project(KiProjectedScene6 *s, const KiProjectedMotion *m,
                                               int32_t actor_scale) {
    ki_layered_project_count(&m->camera, s->world, s->projected, KI_CASTLE_ROOFTOP_POINTS);
    s->actor_scale = actor_scale;
    ki_projected_scene6_sort(s);
}

static inline void ki_projected_scene6_tick(KiProjectedScene6 *s, KiProjectedMotion *m,
                                            int32_t skew, int32_t shake, const int32_t actor_x[2],
                                            const int32_t actor_z[2], int32_t actor_scale) {
    ki_projected_scene6_advance(s, m, skew, shake, actor_x, actor_z);
    ki_projected_scene6_project(s, m, actor_scale);
}

#define KI_CHICAGO_ROOFTOP_POINTS 455
#define KI_CHICAGO_ROOFTOP_FEEDBACK_PIXELS (58 * 39)
#define KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS (KI_CHICAGO_ROOFTOP_FEEDBACK_PIXELS / 2)

/* Mode 0: a fixed world, the projection seeds and eight screen records. This
 * scene has no animated world objects or sort carry. */
typedef struct {
    float world[KI_CHICAGO_ROOFTOP_POINTS][3];
    int32_t projected[KI_CHICAGO_ROOFTOP_POINTS][3];
    KiProjectedScreen7 screen;
    /*160cc/161ec runs after the normal scene draw. draw_* retains the
     * panorama installed by the preceding tick, independent of rendering. */
    int32_t monitor_elapsed, monitor_frame, monitor_draw_frame;
    unsigned monitor_installed, monitor_draw_installed;
    /*1613c writes a58x39 BGR555 feedback image after actors, before HUD.
     * Packed pairs keep the portable scalar checkpoint format compact.
     * draw_feedback is the preceding image used by this tick's panorama. */
    uint32_t feedback[KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS],
        draw_feedback[KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS];
    unsigned feedback_installed, draw_feedback_installed, feedback_tick;
    unsigned initialized;
} KiProjectedScene7;

static inline int ki_projected_scene7_controls_valid(const KiProjectedScene7 *s) {
    static const int32_t x[6] = {360, 380, 67, 770, 790, 480},
                         duration[6] = {20, 15, 30, 20, 19, 19};
    if (s->initialized != 1 || s->monitor_elapsed < 0 || s->monitor_elapsed >= 10 ||
        s->monitor_frame < 0 || s->monitor_frame >= 18 || s->monitor_draw_frame < 0 ||
        s->monitor_draw_frame >= 18 || s->monitor_installed > 1 || s->monitor_draw_installed > 1 ||
        s->feedback_installed > 1 || s->draw_feedback_installed > 1) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        /* Every immutable source descriptor has zero pause/repeat/delay. */
        if (s->screen.delay[i] != 0 || s->screen.x[i] < 0 || s->screen.x[i] >= 960) {
            return 0;
        }
        if (i < 6) {
            if (s->screen.x[i] != x[i] || s->screen.elapsed[i] < 0 ||
                s->screen.elapsed[i] >= duration[i] || s->screen.frame[i] < 0 ||
                s->screen.frame[i] > 1 || s->screen.draw_frame[i] < 0 ||
                s->screen.draw_frame[i] > 1) {
                return 0;
            }
        } else if (s->screen.elapsed[i] || s->screen.frame[i] || s->screen.draw_frame[i]) {
            return 0;
        }
    }
    return 1;
}

static inline int ki_projected_scene7_valid(const KiProjectedScene7 *s, int projected) {
    if (!ki_projected_scene7_controls_valid(s)) {
        return 0;
    }
    if (KI_PROJECTED_PAIRED_BOUNDS) {
        uint32_t flags = 0;
        for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS; ++i) {
            flags |= s->feedback[i] | s->draw_feedback[i];
        }
        if (flags & 0x80008000u) {
            return 0;
        }
        uint64_t invalid = 0;
        for (unsigned i = 0; i + 1 < KI_CHICAGO_ROOFTOP_POINTS; i += 2) {
            uint64_t a, b, c;
            const unsigned char *src = (const unsigned char *)&s->world + i * sizeof(s->world[0]);
            memcpy(&a, src, 8);
            memcpy(&b, src + 8, 8);
            memcpy(&c, src + 16, 8);
            const uint64_t magnitude = UINT64_C(0x7fffffff7fffffff),
                           limit = UINT64_C(0x3b7fffff3b7fffff);
            invalid |=
                ((a & magnitude) + limit) | ((b & magnitude) + limit) | ((c & magnitude) + limit);
            if (projected && ((unsigned)s->projected[i][2] > 144500000u ||
                              (unsigned)s->projected[i + 1][2] > 144500000u)) {
                return 0;
            }
        }
        if (invalid & UINT64_C(0x8000000080000000)) {
            return 0;
        }
        if (KI_CHICAGO_ROOFTOP_POINTS & 1) {
            unsigned last = KI_CHICAGO_ROOFTOP_POINTS - 1;
            for (unsigned j = 0; j < 3; ++j) {
                uint32_t bits;
                memcpy(&bits, &s->world[last][j], sizeof bits);
                if ((bits & 0x7fffffffu) > 0x44800000u) {
                    return 0;
                }
            }
            if (projected && (unsigned)s->projected[last][2] > 144500000u) {
                return 0;
            }
        }
    } else {
        for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS; ++i) {
            if ((s->feedback[i] | s->draw_feedback[i]) & 0x80008000u) {
                return 0;
            }
        }
        for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_POINTS; ++i) {
            for (unsigned j = 0; j < 3; ++j) {
                if (!isfinite(s->world[i][j]) || fabsf(s->world[i][j]) > 1024.0f) {
                    return 0;
                }
            }
            if (projected && (s->projected[i][2] < 0 || s->projected[i][2] > 144500000)) {
                return 0;
            }
        }
    }
    return 1;
}

static inline void ki_projected_scene7_monitor_tick(KiProjectedScene7 *s, int disabled) {
    s->monitor_draw_frame = s->monitor_frame;
    s->monitor_draw_installed = s->monitor_installed;
    memcpy(s->draw_feedback, s->feedback, sizeof s->feedback);
    s->draw_feedback_installed = s->feedback_installed;
    if (disabled) {
        return; /*14378 bypasses160cc during the fall movie. */
    }
    if (++s->monitor_elapsed == 10) {
        s->monitor_elapsed = 0;
        s->monitor_frame = (s->monitor_frame + 1) % 18;
        s->monitor_installed = 1;
    }
}

/* The feedback image comes from drawing: the caller passes the finished scene,
 * before the HUD, once per tick that advances. The first function takes
 * BGR555; the RGBA5551 one takes the same channel halves. Stepping the game
 * without drawing cannot produce this image. */
/* RGBA5551 source channel halves, including the original low-bit truncation.
 * Each channel sum is at most30; no cross-channel carry is introduced. */
static inline uint32_t ki_projected_feedback_half_rgba(uint16_t v) {
    return ((v >> 12) & 15u) | ((v >> 2) & 0x1e0u) | (((uint32_t)v << 8) & 0x3c00u);
}

static inline void ki_projected_scene7_feedback_format(KiProjectedScene7 *s, unsigned tick,
                                                       const uint16_t pixels[76800],
                                                       unsigned rgba) {
    if (s->feedback_installed && s->feedback_tick == tick) {
        return;
    }
    for (unsigned y = 0; y < 39; ++y) {
        for (unsigned x = 0; x < 58; ++x) {
            unsigned at = y * 58 + x, src = y * 6 * 320 + 15 + x * 5;
            uint32_t color =
                rgba ? ki_projected_feedback_half_rgba(pixels[src]) +
                           ki_projected_feedback_half_rgba(pixels[src + 2])
                     : ((pixels[src] & 0x7bdeu) >> 1) + ((pixels[src + 2] & 0x7bdeu) >> 1);
            if (!(at & 1)) {
                s->feedback[at / 2] = color;
            } else {
                s->feedback[at / 2] |= color << 16;
            }
        }
    }
    s->feedback_tick = tick;
    s->feedback_installed = 1;
}

static inline void ki_projected_scene7_feedback(KiProjectedScene7 *s, unsigned tick,
                                                const uint16_t pixels[76800]) {
    ki_projected_scene7_feedback_format(s, tick, pixels, 0);
}

static inline void ki_projected_scene7_feedback_rgba(KiProjectedScene7 *s, unsigned tick,
                                                     const uint16_t pixels[76800]) {
    ki_projected_scene7_feedback_format(s, tick, pixels, 1);
}

static inline void ki_projected_scene7_advance(KiProjectedScene7 *s, const KiProjectedMotion *m,
                                               int32_t skew, int32_t shake) {
    assert(s->initialized);
    ki_projected_screen7_tick(&s->screen, m->yaw_base + m->yaw_delta,
                              m->pitch_base + m->pitch_delta, skew, shake);
}

static inline void ki_projected_scene7_tick(KiProjectedScene7 *s, const KiProjectedMotion *m,
                                            int32_t skew, int32_t shake) {
    ki_projected_scene7_advance(s, m, skew, shake);
    ki_layered_project_count(&m->camera, s->world, s->projected, KI_CHICAGO_ROOFTOP_POINTS);
}

/*144a0: each repeat reprojects the building at a higher camera. The caller
 * restores camera Y, but the final projection/origin survive to the next tick. */
static inline void ki_projected_scene7_fall_step(KiProjectedMotion *m, const float world[][3],
                                                 int32_t projected[][3]) {
    m->camera.value[1] += ki_projected_fall_parameters(7)->camera_y_offset;
    ki_layered_project_count(&m->camera, world, projected, KI_CHICAGO_ROOFTOP_POINTS);
    ki_projected_motion_origin(m);
}

static inline void ki_projected_scene7_fall_tick(KiProjectedScene7 *s, KiProjectedMotion *m) {
    const KiProjectedFallParameters *fall = ki_projected_fall_parameters(7);
    int32_t y = m->camera.value[1];
    /* Each projection overwrites the same destinations. The intermediate
     * views are consumed by the renderer, while simulation retains only
     * the last projection and origin for the next camera update. */
    if (fall->background_repeats) {
        m->camera.value[1] += fall->background_repeats * fall->camera_y_offset;
        ki_layered_project_count(&m->camera, s->world, s->projected, KI_CHICAGO_ROOFTOP_POINTS);
        ki_projected_motion_origin(m);
    }
    m->camera.value[1] = y;
}
#endif
