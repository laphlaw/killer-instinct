/* The animated world objects of Castle Rooftop and Desert Rooftop, and the
 * points they add to the scene before projection. */

#ifndef KI_PROJECTED_WORLD_H
#define KI_PROJECTED_WORLD_H
#include "layered_projection.h"

/* 194e0 mode 2 and 1993c: Desert Rooftop's four animated world objects. The
 * state can be copied and holds no pointers. value[3] is the first point
 * index (the arcade keeps a relocated pointer there). The other words hold
 * position, frame, phase, radius, rates, travel velocity, the active flag
 * and countdown, and the idle-frame clock. They are set up at boot
 * elsewhere; a state saved before a frame can also seed them. */
typedef struct {
    int32_t value[18];
} KiProjectedWorldObject;

typedef struct {
    KiProjectedWorldObject object[4];
    int32_t yaw_frame;
} KiProjectedWorld8;

static inline void ki_projected_world_rotate(unsigned angle, int32_t radius, int32_t out[2]) {
    /* c470's byte table, quadrant signs and arithmetic shifts; not the
     * camera's floating-point sine and cosine. */
    static const uint8_t table[64] = {
        255, 254, 254, 254, 253, 253, 252, 251, 249, 248, 247, 245, 243, 241, 239, 237,
        234, 232, 229, 226, 223, 220, 217, 214, 210, 207, 203, 199, 195, 191, 186, 182,
        178, 173, 168, 163, 158, 153, 148, 143, 138, 132, 127, 121, 116, 110, 104, 99,
        93,  87,  81,  75,  69,  62,  56,  50,  44,  38,  31,  25,  19,  12,  6,   0};
    int32_t x = table[angle & 63], z = table[63 - (angle & 63)], t;
    if (angle >= 192) {
        t = x;
        x = z;
        z = -t;
    } else if (angle >= 128) {
        x = -x;
        z = -z;
    } else if (angle >= 64) {
        t = x;
        x = -z;
        z = t;
    }
    out[0] = (radius * x) >> 8;
    out[1] = (-radius * z) >> 8;
}

/* 194e0 mode 1 (Castle Rooftop): eight 12-word records, unlike mode 2's 18-word
 * records. value[3] is a point index, not an address. elapsed survives the
 * 19c3c reset; target_index and reset_counter do not. */
typedef struct {
    int32_t value[12];
} KiProjectedWorldObject6;

typedef struct {
    KiProjectedWorldObject6 object[8];
    int32_t elapsed, target_index, reset_counter;
} KiProjectedWorld6;

static inline void ki_projected_world6_reset(KiProjectedWorld6 *s, unsigned first, int32_t ground) {
    for (unsigned i = 0; i < 8; ++i) {
        s->object[i].value[1] = (int32_t)((uint32_t)ground + 0x4cccu);
        s->object[i].value[3] = (int32_t)(first + i * 2);
    }
    s->target_index = 0;
    s->reset_counter = 0;
}

static inline void ki_projected_world6_tick(KiProjectedWorld6 *s) {
    /* 88019d04. a1 starts as targetX; 195c0/195f4 then replace it with the
     * current object's next frame. Later records use that register value,
     * not the first object's targetX, as the arcade does. */
    static const int32_t target[9][2] = {
        {200000, 200000},  {5000, 150000},    {-170000, 170000}, {-162144, -150000},
        {-50000, -100000}, {100000, -120000}, {200000, -162144}, {0, 0},
        {100000, 130000}};
    assert(s->target_index >= 0 && s->target_index < 9);
    int32_t x = target[s->target_index][0], z = target[s->target_index][1];
    for (unsigned i = 0; i < 8; ++i) {
        int32_t *r = s->object[i].value;
        int32_t dx = (int32_t)((uint32_t)x - (uint32_t)r[0]) >> 5;
        int32_t dz = (int32_t)((uint32_t)z - (uint32_t)r[2]) >> 5;
        dx = ki_layered_bounded(dx, -1000, 1000);
        dz = ki_layered_bounded(dz, -1000, 1000);
        r[0] = (int32_t)((uint32_t)r[0] + (uint32_t)dx);
        r[2] = (int32_t)((uint32_t)r[2] + (uint32_t)dz);
        r[5] = (int32_t)(((uint32_t)r[5] + (uint32_t)r[7]) & 255);
        r[8] = (int32_t)(((uint32_t)r[8] + (uint32_t)r[10]) & 255);
        x = (int32_t)((uint32_t)r[4] + 1u);
        if (x >= 40) {
            x = 0;
        }
        r[4] = x;
    }
    s->elapsed = (int32_t)((uint32_t)s->elapsed + 1u);
    if (s->elapsed >= 240) {
        s->elapsed = 0;
        if (++s->target_index >= 9) {
            s->target_index = 0;
        }
    }
}

/* 1993c mode 1: the height follows the squared distance to the actors' mean.
 * Actor X/Z are the copied physical positions, not the projected sprites.
 * Keep the arcade's float order and signed, wrapping integer arithmetic. */
