/* The fixed perspective projection of the flat stages, as the arcade does it
 * on Mountain Temple. */

#ifndef KI_PROJECTION_H
#define KI_PROJECTION_H
#include <stdint.h>
#include <math.h>

/* Original Mountain Temple perspective, 0x88001038 and 0x88019f44. Single-precision
 * operation order is intentional; do not fuse multiplies/adds in host tests.
 * Camera pitch, depth, actor Z and projection scale are fixed on this stage.
 * camera_y_q8 is normally 218112 and includes the original landing shake. */
typedef struct {
    float y, depth;
} KiFixedProjectionView;

static inline KiFixedProjectionView ki_fixed_projection_view(int32_t elevation_q8,
                                                             int32_t camera_y_q8) {
    const float c = 0.998451173305511474609375f;
    const float s = 0.0556353218853473663330078125f;
    float camera_y = (float)camera_y_q8 * (1.0f / 65536.0f);
    camera_y = camera_y + (58368.0f / 65536.0f) * s;
    float camera_z = (68608.0f / 65536.0f) - (58368.0f / 65536.0f) * c;
    float y = ((float)elevation_q8 * 0.0000152f + 3.0f) - camera_y;
    float z = 68608.0f * 0.0000152f - camera_z;
    return (KiFixedProjectionView){.y = z * s + y * c, .depth = z * c - y * s};
}

static inline void ki_projection_q16(int32_t actor_x_q8, int32_t elevation_q8, int32_t camera_x_q8,
                                     int32_t camera_y_q8, int32_t *x_q16, int32_t *y_q16) {
    float x = (float)actor_x_q8 * 0.0000152f - (float)camera_x_q8 * (1.0f / 65536.0f);
    KiFixedProjectionView view = ki_fixed_projection_view(elevation_q8, camera_y_q8);
    float scale = (30.0f / view.depth) * 65536.0f;
    float px = (x * scale) * 8.0f + 10485760.0f;
    float py = 8388608.0f - (view.y * scale) * 8.0f;
    *x_q16 = (int32_t)lrintf(px);
    *y_q16 = (int32_t)lrintf(py);
}
#endif
