/* Coliseum's world limits and ground. */

#ifndef KI_STAGE_WORLD_H
#define KI_STAGE_WORLD_H
#include <stdint.h>

/* 08794..08a10 (stage 5 code, mode 1: Coliseum). The ground helper returns
 * the mode byte, 1, not zero. The stage skips the viewport clamp and clips to
 * its world table instead. Called before ordinary body separation. Flags
 * 0x18 and the distance can pass the clipped movement on to the opponent.
 * Canyon's mesh ground and the rooftop limits are elsewhere. */
static inline void ki_coliseum_world_tick(int32_t *x, int32_t *opponent_x, int32_t *ground,
                                          uint8_t *boundary_hold, unsigned flags,
                                          int32_t separation) {
    const int32_t low = -147456, high = 147456;
    int32_t prior = *x;
    *ground = 1; /* 08680..874c then a2-(a2>>2) at087bc. */
    if (*x <= low) {
        *x = low;
        *boundary_hold = 21;
    }
    if (*x >= high) {
        *x = high;
        *boundary_hold = 21;
    }
    if (*x != prior && (flags & 0x18) && separation < 0x9201) {
        *opponent_x += (*x - prior) * ((flags & 8) ? 2 : 1);
    }
}
#endif
