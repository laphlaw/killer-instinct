/* The camera of the projected stages (the rooftops and Sky Platform): how it
 * follows the fighters, its angles, and the actor projection. */

#ifndef KI_PROJECTED_MOTION_H
#define KI_PROJECTED_MOTION_H
#include "core/inline.h"
#include "layered_projection.h"
#include "projected_angles.h"
#include <stdlib.h>

/* The stage 6..9 camera (168a0/14138/18acc). The simulation keeps this
 * state, which can be copied. Sky Platform's scene has no animated world
 * objects; its starting points come from the assets. The world tick
 * handles actors off the plane and the stage-fall camera; the older planar
 * tick still refuses those. The timed rooftop opening supplies scripted yaw. Other camera
 * scripts and special focus are not modelled. Compile with -ffp-contract=off. The game supplies
 * shake, distance and actor positions; drawing never advances them. */
typedef struct {
    KiLayeredCamera camera;
    float origin[3];
    int32_t yaw_base, yaw_delta, pitch_base, pitch_delta;
    int32_t heading_bias, heading, yaw_velocity, height_rate;
    int32_t sky_phase, wobble_phase, saved_count;
} KiProjectedMotion;

/* 13C0 runs another actor pass without advancing the background.
 * The following display pass sees 622C set. Pass zero uses free motion. */
typedef struct {
    unsigned pass;
    bool extra, double_step, scripted_yaw;
} KiProjectedOpening;

typedef struct {
    float actor[2][3];
    int32_t distance, shake, ground_height;
    float origin_height, origin_limit;
    unsigned graphics_disable, double_step, special_focus, camera_script;
    bool snap;
    bool scripted_yaw;
} KiProjectedMotionInput;

/* 17214 keeps both actors' raw projection scales from the previous camera;
 * 16af4..16b0c averages them before moving the background camera. Do not
 * rebuild this from the fighters' scale>>9 sprite sizes. */
static inline int32_t ki_projected_actor_sort_scale(int32_t a, int32_t b) {
    return (int32_t)((uint32_t)a + (uint32_t)b) >> 1;
}

static inline int32_t ki_projected_angle(int32_t value) {
    if (value <= 0) {
        do {
            value += 411774;
        } while (value < 0);
    } else {
        while (value >= 411774) {
            value -= 411774;
        }
    }
    return value;
}

static inline void ki_projected_motion_origin(KiProjectedMotion *s) {
    const int32_t *q = s->camera.value;
    const float u = 1.0f / 65536.0f;
    float cx = ki_layered_source_cos((float)q[4] * u), sx = ki_layered_source_sin((float)q[4] * u);
    float cy = ki_layered_source_cos((float)q[5] * u), sy = ki_layered_source_sin((float)q[5] * u);
    float distance = (float)q[3] * u;
    s->origin[0] = (float)q[0] * u - (distance * sx) * cy;
    s->origin[1] = (float)q[1] * u + distance * sy;
    s->origin[2] = (float)q[2] * u - (distance * cx) * cy;
}

/* 176f0: the parallax skew uses the previous projection origin and basis,
 * before this tick's camera follow. Keep the float cancellation and sign. */
static inline int32_t ki_projected_motion_skew(const KiProjectedMotion *s) {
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
    float distance = remaining < 0.0f ? 0.0f : sqrtf(remaining);
    if (cross < 0.0f) {
        distance = -distance;
    }
    return (int32_t)lrintf(distance * 65536.0f) >> 3;
}

/* 13d90 resets only these camera and orientation fields, not the sky
 * (0x359b6), translations, projection controls, height_rate or the wobble
 * clock. */
static inline void ki_projected_motion_reset9(KiProjectedMotion *s) {
    s->camera.value[3] = 580000;
    s->camera.value[4] = 0;
    s->camera.value[5] = 30000;
    s->camera.value[6] = 0;
    s->yaw_base = 205887;
    s->yaw_delta = 0;
    s->pitch_base = 0;
    s->pitch_delta = 0;
    s->heading_bias = 0;
    s->heading = 0;
    s->yaw_velocity = 0;
}

typedef struct {
    unsigned active, player;
    int32_t distance;
} KiProjectedFallInput;

/* The inputs ki_projected_motion_tick_world supports. */
KI_ALWAYS_INLINE int ki_projected_motion_input_valid(const KiProjectedMotionInput *in,
                                                     unsigned count,
                                                     const KiProjectedFallInput *fall) {
    if (!count || count > 512 || in->special_focus || in->camera_script || in->distance < 0 ||
        in->shake < -128 || in->shake > 127) {
        return 0;
    }
    for (unsigned i = 0; i < 2; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            if (!isfinite(in->actor[i][j]) || fabsf(in->actor[i][j]) > 1024.0f) {
                return 0;
            }
        }
    }
    if (in->distance > 536805376 || in->ground_height < -536805376 ||
        in->ground_height > 536805376 || !isfinite(in->origin_height) ||
        !isfinite(in->origin_limit)) {
        return 0;
    }
    if (fall && (fall->active > 1 || fall->player > 1 || fall->distance <= 0)) {
        return 0;
    }
    return 1;
}

