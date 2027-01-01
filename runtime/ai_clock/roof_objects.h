#pragma once
#include "runtime/ai_clock/idle.h"

/* C470, relative to the 36-cycle first quadrant. */
static inline int roof_rotation(int angle) {
    return angle >= 192 ? -1 : angle >= 64 && angle < 128 ? 4 : 0;
}

/* 1993C branches on the actor distance in mode 1, then checks
 * horizontal bounds before testing depth. */
static inline int roof_anchor(const int32_t *r, int32_t x, int32_t z, bool castle) {
    int32_t h[2];
    ki_projected_world_rotate(r[5], r[6], h);
    float px = (float)r[0] + (float)(h[0] * 256);
    float pz = (float)r[2] + (float)(h[1] * 256);
    int cycles = roof_rotation(r[5]) + roof_rotation(r[8]);
    if (castle) {
        int dx = (int32_t)((uint32_t)lrintf(px) - (uint32_t)x) >> 13;
        int dz = (int32_t)((uint32_t)lrintf(pz) - (uint32_t)z) >> 13;
        cycles += (int32_t)((unsigned)dx * dx + (unsigned)dz * dz) > 500;
    }
    return cycles + 3 * (fabsf(px / 65536.0f) < (castle ? 2.4f : 1.4f));
}

/* 14294 includes first-call setup. Charge five more at 142AC.
 * The target advances every 240 updates, including doubled steps. */
static inline unsigned roof_castle_objects(KiProjectedWorld6 *world, const KiGame *g) {
    KiProjectedWorld6 before = *world;
    ki_projected_world6_tick(world);
    int32_t x = 0, z = 0;
    for (unsigned i = 0; i < 2; i++) {
        const KiFighter *f = &g->simulation.fighters[i];
        float pos[3];
        ki_simulation_sky_platform_world_point(f->x_q8, f->elevation_q8, 68608 + f->depth_q8, pos);
        x += lrintf(pos[0] * 65536.0f);
        z += lrintf(pos[2] * 65536.0f);
    }
    int cycles = 1974 + 9 * !world->elapsed;
    for (unsigned i = 0; i < 8; i++) {
        const int32_t *a = before.object[i].value, *r = world->object[i].value;
        cycles += (abs(r[0] - a[0]) == 1000) + (abs(r[2] - a[2]) == 1000) + (r[4] == 0);
        cycles += roof_anchor(r, x >> 1, z >> 1, true);
    }
    return cycles;
}

static inline unsigned roof_desert_objects(KiProjectedWorld8 *world, const KiGame *g) {
    KiProjectedWorld8 before = *world;
    ki_projected_world8_tick(world, &g->simulation.projected_motion.camera);
    int cycles = 1291;
    for (unsigned i = 0; i < 4; i++) {
        const int32_t *a = before.object[i].value, *r = world->object[i].value;
        int frame = r[5] * 40 / 255 - world->yaw_frame;
        cycles += roof_anchor(r, 0, 0, false) + (frame < 0 || frame >= 41);
        if (a[14]) {
            cycles += 1 + 3 * (!r[14]);
            if (r[4] >= 82) {
                cycles += 7 + (r[16] == 0);
            }
            continue;
        }
        int timer = a[15] - 1;
        if (timer >= 51) {
            continue;
        }
        cycles += timer < -25 ? -2 : timer < 25 ? 2 : 4;
        if (timer < 25 || r[4]) {
            int low = r[0] >= 0 ? (r[2] >= 0 ? 0 : 64) : (r[2] >= 0 ? 192 : 128);
            cycles += 13 - (low == 128) + 2 * (r[5] >= low);
        }
        /* 19880 first takeoff includes two C470 rotations. */
        if (r[14]) {
            cycles += 117 + roof_rotation(r[5]) + roof_rotation((r[5] + r[7]) & 255);
        }
    }
    return cycles;
}
