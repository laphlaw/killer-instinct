/* Finds where a fighter sprite frame ends inside its compressed group. */

#ifndef KI_FIGHTER_FRAME_BOUNDS_H
#define KI_FIGHTER_FRAME_BOUNDS_H
#include <stdint.h>

static inline uint32_t ki_fighter_frame_word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Original compressed groups may alias or reorder frame offsets. The next
 * logical animation frame is not necessarily the end of this physical sprite.
 * Bound it by the nearest greater address, or the group's stored end. */
static inline unsigned ki_fighter_frame_bytes(const uint8_t *group, unsigned frames,
                                              unsigned offset) {
    unsigned end = ki_fighter_frame_word(group + 4);
    for (unsigned i = 0; i < frames; ++i) {
        unsigned candidate = ki_fighter_frame_word(group + 8 + i * 4);
        if (candidate > offset && candidate < end) {
            end = candidate;
        }
    }
    return end - offset;
}
#endif
