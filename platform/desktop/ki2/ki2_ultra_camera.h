#pragma once
#include <stdlib.h>
#include "core/render/layered_projection.h"

/* KI1-style high-launch focus for imported KI2 3D scenes. These are view
 * controls only; never enable KI1 stage-fall gameplay to obtain its camera. */
static inline unsigned ki2_ultra_camera_follow(KiLayeredCamera *out, const KiLayeredCamera *prior,
                                               const int32_t world[2][3], unsigned enabled,
                                               unsigned was_active) {
    if (!enabled && !was_active) {
        return 0;
    }
    int32_t normal[6];
    memcpy(normal, out->value, sizeof normal);
    int32_t *q = out->value;
    if (enabled) {
        unsigned p = world[1][1] > world[0][1];
        int64_t height = (int64_t)world[p][1] - world[1 - p][1];
        if (height < 0) {
            height = -height;
        }
        int32_t pitch = (int32_t)(16384 + height * 66683 / (1024 * 256));
        if (pitch > 83067) {
            pitch = 83067;
        }
        q[0] = prior->value[0] + ((world[p][0] - prior->value[0]) >> 2);
        q[2] = prior->value[2] + ((world[p][2] - prior->value[2]) >> 2);
        q[1] = prior->value[1] + ((world[p][1] + 21504 - prior->value[1]) >> 1);
        q[3] = prior->value[3] + ((122880 - prior->value[3]) >> 3);
        q[5] = prior->value[5] + ((pitch - prior->value[5]) >> 3);
        return 1;
    }
    for (unsigned i = 0; i < 6; ++i) {
        if (i != 4) {
            q[i] = prior->value[i] + ((normal[i] - prior->value[i]) >> 3);
        }
    }
    if (abs(q[5] - normal[5]) <= 8) {
        for (unsigned i = 0; i < 6; ++i) {
            if (i != 4) {
                q[i] = normal[i];
            }
        }
        return 0;
    }
    return 1;
}