static inline void ki_projected_world6_points(const KiProjectedWorld6 *s, float world[][3],
                                              unsigned capacity, const int32_t actor_x[2],
                                              const int32_t actor_z[2], float origin_limit,
                                              float inside_scale) {
    int32_t average_x = (int32_t)((uint32_t)actor_x[0] + (uint32_t)actor_x[1]) >> 1;
    int32_t average_z = (int32_t)((uint32_t)actor_z[0] + (uint32_t)actor_z[1]) >> 1;
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t *r = s->object[i].value;
        unsigned index = (unsigned)r[3];
        assert(index < capacity && capacity - index >= 2);
        int32_t horizontal[2], vertical[2];
        ki_projected_world_rotate((unsigned)r[5], r[6], horizontal);
        ki_projected_world_rotate((unsigned)r[8], r[9], vertical);
        float x = (float)r[0] + (float)(horizontal[0] * 256);
        float z = (float)r[2] + (float)(horizontal[1] * 256);
        float y = (float)r[1] + (float)(vertical[0] * 256);
        int32_t dx = (int32_t)((uint32_t)(int32_t)lrintf(x) - (uint32_t)average_x) >> 13;
        int32_t dz = (int32_t)((uint32_t)(int32_t)lrintf(z) - (uint32_t)average_z) >> 13;
        int32_t distance = (int32_t)((uint32_t)dx * (uint32_t)dx + (uint32_t)dz * (uint32_t)dz);
        if (distance > 500) {
            distance = 500;
        }
        float height = (float)(int32_t)(500u - (uint32_t)distance) / 500.0f;
        height = 65535.0f * height;
        height += y;
        world[index][0] = world[index + 1][0] = x / 65536.0f;
        world[index][2] = world[index + 1][2] = z / 65536.0f;
        world[index][1] = height / 65536.0f;
        world[index + 1][1] =
            fabsf(world[index][0]) < origin_limit && fabsf(world[index][2]) < origin_limit
                ? inside_scale
                : 1.0f;
    }
}

static inline void ki_projected_world8_tick(KiProjectedWorld8 *s, const KiLayeredCamera *c) {
    s->yaw_frame = ((c->value[4] / 1144 - 90) * 40) / 360;
    for (unsigned i = 0; i < 4; ++i) {
        int32_t *r = s->object[i].value;
        r[8] = (int32_t)(((uint32_t)r[8] + (uint32_t)r[10]) & 255);
        if (!r[14]) {
            r[5] = (int32_t)(((uint32_t)r[5] + (uint32_t)r[7]) & 255);
        } else {
            r[0] = (int32_t)((uint32_t)r[0] + (uint32_t)r[12]);
            r[2] = (int32_t)((uint32_t)r[2] + (uint32_t)r[13]);
        }
        int32_t frame = (r[5] * 40) / 255 - s->yaw_frame;
        if (frame < 0) {
            frame += 40;
        }
        if (frame >= 41) {
            frame -= 40;
        }
        assert(frame >= 0 && frame <= 40);
        int32_t facing = frame ? 41 - frame : 0;
        if (!r[14]) {
            r[4] = facing * 2;
        } else if (!facing) {
            if (++r[16] >= 20) {
                r[16] = 0;
            }
            r[4] = (r[16] + 41) * 2;
        } else {
            r[16] = 0;
            r[4] = facing * 2;
        }
        r[15] = (int32_t)((uint32_t)r[15] - 1);
        if (r[14]) {
            if (r[15] <= 0) {
                r[14] = 0;
                r[15] = r[17];
            }
            continue;
        }
        if (r[15] >= 51) {
            continue;
        }
        if (!(r[15] >= 25 && !facing)) {
            int32_t low, high;
            if (r[0] >= 0) {
                low = r[2] >= 0 ? 0 : 64;
                high = r[2] >= 0 ? 64 : 128;
            } else {
                low = r[2] >= 0 ? 192 : 128;
                high = r[2] >= 0 ? 255 : 192;
            }
            if (r[5] < low || r[5] > high) {
                continue;
            }
        }
        int32_t before[2], after[2];
        ki_projected_world_rotate((unsigned)r[5], r[6], before);
        ki_projected_world_rotate(((unsigned)r[5] + (unsigned)r[7]) & 255, r[6], after);
        r[12] = (after[0] - before[0]) * 256;
        r[13] = (after[1] - before[1]) * 256;
        r[14] = 1;
        r[15] = 60; /* Runtime6, not the separate runtime5's150. */
    }
}

/* 1993c adds paired vertices after the fixed background points. Mode 2
 * fixes the distance weight at 400/500; actor positions do not change it.
 * The second point's Y holds a scene scale, not the first point's height. */
static inline void ki_projected_world8_points(const KiProjectedWorld8 *s, float world[][3],
                                              unsigned capacity, float origin_limit,
                                              float inside_scale) {
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *r = s->object[i].value;
        unsigned index = (unsigned)r[3];
        assert(index + 1 < capacity);
        int32_t horizontal[2], vertical[2];
        ki_projected_world_rotate((unsigned)r[5], r[6], horizontal);
        ki_projected_world_rotate((unsigned)r[8], r[9], vertical);
        float x = (float)r[0] + (float)(horizontal[0] * 256);
        float z = (float)r[2] + (float)(horizontal[1] * 256);
        float y = (float)r[1] + (float)(vertical[0] * 256);
        world[index][0] = world[index + 1][0] = x / 65536.0f;
        world[index][2] = world[index + 1][2] = z / 65536.0f;
        float height = 400.0f / 500.0f;
        height = 65535.0f * height;
        height += y;
        world[index][1] = height / 65536.0f;
        world[index + 1][1] =
            fabsf(world[index][0]) < origin_limit && fabsf(world[index][2]) < origin_limit
                ? inside_scale
                : 1.0f;
    }
}
#endif
