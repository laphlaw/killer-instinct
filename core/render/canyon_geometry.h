/* Canyon's four animated scene objects: their state, reset, orbits and
 * per-tick update. */

#ifndef KI_CANYON_GEOMETRY_H
#define KI_CANYON_GEOMETRY_H
#include "layered_projection.h"

/* The arcade's mode 2 scene with four objects (1966c..19b80). The starting
 * data comes from the assets. Slot 3 is a projected vertex index, not a RAM
 * pointer. KiCanyonScene holds this state for the whole match. */
enum {
    KI_CG_X,
    KI_CG_Y,
    KI_CG_Z,
    KI_CG_POINT,
    KI_CG_FRAME,
    KI_CG_ORBIT,
    KI_CG_RADIUS,
    KI_CG_ORBIT_STEP,
    KI_CG_BOB,
    KI_CG_BOB_RADIUS,
    KI_CG_BOB_STEP,
    KI_CG_SCALE_SHIFT,
    KI_CG_VX,
    KI_CG_VZ,
    KI_CG_FLIGHT,
    KI_CG_COUNTDOWN,
    KI_CG_FLAP,
    KI_CG_DELAY
};

typedef struct {
    int32_t value[18];
} KiCanyonGeometryActor;

typedef struct {
    KiCanyonGeometryActor actor[4];
    float world[20][3];
    int32_t projected[20][3];
    int32_t frame_bias;
    uint8_t flat_height;
} KiCanyonGeometry;

/* 19b94 sets up the parameters; 19c3c resets only the heights, pointers and
 * two counters. The first boot seeds the static objects once; a later
 * init or reset keeps phases, velocities and the old world and projected
 * vertices. */
typedef struct {
    unsigned initialized;
    float range, inside_y;
    int32_t inside_y_q16, reset_counters[2];
    KiCanyonGeometry geometry;
} KiCanyonScene;

static inline void ki_canyon_scene_reset(KiCanyonScene *s) {
    assert(s->initialized);
    s->reset_counters[0] = s->reset_counters[1] = 0;
    for (unsigned i = 0; i < 4; ++i) {
        s->geometry.actor[i].value[KI_CG_Y] = s->inside_y_q16 + 19660;
        s->geometry.actor[i].value[KI_CG_POINT] = (int32_t)i * 2;
    }
}

static inline void ki_canyon_scene_init(KiCanyonScene *s, const KiCanyonGeometryActor seed[4]) {
    if (!s->initialized) {
        *s = (KiCanyonScene){.initialized = 1};
        memcpy(s->geometry.actor, seed, sizeof(s->geometry.actor));
    }
    s->range = 0.0f;
    s->inside_y = 3.0f;
    s->inside_y_q16 = 196608;
    ki_canyon_scene_reset(s);
}

static inline void ki_canyon_orbit(const uint8_t cosine[64], unsigned phase, int32_t radius,
                                   int32_t *x, int32_t *z) {
    assert(phase < 256);
    int32_t a = cosine[phase & 63], b = cosine[(phase & 63) ^ 63];
    if (phase >= 192) {
        int32_t t = a;
        a = b;
        b = -t;
    } else if (phase >= 128) {
        a = -a;
        b = -b;
    } else if (phase >= 64) {
        int32_t t = a;
        a = -b;
        b = t;
    }
    *x = (int32_t)((uint32_t)radius * (uint32_t)a) >> 8;
    *z = (int32_t)(0u - (uint32_t)radius * (uint32_t)b) >> 8;
}

