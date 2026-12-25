#pragma once
#include "core/render/projected_motion.h"
#include "ki2_ultra_camera.h"

/* Run Cinder's runtime6 twice with identical positions: actual hit heights and
 * ground heights. Their difference transfers its launch trajectory without
 * replacing KI2's ground framing, yaw, bob or movement limits. */
typedef struct {
    KiProjectedMotion raised, ground;
    int32_t desired[3], applied[3]; /* Y, distance, pitch */
    unsigned initialized, ultra_active;
} Ki2LaunchCamera;

enum { KI2_LAUNCH_CAMERA_BYTES = 248 };

static inline void ki2_launch_camera_reset(Ki2LaunchCamera *s) {
    memset(s, 0, sizeof *s);
    s->ground.camera =
        (KiLayeredCamera){{0, 939008, 0, 0, 0, 0, 0, 1966080, 524288, 524288, 0, 0, 31}};
    ki_projected_motion_reset9(&s->ground);
    s->raised = s->ground;
    s->initialized = 1;
}

static inline int ki2_launch_camera_tick(Ki2LaunchCamera *s, const KiProjectedMotionInput *in) {
    if (!s->initialized) {
        ki2_launch_camera_reset(s);
    }
    KiProjectedMotionInput flat = *in;
    flat.actor[0][1] = flat.actor[1][1] = 14.0f;
    if (!ki_projected_motion_tick_world(&s->raised, in, 435, 0, NULL) ||
        !ki_projected_motion_tick_world(&s->ground, &flat, 435, 0, NULL)) {
        return 0;
    }
    ki_projected_motion_finish(&s->raised);
    ki_projected_motion_finish(&s->ground);
    const unsigned field[3] = {1, 3, 5};
    for (unsigned i = 0; i < 3; ++i) {
        s->desired[i] = s->raised.camera.value[field[i]] - s->ground.camera.value[field[i]];
    }
    return 1;
}

static inline int32_t ki2_launch_camera_distance(const Ki2LaunchCamera *s, int32_t distance) {
    return distance - s->applied[1];
}

static inline void ki2_launch_camera_apply(Ki2LaunchCamera *s, KiLayeredCamera *out,
                                           const KiLayeredCamera *prior, const int32_t world[2][3],
                                           unsigned ultra, unsigned bridge) {
    int32_t distance = ki2_launch_camera_distance(s, prior->value[3]);
    int32_t pitch = prior->value[5] - s->applied[2];
    unsigned returning =
        bridge ? (distance >= 58368 && distance <= 180224 && pitch != (distance >> 4)) : pitch != 0;
    s->ultra_active = ki2_ultra_camera_follow(out, prior, world, ultra, returning);
    memset(s->applied, 0, sizeof s->applied);
    if (!s->ultra_active) {
        const unsigned field[3] = {1, 3, 5};
        for (unsigned i = 0; i < 3; ++i) {
            s->applied[i] = s->desired[i];
            out->value[field[i]] += s->applied[i];
        }
    }
}