/* 17388: degree from integer tangent thresholds, all quadrants. The heading
 * follows the fighters' line unless it turns by 90 degrees or more. */
KI_ALWAYS_INLINE void ki_projected_motion_heading(KiProjectedMotion *s,
                                                  const KiProjectedMotionInput *in,
                                                  const int32_t actor[2][3]) {
    int32_t dx = actor[1][0] - actor[0][0], dz = actor[1][2] - actor[0][2];
    if (in->distance > 8192 && (dx || dz)) {
        int degree = 90;
        if (dx) {
            int64_t ratio = ((int64_t)llabs(dz) << 16) / llabs(dx);
            degree = 0;
            while (degree < 90 && ratio >= ki_projected_tangents[degree]) {
                ++degree;
            }
        }
        int32_t heading =
            (dx < 0 ? (dz < 0 ? 360 - degree : degree) : (dz < 0 ? 180 + degree : 180 - degree)) +
            s->heading_bias;
        if (heading >= 360) {
            heading -= 360;
        }
        int32_t delta = heading - s->heading;
        if (delta < -179) {
            delta += 360;
        } else if (delta >= 181) {
            delta -= 360;
        }
        if (delta < 0) {
            delta = -delta;
        }
        if (delta >= 90) {
            s->heading_bias = s->heading_bias ? 0 : 180;
        } else {
            s->heading = heading;
        }
    }
}

/* 16ef8 ordinary yaw; scripts/focus are unsupported. A fall looks along the
 * falling fighter's quadrant. */
KI_ALWAYS_INLINE void ki_projected_motion_yaw(KiProjectedMotion *s,
                                              const KiProjectedMotionInput *in,
                                              const int32_t actor[2][3], int falling,
                                              const KiProjectedFallInput *fall) {
    float degree = s->heading < 46    ? 0.0f
                   : s->heading < 136 ? 90.0f
                   : s->heading < 226 ? 180.0f
                   : s->heading < 316 ? 270.0f
                                      : 360.0f;
    int32_t extra = in->distance - 57344;
    if (extra < 0) {
        extra = 0;
    }
    float factor = 1.0f / ((float)extra / 65536.0f + 1.0f);
    float snap = (degree / 180.0f) * 3.1415927410125732f;
    float angle = ((float)s->heading / 180.0f) * 3.1415927410125732f;
    int32_t yaw =
        ki_projected_angle((int32_t)lrintf(((1.0f - factor) * snap + factor * angle) * 65536.0f));
    if (falling) {
        int32_t x = actor[fall->player][0], z = actor[fall->player][2];
        yaw = x < 0 ? (z < 0 ? 257357 : 360300) : (z < 0 ? 154415 : 51471);
    }
    int32_t delta = yaw - ki_projected_angle(s->yaw_delta);
    if (delta < -205886) {
        delta += 411774;
    } else if (delta >= 205888) {
        delta -= 411774;
    }
    if (in->snap) {
        s->yaw_delta = yaw;
        s->yaw_velocity = 0;
    } else {
        s->yaw_velocity += ((delta >> 5) - s->yaw_velocity) >> (falling ? 5 : 4);
        int32_t velocity = ki_layered_bounded(s->yaw_velocity, -6882, 6882);
        s->yaw_delta += velocity;
    }
}

/* 16e24: the pitch follows the camera distance and height, and the preceding
 * projection origin rather than this tick's. A fall below the floor pitches down. */
KI_ALWAYS_INLINE void ki_projected_motion_pitch(KiProjectedMotion *s,
                                                const KiProjectedMotionInput *in,
                                                const int32_t actor[2][3], int32_t height,
                                                int falling, const KiProjectedFallInput *fall) {
    int32_t *q = s->camera.value;
    float x = fabsf(s->origin[0]) - in->origin_limit;
    float y = s->origin[1] - in->origin_height;
    float z = fabsf(s->origin[2]) - in->origin_limit;
    float square = (x * x + y * y) + z * z;
    float pitch_term = (1.0f / (square + 1.0f)) * 0.8f;
    pitch_term = pitch_term + 0.0f;
    pitch_term = pitch_term * 65536.0f;
    int below = falling && actor[fall->player][1] < in->ground_height;
    int32_t desired = (q[3] >> 4) + (height >> 2) + (below ? -100000 : (int32_t)lrintf(pitch_term));
    int32_t pitch_step = (desired - s->pitch_delta) >> 4;
    if (below && pitch_step < -2000) {
        pitch_step = -2000;
    }
    s->pitch_delta = in->snap ? desired : s->pitch_delta + pitch_step;
    if (s->pitch_delta >= 83068) {
        s->pitch_delta = 83067;
    }
}

