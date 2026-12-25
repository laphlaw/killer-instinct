/* The camera, ground mesh and projection of the layered stages (Canyon and
 * Coliseum, arcade stage 5 code). */

#ifndef KI_LAYERED_PROJECTION_H
#define KI_LAYERED_PROJECTION_H
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <math.h>
#include <string.h>
#include "core/platform_policy.h"

/* The arcade's stage 5 arithmetic. Compile with -ffp-contract=off. The
 * simulation keeps this state; drawing only reads it. */
typedef struct {
    float node[50][12];
    float vertex[45][3];
} KiLayeredMesh;

typedef struct {
    int32_t value[13];
} KiLayeredCamera;

typedef struct {
    KiLayeredCamera camera;
    int32_t skew, target_x;
} KiLayeredCameraRig;

typedef struct {
    int32_t x[2], z[2], air[2], velocity_y[2], ground[2];
    unsigned mode, zoom_hold, zoom_ticks;
    int shake; /* Already advanced by the shared screen shake (cdc). */
    bool snap;
} KiLayeredCameraInput;

static inline int32_t ki_layered_bounded(int32_t v, int32_t low, int32_t high) {
    return v < low ? low : v > high ? high : v;
}

static inline int32_t ki_layered_floor_div(int64_t v, int32_t divisor) {
    return v >= 0 ? v / divisor : -((-v + divisor - 1) / divisor);
}

static inline void ki_layered_camera_reset_state(KiLayeredCamera *c) {
    int32_t preserved = (int32_t)((uint32_t)c->value[12] & 0xff000000u);
    *c = (KiLayeredCamera){{0, 218112, 0, 580000, 0, 30000, 0, 1966080, 524288, 524288, 0, 0, 45}};
    c->value[12] |= preserved; /* Original SH count/SB flag leave byte33 alone. */
}

static inline void ki_layered_camera_tick_state(KiLayeredCameraRig *r,
                                                const KiLayeredCameraInput *in) {
    /* 009ac..00ed0, the stage 5 branch. Screen shake is an input advanced
     * elsewhere. Angles and the other projection fields are left alone. */
    assert(in->mode <= 1 && in->zoom_hold <= 255 && in->zoom_ticks <= 255 && in->shake >= -128 &&
           in->shake <= 127);
    int32_t *q = r->camera.value;
    int32_t x0 = ki_layered_bounded(in->x[0], -131072, 131072),
            x1 = ki_layered_bounded(in->x[1], -131072, 131072);
    int32_t distance = x0 > x1 ? x0 - x1 : x1 - x0;
    if (distance <= 57344) {
        distance = 57344 - ((57344 - distance) >> 2);
    }
    distance += 8192;
    if (!in->zoom_hold && in->zoom_ticks >= 32) {
        distance = 63488 + (int32_t)(in->zoom_ticks - 32) * 2048;
    }
    int32_t a = in->air[0] + in->velocity_y[0] * 4, b = in->air[1] + in->velocity_y[1] * 4;
    /* 00b04..00b10 keeps the higher predicted airborne height. */
    int32_t vertical = ((a > b ? a : b) + 6144) * 2;
    if (distance < vertical) {
        distance = vertical;
    }
    distance = ki_layered_bounded(distance, 58368, 228870);
    int32_t delta = distance - q[3];
    if (delta < 0) {
        delta = ki_layered_bounded(ki_layered_floor_div(delta, 4), -25000, INT32_MAX);
    }
    if (!in->snap) {
        distance = q[3] + ki_layered_floor_div(delta, 8);
    }
    if (distance >= 228870) {
        distance = 228870;
    }
    int32_t old_x = q[0] + r->skew;
    int32_t skew_factor = ki_layered_bounded(vertical - 75000, 0, 140000);
    int32_t average = ki_layered_floor_div((int64_t)x0 + x1, 2);
    r->skew = ki_layered_floor_div((int64_t)average * skew_factor / 140000, 4);
    q[3] = distance;
    q[5] = ki_layered_floor_div(distance, 16);
    r->target_x = average;
    q[2] = ki_layered_floor_div((int64_t)in->z[0] + in->z[1], 2);
    /* cd0 writes a0 (unused), cd8 replaces only a1. P2 ground remains live. */
    q[1] = 218112 +
           ki_layered_floor_div((int64_t)(in->mode ? -2816 : in->ground[0]) + in->ground[1], 2) +
           in->shake * 256;
    int32_t step =
        ki_layered_bounded(ki_layered_floor_div((int64_t)average - old_x, 8), -2048, 2048);
    q[0] = (in->snap ? average : old_x + step) - r->skew;
    int32_t limit = 154000 - (int32_t)((int64_t)154000 * distance / 228870);
    q[0] = ki_layered_bounded(q[0], -limit, limit);
}