static inline void ki_canyon_geometry_tick(KiCanyonGeometry *g, int32_t camera_yaw,
                                           const uint8_t cosine[64], const int8_t frame_map[41],
                                           float range, float inside_y) {
    g->flat_height = 1;
    g->frame_bias = ((camera_yaw / 1144 - 90) * 40) / 360;
    for (unsigned i = 0; i < 4; ++i) {
        int32_t *q = g->actor[i].value;
        q[KI_CG_BOB] = (q[KI_CG_BOB] + q[KI_CG_BOB_STEP]) & 255;
        if (!q[KI_CG_FLIGHT]) {
            q[KI_CG_ORBIT] = (q[KI_CG_ORBIT] + q[KI_CG_ORBIT_STEP]) & 255;
        } else {
            q[KI_CG_X] += q[KI_CG_VX];
            q[KI_CG_Z] += q[KI_CG_VZ];
        }
        int frame = q[KI_CG_ORBIT] * 40 / 255 - g->frame_bias;
        if (frame < 0) {
            frame += 40;
        }
        if (frame > 40) {
            frame -= 40;
        }
        assert(frame >= 0 && frame <= 40);
        int selected = frame_map[frame];
        if (!q[KI_CG_FLIGHT]) {
            q[KI_CG_FRAME] = selected * 2;
        } else if (!selected) {
            if (++q[KI_CG_FLAP] >= 20) {
                q[KI_CG_FLAP] = 0;
            }
            q[KI_CG_FRAME] = (q[KI_CG_FLAP] + 41) * 2;
        } else {
            q[KI_CG_FLAP] = 0;
            q[KI_CG_FRAME] = selected * 2;
        }
        --q[KI_CG_COUNTDOWN];
        if (q[KI_CG_FLIGHT]) {
            if (q[KI_CG_COUNTDOWN] <= 0) {
                q[KI_CG_FLIGHT] = 0;
                q[KI_CG_COUNTDOWN] = q[KI_CG_DELAY];
            }
        } else {
            if (q[KI_CG_COUNTDOWN] >= 51) {
                continue;
            }
            if (!(q[KI_CG_COUNTDOWN] >= 25 && !selected)) {
                int low, high;
                if (q[KI_CG_X] >= 0) {
                    low = q[KI_CG_Z] >= 0 ? 0 : 64;
                    high = q[KI_CG_Z] >= 0 ? 64 : 128;
                } else {
                    low = q[KI_CG_Z] >= 0 ? 192 : 128;
                    high = q[KI_CG_Z] >= 0 ? 255 : 192;
                }
                if (q[KI_CG_ORBIT] < low || q[KI_CG_ORBIT] > high) {
                    continue;
                }
            }
            int32_t x, z, nx, nz;
            ki_canyon_orbit(cosine, q[KI_CG_ORBIT], q[KI_CG_RADIUS], &x, &z);
            ki_canyon_orbit(cosine, (q[KI_CG_ORBIT] + q[KI_CG_ORBIT_STEP]) & 255, q[KI_CG_RADIUS],
                            &nx, &nz);
            q[KI_CG_VX] = (nx - x) * 256;
            q[KI_CG_VZ] = (nz - z) * 256;
            q[KI_CG_FLIGHT] = 1;
            q[KI_CG_COUNTDOWN] = 150;
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *q = g->actor[i].value;
        int32_t x, z, bob, unused;
        ki_canyon_orbit(cosine, q[KI_CG_ORBIT], q[KI_CG_RADIUS], &x, &z);
        ki_canyon_orbit(cosine, q[KI_CG_BOB], q[KI_CG_BOB_RADIUS], &bob, &unused);
        float fx = ((float)q[KI_CG_X] + (float)(x * 256)) / 65536.0f;
        float fz = ((float)q[KI_CG_Z] + (float)(z * 256 + 500000)) / 65536.0f;
        float fy = (float)q[KI_CG_Y] + (float)(bob * 256);
        float height = 65535.0f * (400.0f / 500.0f);
        height += fy;
        height /= 65536.0f;
        g->world[i * 2][0] = g->world[i * 2 + 1][0] = fx;
        g->world[i * 2][2] = g->world[i * 2 + 1][2] = fz;
        g->world[i * 2][1] = height;
        g->world[i * 2 + 1][1] = fabsf(fx) < range && fabsf(fz) < range ? inside_y : 1.0f;
    }
}
#endif
