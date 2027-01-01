#pragma once
#include "runtime/ai_clock/idle.h"

/* Additional paths in the 19D50 cosine and 19E1C sine pair. */
static inline unsigned roof_angle_cycles(int32_t angle) {
    float x = fabsf((float)angle / 65536.0f);
    unsigned cycles = 2 * (angle < 0);
    bool negative = angle < 0;
    while (x > 0x1.921fb6p+2f) {
        x -= 0x1.921fb6p+2f;
        cycles += 8;
    }
    if (x > 0x1.921fb6p+1f) {
        x = 0x1.921fb6p+2f - x;
        cycles += 3;
        negative = !negative;
    }
    return cycles + negative + 4 * (x > 0x1.921fb6p+0f);
}

/* 19F44 at 142C8. A nonzero scale took the entire 56-cycle path.
 * For rejected vertices determine which branch first dropped the point. */
static inline unsigned roof_projection(const KiGame *g) {
    unsigned stage = g->simulation.stage;
    const KiLayeredCamera *camera = &g->simulation.projected_motion.camera;
    const float (*world)[3] = stage == 6   ? g->projected_scene6.world
                              : stage == 7 ? g->projected_scene7.world
                                           : g->projected_scene8.world;
    const int32_t (*points)[3] = stage == 6   ? g->projected_scene6.projected
                                 : stage == 7 ? g->projected_scene7.projected
                                              : g->projected_scene8.projected;
    unsigned count = stage == 6   ? KI_CASTLE_ROOFTOP_POINTS
                     : stage == 7 ? KI_CHICAGO_ROOFTOP_POINTS
                                  : KI_DESERT_ROOFTOP_POINTS;
    KiLayeredProjection p = ki_layered_prepare_projection(camera);
    unsigned cycles = 285 + 56 * count + roof_angle_cycles(camera->value[4]) +
                      roof_angle_cycles(camera->value[5]);
    for (unsigned i = 0; i < count; i++) {
        if (points[i][2]) {
            continue;
        }
        float dx = world[i][0] - p.x, dz = world[i][2] - p.z, dy = world[i][1] - p.y;
        float rz = dx * p.sx + dz * p.cx;
        float depth = rz * p.cy - dy * p.sy;
        if (depth < 0.05f) {
            cycles -= 27;
            continue;
        }
        float size = (p.focal / depth) * 65536.0f;
        float px = ((dx * p.cx - dz * p.sx) * size) * p.scale + p.ox;
        float py = p.oy - ((rz * p.sy + dy * p.cy) * size) * p.scale;
        if (!(fabsf(px) < 144500000.0f)) {
            cycles -= 15;
        } else if (!(fabsf(py) < 144500000.0f)) {
            cycles -= 11;
        } else if (size < 0) {
            cycles -= 8;
        } else if (!(size < 144500000.0f)) {
            cycles -= 5;
        }
    }
    return cycles;
}

/* 176F0 uses the previous display basis. Cancellation can take
 * the negative remainder branch even on a centered camera. */
static inline unsigned roof_skew_cycles(const KiProjectedMotion *s) {
    float x = s->origin[0], z = s->origin[2];
    float angle = (float)s->camera.value[4] * (1.0f / 65536.0f);
    float cosine = ki_layered_source_cos(angle), sine = ki_layered_source_sin(angle);
    float square = x * x + z * z, axis_square = sine * sine + cosine * cosine;
    float cross = x * cosine - z * sine, along = x * sine + z * cosine;
    float projected = along * along;
    if (axis_square != 0.0f) {
        projected /= axis_square;
    }
    float remaining = square - projected;
    return (axis_square != 0.0f) + (remaining < 0.0f) + (cross < 0.0f);
}

static inline unsigned roof_camera_cycles(const KiProjectedMotion *m, unsigned pass, bool twice) {
    return 900739 + twice + (pass == 1 ? 1 : roof_skew_cycles(m));
}

/* READY only, 12DC through 14278. Both positive angles are below a
 * revolution during the opening. Nonpositive pitch takes the add path. */
static inline unsigned roof_setup_cycles(const KiProjectedMotion *m, unsigned camera, bool twice) {
    return 26 + 4 + camera + 13 + twice + 49 + 2 * (m->pitch_base + m->pitch_delta <= 0);
}

/* 1428C parallax setup, 142A4 single-update branch, 142D0..143B4
 * and 143BC..12E4. Chicago refreshes the monitor every tenth display. */
static inline unsigned roof_aux_cycles(unsigned stage, unsigned pass, bool twice) {
    unsigned layers = stage == 6 ? 1398 : stage == 7 ? 2088 : 1878;
    unsigned monitor = stage == 7 ? 29725 + 10363 * (pass % 10 == 0) + (pass % 180 == 0) : 15;
    return layers + (twice ? 0 : 7) + 28 + 11 + 12 + 7 + monitor + 19 + 14 + 14;
}
