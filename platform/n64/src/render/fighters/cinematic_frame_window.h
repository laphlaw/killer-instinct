#ifndef KI_N64_CINEMATIC_FRAME_WINDOW_H
#define KI_N64_CINEMATIC_FRAME_WINDOW_H

#include <stdbool.h>
#include <stdint.h>
#include "core/render/fighter_frame_bounds.h"

typedef struct {
    unsigned offset, bytes;
    const uint8_t *pixels;
} KiN64CinematicPose;

typedef struct {
    unsigned offset, bytes;
    bool header_ready;
} KiN64CinematicWindow;

typedef bool (*KiN64CinematicRead)(void *context, unsigned source, unsigned target, unsigned bytes);

static inline KiN64CinematicPose ki_n64_cinematic_pose(KiN64CinematicWindow *window,
                                                       const uint8_t *slot, unsigned capacity,
                                                       unsigned length, unsigned count,
                                                       unsigned frame, KiN64CinematicRead read,
                                                       void *context) {
    enum { RSP_TAIL_BYTES = 272 };

    const KiN64CinematicPose invalid = {0};
    if (!count || count > UINT8_MAX) {
        return invalid;
    }
    const unsigned header = 8 + count * 4;
    const unsigned target = (header + 15) & ~15u;
    if (header >= length || capacity <= target + RSP_TAIL_BYTES) {
        return invalid;
    }
    if (!window->header_ready) {
        if (!read(context, 0, 0, header) || ki_fighter_frame_word(slot + 4) != length) {
            return invalid;
        }
        for (unsigned i = 0; i < count; ++i) {
            const unsigned offset = ki_fighter_frame_word(slot + 8 + i * 4);
            if (offset != length && (offset < header || offset > length || length - offset < 8)) {
                return invalid;
            }
        }
        window->header_ready = true;
    }
    if (!frame) {
        frame = 1;
    }
    if (frame > count) {
        frame = count;
    }
    unsigned offset = ki_fighter_frame_word(slot + 4 + frame * 4);
    while (offset == length && frame > 1) {
        offset = ki_fighter_frame_word(slot + 4 + --frame * 4);
    }
    if (offset == length) {
        return invalid;
    }
    if (window->offset != offset) {
        const unsigned bytes = ki_fighter_frame_bytes(slot, count, offset);
        if (bytes < 8 || bytes > capacity - target - RSP_TAIL_BYTES) {
            return invalid;
        }
        window->offset = 0;
        if (!read(context, offset, target, bytes)) {
            return invalid;
        }
        window->offset = offset;
        window->bytes = bytes;
    }
    return (KiN64CinematicPose){offset, window->bytes, slot + target};
}

#endif
