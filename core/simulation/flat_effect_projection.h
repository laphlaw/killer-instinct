/* The projection of effects on flat stages, in the arcade's operation
 * order. */

#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float x, y;
} KiFlatEffectCamera;

static inline KiFlatEffectCamera ki_flat_effect_camera(int32_t x_q8, int32_t y_q8) {
    const float sn = .0556353218853473663330078125f;
    const float y = (float)y_q8 * (1.0f / 65536.0f);
    return (KiFlatEffectCamera){
        (float)x_q8 * (1.0f / 65536.0f),
        y + (58368.0f / 65536.0f) * sn,
    };
}

/* Keep the operation order of the original flat effect projector. */
static inline bool ki_flat_effect_project(const KiFlatEffectCamera *camera, int32_t ax, int32_t ay,
                                          int32_t az, float out[3]) {
    const float c = .998451173305511474609375f, sn = .0556353218853473663330078125f;
    const float cz = (68608.0f / 65536.0f) - (58368.0f / 65536.0f) * c;
    const float x = (float)ax * .0000152f - camera->x;
    const float y = ((float)ay * .0000152f + 3.0f) - camera->y;
    const float z = (float)az * .0000152f - cz;
    const float vy = z * sn + y * c;
    const float depth = z * c - y * sn;
    /* 1A138..1A19C skips all three stores behind the near plane
     * or outside the conversion range. A fresh particle has no prior
     * screen position. Persistent actors retain theirs in the caller. */
    out[0] = out[1] = out[2] = 0;
    if (depth < 0.05f) {
        return false;
    }
    const float scale = (30.0f / depth) * 65536.0f;
    float px = (x * scale) * 8.0f + 10485760.0f;
    float py = 8388608.0f - (vy * scale) * 8.0f;
    if (!(fabsf(px) < 144500000.0f && fabsf(py) < 144500000.0f && scale >= 0.0f &&
          scale < 144500000.0f)) {
        return false;
    }
    out[0] = px;
    out[1] = py;
    out[2] = scale;
    return true;
}
