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

/* The caller has borrowed the complete directory, not necessarily the
 * pixels. For cycle accounting, reject the end marker instead of falling
 * back to a previous frame as a renderer may do. */
static inline unsigned ki_fighter_frame_span(const uint8_t *dir, unsigned frames, unsigned bytes,
                                             unsigned frame, unsigned *offset) {
    if (!dir || !frame || frame > frames || frames > UINT8_MAX || bytes < 8 + 4 * frames ||
        dir[2] != frames || ki_fighter_frame_word(dir + 4) != bytes) {
        return 0;
    }
    unsigned off = ki_fighter_frame_word(dir + 4 + 4 * frame);
    if (off < 8 + 4 * frames || off >= bytes) {
        return 0;
    }
    unsigned n = ki_fighter_frame_bytes(dir, frames, off);
    if (n < 8) {
        return 0;
    }
    *offset = off;
    return n;
}
#endif