static inline int ki_projected_motion_tick_world(KiProjectedMotion *s,
                                                 const KiProjectedMotionInput *in, unsigned count,
                                                 int sky_platform,
                                                 const KiProjectedFallInput *fall) {
    if (!ki_projected_motion_input_valid(in, count, fall)) {
        return 0;
    }
    int falling = fall && fall->active;
    int32_t *q = s->camera.value;
    if (!in->graphics_disable) {
        int32_t actor[2][3];
        for (unsigned i = 0; i < 2; ++i) {
            for (unsigned j = 0; j < 3; ++j) {
                actor[i][j] = (int32_t)lrintf(in->actor[i][j] * 65536.0f);
            }
        }
        int32_t target_x = (actor[0][0] + actor[1][0]) >> 1;
        int32_t target_y = (actor[0][1] + actor[1][1]) >> 1;
        int32_t target_z = (actor[0][2] + actor[1][2]) >> 1;
        int32_t separation = (int32_t)lrintf((in->actor[0][1] - in->actor[1][1]) * 157286.40625f);
        if (separation < 0) {
            separation = -separation;
        }
        if (separation < in->distance) {
            separation = in->distance;
        }
        if (separation < 60304) {
            separation = 60304;
        }
        ki_projected_motion_heading(s, in, (const int32_t (*)[3])actor);
        if (falling) {
            target_x = actor[fall->player][0];
            target_z = actor[fall->player][2];
            separation = fall->distance;
        }
        /* 16b28..16cec: camera follow, height, previous pitch cosine. */
        q[0] = in->snap ? target_x : q[0] + ((target_x - q[0]) >> 3);
        q[2] = in->snap ? target_z : q[2] + ((target_z - q[2]) >> 3);
        int32_t height = target_y - in->ground_height - 62000;
        if (height < 0) {
            height = 0;
        }
        if (falling) {
            if (s->height_rate < 500) {
                s->height_rate += 3;
            }
            if (s->height_rate > 500) {
                s->height_rate = 500;
            }
            q[1] +=
                (int32_t)((int64_t)(actor[fall->player][1] + 21504 - q[1]) * s->height_rate / 500);
        } else {
            const int32_t camera_height = in->ground_height + height + 21504;
            q[1] = in->snap ? camera_height : q[1] + ((camera_height - q[1]) >> 3);
            s->height_rate = 60;
        }
        q[1] += in->shake * 256;
        float cosine = falling ? 1.0f : ki_layered_source_cos((float)q[5] * (1.0f / 65536.0f));
        int32_t target = (int32_t)lrintf((float)separation * cosine);
        int32_t step = (target - q[3]) >> (falling ? 5 : 3);
        int32_t limit = q[3] >> 6;
        if (limit < 2000) {
            limit = 2000;
        }
        if (step < -limit) {
            step = -limit;
        }
        if (in->double_step) {
            step *= 2;
        }
        /* 1782C..17A08. During the opening sweep the camera script
         * owns yaw and halves the distance step at 16CE4. */
        if (in->scripted_yaw) {
            step >>= 1;
        }
        q[3] = in->snap ? target : q[3] + step;
        ki_projected_motion_pitch(s, in, (const int32_t (*)[3])actor, height, falling, fall);
        if (!in->scripted_yaw) {
            ki_projected_motion_yaw(s, in, (const int32_t (*)[3])actor, falling, fall);
        }
        if (!in->snap) {
            s->wobble_phase = (s->wobble_phase + (in->double_step ? 4 : 2)) & 127;
        }
    }
    s->saved_count = q[12];
    q[12] = (int32_t)count;
    q[4] = ki_projected_angle(s->yaw_delta + s->yaw_base);
    q[5] = ki_projected_angle(s->pitch_delta + s->pitch_base);
    if (!in->graphics_disable) {
        if (sky_platform && !in->snap && ++s->sky_phase >= 50) {
            s->sky_phase = 0;
        }
        ki_projected_motion_origin(s);
    }
    return 1;
}

/* Preserve the old bounded planar entry point and all its rejection gates. */
static inline int ki_projected_motion_tick_planar(KiProjectedMotion *s,
                                                  const KiProjectedMotionInput *in, unsigned count,
                                                  int sky_platform) {
    if (in->actor[0][2] != 0.0f || in->actor[1][2] != 0.0f) {
        return 0;
    }
    return ki_projected_motion_tick_world(s, in, count, sky_platform, NULL);
}

/* Desert Rooftop has screen records (1882c) and no Sky Platform RLE sky
 * clock. Its world objects add their points before projection. */
static inline int ki_projected_motion_tick8(KiProjectedMotion *s, const KiProjectedMotionInput *in,
                                            unsigned count) {
    return ki_projected_motion_tick_planar(s, in, count, 0);
}

static inline int ki_projected_motion_tick9(KiProjectedMotion *s, const KiProjectedMotionInput *in,
                                            unsigned count) {
    return ki_projected_motion_tick_planar(s, in, count, 1);
}

static inline void ki_projected_motion_finish(KiProjectedMotion *s) {
    s->camera.value[12] = s->saved_count;
}
#endif