/* The 19d50/19e1c polynomials, with their float rounding and order. */
static inline float ki_layered_source_cos(float x) {
    x = fabsf(x);
    while (x > 0x1.921fb6p+2f) {
        x -= 0x1.921fb6p+2f;
    }
    if (x > 0x1.921fb6p+1f) {
        x = 0x1.921fb6p+2f - x;
    }
    int negate = x > 0x1.921fb6p+0f;
    if (negate) {
        x = 0x1.921fb6p+1f - x;
    }
    float x2 = x * x, x4 = x2 * x2, x6 = x4 * x2, x8 = x4 * x4;
    float v = 1.0f - x2 * 0.5f;
    v += x4 * 0.0416666679084301f;
    v -= x6 * 0.0013888889225199819f;
    v += x8 * 0.000024801587642286904f;
    return negate ? -v : v;
}

static inline float ki_layered_source_sin(float x) {
    int negate = x < 0.0f;
    x = fabsf(x);
    while (x > 0x1.921fb6p+2f) {
        x -= 0x1.921fb6p+2f;
    }
    if (x > 0x1.921fb6p+1f) {
        x = 0x1.921fb6p+2f - x;
        negate ^= 1;
    }
    if (x > 0x1.921fb6p+0f) {
        x = 0x1.921fb6p+1f - x;
    }
    float x2 = x * x, x4 = x2 * x2, x6 = x4 * x2;
    float v = 1.0f - x2 * 0.1666666716337204f;
    v += x4 * 0.008333333767950535f;
    v -= x6 * 0.00019841270113829523f;
    v *= x;
    return negate ? -v : v;
}

typedef struct {
    float cx, sx, cy, sy, x, y, z, focal, scale, ox, oy;
} KiLayeredProjection;

static inline KiLayeredProjection ki_layered_prepare_projection(const KiLayeredCamera *c) {
    const int32_t *q = c->value;
    const float unit = 1.0f / 65536.0f;
    float cx = ki_layered_source_cos((float)q[4] * unit),
          sx = ki_layered_source_sin((float)q[4] * unit);
    float cy = ki_layered_source_cos((float)q[5] * unit),
          sy = ki_layered_source_sin((float)q[5] * unit);
    float distance = (float)q[3] * unit;
    float x = (float)q[0] * unit - (distance * sx) * cy;
    float y = (float)q[1] * unit + distance * sy;
    float z = (float)q[2] * unit - (distance * cx) * cy;
    float focal = (float)q[7] * unit, scale = (float)q[8] * unit;
    float ox = (float)q[10] + 10485760.0f, oy = (float)q[11] + 8388608.0f;
    return (KiLayeredProjection){cx, sx, cy, sy, x, y, z, focal, scale, ox, oy};
}

static inline void ki_layered_project_point(const KiLayeredProjection *projection, const float v[3],
                                            int32_t out[3]) {
    float dx = v[0] - projection->x, dz = v[2] - projection->z, dy = v[1] - projection->y;
    float vx = dx * projection->cx - dz * projection->sx;
    float rz = dx * projection->sx + dz * projection->cx;
    float vy = rz * projection->sy + dy * projection->cy;
    float depth = rz * projection->cy - dy * projection->sy;
    out[2] = 0;
    if (depth < 0.05f) {
        return; /* The original leaves the previous screen coordinates untouched. */
    }
    float size = (projection->focal / depth) * 65536.0f;
    float px = (vx * size) * projection->scale + projection->ox,
          py = projection->oy - (vy * size) * projection->scale;
    if (!(fabsf(px) < 144500000.0f && fabsf(py) < 144500000.0f && size >= 0.0f &&
          size < 144500000.0f)) {
        return;
    }
    out[0] = (int32_t)lrintf(px);
    out[1] = (int32_t)lrintf(py);
    out[2] = (int32_t)lrintf(size);
}

static inline void ki_layered_project_count(const KiLayeredCamera *c, const float v[][3],
                                            int32_t out[][3], unsigned count) {
    assert(count > 0);
    KiLayeredProjection projection = ki_layered_prepare_projection(c);
    for (unsigned i = 0; i < count; ++i) {
        ki_layered_project_point(&projection, v[i], out[i]);
    }
}

static inline void ki_layered_mesh_reset_state(KiLayeredMesh *m, float origin_depth) {
    const float first[5][3] = {{0.0f, 3.0f, origin_depth},
                               {-2.0f, 2.97f, 0.91f},
                               {2.0f, 2.97f, 0.91f},
                               {-2.0f, 2.97f, 1.0f},
                               {2.0f, 2.97f, 1.0f}};
    memcpy(m->vertex, first, sizeof first);
    float x = -1.9f, y = 3.0f, curve = 0.025f, delta = 0.00125f, step = 0.09743580222129822f;
    for (int i = 5; i < 45; ++i) {
        float *n = m->node[i];
        curve -= delta;
        n[0] = x;
        n[1] = y;
        n[11] = y;
        n[7] = 0.093f;
        n[4] = 0.016f;
        n[8] = 1.0f;
        n[9] = 1.0f;
        x += step;
        y -= curve;
    }
    /* d248 owns five anchors per side; ground08680 reads beyond the nearest
     * anchors used by physics. Reset preserves velocity/previous-position words. */
    const float anchor_y[5] = {3.02f, 3.05f, 3.07f, 3.11f, 3.13f};
    float left = -1.9f;
    for (unsigned i = 0; i < 5; ++i) {
        left -= step;
        for (unsigned side = 0; side < 2; ++side) {
            float *n = m->node[side ? 45 + i : 4 - i];
            n[0] = side ? x : left;
            n[1] = n[11] = anchor_y[i];
            n[7] = 0.093f;
            n[4] = 0.016f;
            n[8] = n[9] = 1.0f;
        }
        x += step;
    }
}

