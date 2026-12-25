#pragma once
#include "core/stages.h"
#include <stdbool.h>
#include <stdint.h>

/* Effect coordinates use the projected actor camera on the rooftops and Sky.
 * Canyon and the rotating bridge instead use the stage camera. */
static inline bool ki_effect_uses_actor_camera(unsigned stage) {
    return stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           stage == KI1_STAGE_DESERT_ROOFTOP || stage == KI1_STAGE_SKY_PLATFORM;
}

static inline bool ki_effect_uses_stage_camera(unsigned stage) {
    return stage == KI1_STAGE_CANYON || stage == KI1_STAGE_COLISEUM;
}

static inline void ki_layered_effect_world_point(unsigned stage, int32_t x, int32_t y, int32_t z,
                                                 float out[3]) {
    if (ki_effect_uses_stage_camera(stage)) {
        out[0] = (float)x * 0.0000152f;
        out[1] = (float)y * 0.0000152f + 3.0f;
        out[2] = (float)z * 0.0000152f;
        return;
    }
    out[0] = (float)(-(int64_t)x) * 0.0000152f;
    out[1] = (float)y * 0.0000152f + (stage == KI1_STAGE_CHICAGO_ROOFTOP ? 14.4f : 14.0f);
    out[2] = (float)(68608LL - z) * 0.0000152f;
}
