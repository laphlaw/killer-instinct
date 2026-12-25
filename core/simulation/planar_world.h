/* Movement limits in the X/Z plane for stages imported from other games (KI2),
 * and the arcade's pair clamp in that plane. */

#ifndef KI_PLANAR_WORLD_H
#define KI_PLANAR_WORLD_H
#include <stdint.h>

/* Optional limits that come with the stage's content. The platform fills them
 * from the content's identity and camera; all zero keeps the KI1 rules. They
 * are derived, not saved separately. */
typedef struct {
    int32_t lower_x, upper_x, target_x;
    uint32_t radius_q8;
    uint8_t clipped;
    int32_t lower_z, upper_z, target_z;
    uint8_t depth_enabled;
    uint8_t depth_slot;           /* KI2 slot9 omits the pair-depth cone. */
    uint8_t unlimited_separation; /* Optional: no limit on spacing (older behaviour). */
    uint32_t pair_limit_q8; /* Modern KI2 pair span; clamp the mover relative to its opponent. */
} KiPlanarWorld;

/* KI2 1002c..10068: intersect the previous physical segment
 * with the first boundary, retaining the low32 multiply and signed floor. */
static inline int32_t ki_planar_world_segment(int32_t at, int32_t prior, int32_t current,
                                              int32_t other_prior, int32_t other) {
    uint32_t bits = (uint32_t)at - (uint32_t)prior;
    bits <<= 12;
    int32_t numerator = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
    bits = (uint32_t)current - (uint32_t)prior;
    int32_t denominator = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
    int64_t quotient = denominator ? (int64_t)numerator / denominator : (numerator < 0 ? 1 : -1);
    bits = (uint32_t)quotient * ((uint32_t)other - (uint32_t)other_prior);
    int32_t product = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
    bits = (uint32_t)other_prior + (uint32_t)(product >> 12);
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
}

/* KI2 033d0: test the half-delta against radius squared, then place at the
 * source axis times (radius in pixels +1). Native planar depth stays zero. */
static inline int32_t ki_planar_world_radius(KiPlanarWorld *world, int32_t x, int32_t axis,
                                             unsigned player) {
    uint32_t bits = (uint32_t)x - (uint32_t)world->target_x;
    int32_t delta = (bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits)) >> 1;
    bits = (uint32_t)delta * (uint32_t)delta;
    int32_t square = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
    int32_t radius = (int32_t)(world->radius_q8 >> 1);
    if (square < radius * radius) {
        return x;
    }
    world->clipped = (uint8_t)(world->clipped + 1);
    return world->target_x + (player ? axis : -axis) * (int32_t)((world->radius_q8 >> 8) + 1);
}

/* 033d0 over the whole X/Z plane. The X-only version above stays for the
 * tests that use it. */
static inline void ki_planar_world_radius_xz(KiPlanarWorld *w, int32_t *x, int32_t *z, int32_t ax,
                                             int32_t az, unsigned player) {
    uint32_t bx = (uint32_t)*x - (uint32_t)w->target_x, bz = (uint32_t)*z - (uint32_t)w->target_z;
    int32_t dx = (bx <= INT32_MAX ? (int32_t)bx : -1 - (int32_t)(UINT32_MAX - bx)) >> 1;
    int32_t dz = (bz <= INT32_MAX ? (int32_t)bz : -1 - (int32_t)(UINT32_MAX - bz)) >> 1;
    uint32_t bits = (uint32_t)dx * (uint32_t)dx + (uint32_t)dz * (uint32_t)dz;
    int32_t square = bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits),
            radius = (int32_t)(w->radius_q8 >> 1);
    if (square < radius * radius) {
        return;
    }
    ++w->clipped;
    int sign = player ? 1 : -1;
    int32_t extent = (int32_t)(w->radius_q8 >> 8) + 1;
    *x = w->target_x + sign * ax * extent;
    *z = w->target_z + sign * az * extent;
}

/* KI2 10114: relative height >=16px expands the edge by two pixels;
 * touching either endpoint publishes DE even when the coordinate is equal. */
static inline int32_t ki_planar_world_edge(const KiPlanarWorld *world, int32_t x, int32_t height,
                                           uint8_t *hold) {
    int32_t margin = height >= 4096 ? 512 : 0;
    int32_t low = world->lower_x - margin, high = world->upper_x + margin;
    if (x <= low) {
        *hold = 21;
        return low;
    }
    if (x >= high) {
        *hold = 21;
        return high;
    }
    return x;
}
#endif
