#pragma once
#include "castle_display.h"
#include "core/simulation/layered_effect_projection.h"

/* 14150..14158 on the three active rooftop routes. The old display
 * supplies the basis for skew and zoom, even after an extra update.
 * Positions for 17214 come from this update's world actors. */
static inline bool roof_active_camera(const KiProjectedMotion *old, const KiGame *game,
                                      unsigned pass, bool twice, unsigned shake, unsigned *cost) {
    const KiSimulation *s = &game->simulation;
    const KiProjectedMotion *m = &s->projected_motion;
    if (!clock_rooftop_stage(s->stage) || !pass || s->stage_fall_ticks ||
        s->stage_fall_scene.disabled || old->yaw_delta < 0 || old->yaw_delta >= 411774 ||
        m->heading < 0 || m->heading >= 46) {
        return false;
    }
    int32_t actor[2][3];
    float v[2][3];
    for (unsigned i = 0; i < 2; ++i) {
        const KiFighter *f = &s->fighters[i];
        ki_layered_effect_world_point(s->stage, f->x_q8, f->elevation_q8, 68608 + f->depth_q8,
                                      v[i]);
        for (unsigned j = 0; j < 3; ++j) {
            actor[i][j] = (int32_t)lrintf(v[i][j] * 65536.0f);
        }
    }
    /* 171A0 clamps vertical separation against distance then the minimum zoom. */
    int distance = s->separation_distance_q8;
    int separation = (int)lrintf((v[0][1] - v[1][1]) * 157286.40625f);
    unsigned vertical = 28 + (separation < 0);
    if (separation < 0) {
        separation = -separation;
    }
    if (separation < distance) {
        separation = distance;
        ++vertical;
    }
    if (separation < 60304) {
        separation = 60304;
        ++vertical;
    }
    /* The 17440 tangent search executes eight instructions per
     * successful comparison. Reject unobserved heading quadrants. */
    int dx = actor[1][0] - actor[0][0], dz = actor[1][2] - actor[0][2];
    unsigned heading = 13;
    if (distance > 8192) {
        if (!dx || dz < 0) {
            return false;
        }
        int64_t ratio = ((int64_t)dz << 16) / llabs(dx);
        int degree = 0;
        while (degree < 90 && ratio >= ki_projected_tangents[degree]) {
            ++degree;
        }
        int angle = (dx < 0 ? degree : 180 - degree) + old->heading_bias;
        int delta = angle % 360 - old->heading;
        if (delta < 0 || delta > 180 || (delta >= 90 && delta != 180)) {
            return false;
        }
        heading = 145 + 8 * degree + (angle >= 360);
    }
    unsigned length = ki_cpu_ai_rooftop_sweep()[0];
    bool scripted = pass <= length;
    /* 1782C stops spinning after the final 36 displays of deceleration. */
    unsigned sweep = pass > length + 36 ? 8
                     : scripted         ? (pass == length ? 900077 : 900068)
                                        : 900029 + 2 * (pass <= length + 9 || pass == length + 36);
    int x = (actor[0][0] + actor[1][0]) >> 1, z = (actor[0][2] + actor[1][2]) >> 1;
    unsigned origin = !x ? 37 : !z ? 39 : 109;
    int ground = s->stage == KI1_STAGE_CHICAGO_ROOFTOP ? 943718 : 917504;
    int height = ((actor[0][1] + actor[1][1]) >> 1) - ground - 62000;
    int zoom = old->camera.value[3];
    float cosine = ki_layered_source_cos((float)old->camera.value[5] / 65536.0f);
    int step = ((int)lrintf((float)separation * cosine) - zoom) >> 3;
    int limit = zoom >> 6;
    unsigned follow = 92 + shake + (height < 0) + (limit <= 2000) + 3 * (step < 0) +
                      (step <= -(limit < 2000 ? 2000 : limit)) + twice + scripted;
    /* 16D94 only runs after release of the scripted yaw. */
    unsigned yaw =
        scripted ? 0 : 88 + (distance < 57344) + 4 * !m->heading + 2 * (old->yaw_delta > 0);
    *cost = 266 + vertical + heading + 16 - 2 * (old->yaw_delta > 0) + sweep + 48 +
            roof_skew_cycles(old) + origin + follow + 29 + 2 * scripted + yaw;
    return true;
}