static inline void ki_layered_spring_force(float dx, float dy, float length, const float *node,
                                           float *fx, float *fy) {
    dx /= length;
    dy /= length;
    float force = (length - node[7]) / node[7];
    force *= node[8];
    *fx = dx * force;
    *fy = dy * force;
}

static inline void ki_layered_spring_sum(const KiLayeredMesh *m, int i, float *fx, float *fy) {
    const float *n = m->node[i];
    for (int side = 1; side >= -1; side -= 2) {
        const float *other = m->node[i + side];
        float dx = other[5] - n[5], dy = other[6] - n[6];
        float length = sqrtf(dx * dx + dy * dy);
        if (length < n[7]) {
            continue;
        }
        dx /= length;
        dy /= length;
        float force = (length - n[7]) / n[7];
        force *= n[8];
        *fx += dx * force;
        *fy += dy * force;
    }
}

static inline void ki_layered_mesh_publish(KiLayeredMesh *m, unsigned mode, const int32_t ax[2],
                                           const int32_t air[2]) {
    for (int i = 5; i < 45; ++i) {
        const float *n = m->node[i];
        float y = n[1];
        for (int p = 0; p < 2; ++p) {
            if (!air[p]) {
                float distance = (float)ax[p] / 65536.0f - n[0];
                float weight = 0.2f - fabsf(distance);
                if (weight >= 0.0f) {
                    y -= weight / (mode ? 16.0f : 8.0f);
                }
            }
        }
        m->vertex[i][0] = n[0];
        m->vertex[i][1] = y;
        m->vertex[i][2] = 1.0f;
    }
}

static inline void ki_layered_mesh_tick_state(KiLayeredMesh *m, unsigned mode, const int32_t ax[2],
                                              const int32_t air[2]) {
    assert(mode <= 1);
    for (unsigned sub = 0; sub < (mode ? 1u : 3u); ++sub) {
        for (int i = 4; i < 46; ++i) {
            m->node[i][5] = m->node[i][0];
            m->node[i][6] = m->node[i][1];
        }
        float prior_length = 0.0f, prior_fx = 0.0f, prior_fy = 0.0f;
        if (KI_REUSE_SPRING_FORCE) {
            const float dx0 = m->node[4][5] - m->node[5][5], dy0 = m->node[4][6] - m->node[5][6];
            prior_length = sqrtf(dx0 * dx0 + dy0 * dy0);
        }
        for (int i = 5; i < 45; ++i) {
            float *n = m->node[i];
            float fx = 0.0f, fy = 0.0f;
            if (KI_REUSE_SPRING_FORCE) {
                /* Both nodes read the same saved endpoints. Keep the original
                 * right-then-left additions and reuse the reverse force only when
                 * both nodes use the same spring parameters. */
                const float *right = m->node[i + 1], *left = m->node[i - 1];
                const float dx = right[5] - n[5], dy = right[6] - n[6];
                const float right_length = sqrtf(dx * dx + dy * dy);
                float right_fx = 0.0f, right_fy = 0.0f;
                if (!(right_length < n[7])) {
                    ki_layered_spring_force(dx, dy, right_length, n, &right_fx, &right_fy);
                    fx += right_fx;
                    fy += right_fy;
                }
                if (!(prior_length < n[7])) {
                    if (i > 5 && n[7] == left[7] && n[8] == left[8]) {
                        fx += -prior_fx;
                        fy += -prior_fy;
                    } else {
                        float left_fx, left_fy;
                        ki_layered_spring_force(left[5] - n[5], left[6] - n[6], prior_length, n,
                                                &left_fx, &left_fy);
                        fx += left_fx;
                        fy += left_fy;
                    }
                }
                prior_length = right_length;
                prior_fx = right_fx;
                prior_fy = right_fy;
            } else {
                ki_layered_spring_sum(m, i, &fx, &fy);
            }
            fy -= n[10];
            n[10] = 0.0f;
            fx /= n[4];
            fy /= n[4];
            fy -= n[4];
            fx *= 0.036666665226221085f;
            fy *= 0.036666665226221085f;
            fx = n[2] + fx;
            fy = n[3] + fy;
            fx -= fx * 0.08f;
            fy -= fy * 0.08f;
            n[2] = fx;
            n[3] = fy;
            n[0] += fx * 0.036666665226221085f;
            n[1] += fy * 0.036666665226221085f;
            if (mode) {
                n[1] = 3.0f;
            }
        }
    }
    ki_layered_mesh_publish(m, mode, ax, air);
}

#endif
