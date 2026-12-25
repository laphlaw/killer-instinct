#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "core/render/fighter_frame_bounds.h"

enum {
    KI_EFFECT_FRAME_LINES = 3,
    /* The existing whole-group owner has room for larger frames. The
     * largest frame in the character effect bank is 10,832 bytes. */
    KI_EFFECT_FRAME_BYTES = 12288,
    KI_EFFECT_WHOLE_GROUP_BYTES = 8192,
    KI_EFFECT_FRAME_MAX_COUNT = 128,
};

typedef bool (*KiEffectFrameRead)(uint32_t offset, void *target, unsigned bytes);

typedef struct {
    uint32_t group_offset, group_bytes;
    uint32_t used;
    unsigned frame;
    /* Body and effect banks can use the same offsets. Each has its own reader. */
    KiEffectFrameRead read;
} KiEffectFrameLine;

typedef struct {
    KiEffectFrameLine lines[KI_EFFECT_FRAME_LINES];
    uint32_t lru;
    bool borrowed;
} KiEffectFrameCache;

/* The whole-group loader may overwrite every byte of the same owner. */
static inline void ki_effect_frame_release(KiEffectFrameCache *cache) {
    if (!cache->borrowed) {
        return;
    }
    memset(cache, 0, sizeof *cache);
}

static unsigned ki_effect_frame_offset(const uint8_t *header, unsigned extent, unsigned count,
                                       unsigned frame) {
    const unsigned header_bytes = 8 + count * 4;
    const unsigned size = ki_fighter_frame_word(header + 4);
    if (size < header_bytes || size > extent) {
        return 0;
    }
    unsigned offset = ki_fighter_frame_word(header + 4 + frame * 4);
    while (offset == size && frame > 1) {
        offset = ki_fighter_frame_word(header + 4 + --frame * 4);
    }
    return offset >= header_bytes && offset < size ? offset : 0;
}

static const uint8_t *ki_effect_frame_lookup(KiEffectFrameCache *cache, uint8_t *owner,
                                             unsigned capacity, uint32_t base, uint32_t extent,
                                             unsigned count, unsigned frame, unsigned group_limit,
                                             KiEffectFrameRead read) {
    if (capacity < KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES || !count ||
        count > KI_EFFECT_FRAME_MAX_COUNT || extent < 8 + count * 4 ||
        group_limit > KI_EFFECT_FRAME_BYTES) {
        return NULL;
    }

    if (!frame) {
        frame = 1;
    }
    if (frame > count) {
        frame = count;
    }
    const unsigned tag = extent <= group_limit ? 0 : frame;
    unsigned oldest = 0;
    uint32_t oldest_age = 0;
    for (unsigned i = 0; i < KI_EFFECT_FRAME_LINES; ++i) {
        KiEffectFrameLine *line = &cache->lines[i];
        if (line->group_bytes == extent && line->group_offset == base && line->frame == tag &&
            line->read == read) {
            line->used = ++cache->lru;
            const uint8_t *raw = owner + i * KI_EFFECT_FRAME_BYTES;
            if (tag) {
                return raw;
            }
            unsigned offset = ki_effect_frame_offset(raw, extent, count, frame);
            return offset ? raw + offset : NULL;
        }
        uint32_t age = line->group_bytes ? cache->lru - line->used : UINT32_MAX;
        if (age > oldest_age) {
            oldest = i;
            oldest_age = age;
        }
    }
    unsigned offset = 0, bytes = extent;
    if (tag) {
        uint8_t header[8 + KI_EFFECT_FRAME_MAX_COUNT * 4] __attribute__((aligned(16)));
        const unsigned header_bytes = 8 + count * 4;
        if (!read(base, header, header_bytes)) {
            return NULL;
        }
        offset = ki_effect_frame_offset(header, extent, count, frame);
        if (!offset) {
            return NULL;
        }
        bytes = ki_fighter_frame_bytes(header, count, offset);
        if (bytes < 8 || bytes > KI_EFFECT_FRAME_BYTES) {
            return NULL;
        }
    }

    uint8_t *raw = owner + oldest * KI_EFFECT_FRAME_BYTES;
    KiEffectFrameLine *line = &cache->lines[oldest];
    line->group_bytes = 0;
    cache->borrowed = true;
    if (!read(base + offset, raw, bytes)) {
        return NULL;
    }
    *line = (KiEffectFrameLine){base, extent, ++cache->lru, tag, read};
    if (tag) {
        return raw;
    }
    offset = ki_effect_frame_offset(raw, extent, count, frame);
    return offset ? raw + offset : NULL;
}
