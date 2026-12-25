#pragma once

enum { WARP_LOAD_WORDS = 8, WARP_RECT_WORDS = 2 };

static inline void ki_packed_warp_load(uint64_t *q, const surface_t *source, unsigned sx,
                                       unsigned sy, unsigned width, unsigned height) {
    const unsigned pitch = (width * 2 + 7) & ~7u;
    q[0] = UINT64_C(0xe700000000000000);
    q[1] = ((uint64_t)(0xfd100000 | (source->stride / 2 - 1)) << 32) | PhysicalAddr(source->buffer);
    q[2] = UINT64_C(0xe800000000000000);
    q[3] = ((uint64_t)(0xf5100000 | ((pitch / 8) << 9)) << 32) | 0x00080200;
    q[4] = UINT64_C(0xe600000000000000);
    const uint32_t a = (sx * 4 << 12) | (sy * 4);
    const uint32_t b = ((sx + width - 1) * 4 << 12) | ((sy + height - 1) * 4);
    q[5] = ((uint64_t)(0xf4000000 | a) << 32) | b;
    q[6] = UINT64_C(0xe800000000000000);
    q[7] = ((uint64_t)(0xf2000000 | a) << 32) | b;
}

static inline void ki_packed_warp_rect(uint64_t *q, unsigned dx, unsigned dy, unsigned sx,
                                       unsigned sy, unsigned width, unsigned height) {
    q[0] = ((uint64_t)(0xe4000000 | ((dx + width - 1) * 4 << 12) | ((dy + height - 1) * 4)) << 32) |
           (dx * 4 << 12) | (dy * 4);
    q[1] = ((uint64_t)((sx * 32 << 16) | (sy * 32)) << 32) | 0x10000400;
}

/* Consecutive rectangles that sample the same source rows can share a TMEM
 * load. Keep their absolute texel coordinates and destination order. */
typedef struct {
    const surface_t *source;
    unsigned first_x, last_x, y, height, command;
} KiPackedWarpLoad;

static void ki_packed_warp_finish_load(KiPackedWarpLoad *load) {
    if (load->source) {
        ki_packed_warp_load(stage_raw_words + load->command, load->source, load->first_x, load->y,
                            load->last_x - load->first_x + 1, load->height);
    }
}

static inline void ki_packed_warp_group_piece(KiPackedWarpLoad *load, const surface_t *source,
                                              unsigned dx, unsigned dy, unsigned sx, unsigned sy,
                                              unsigned width, unsigned height) {
    const unsigned end_x = sx + width - 1;
    const unsigned left = sx < load->first_x ? sx : load->first_x;
    const unsigned right = end_x > load->last_x ? end_x : load->last_x;
    const unsigned extent = right - left + 1;
    const bool append = load->source == source && load->y == sy && load->height == height &&
                        extent <= 240 && (((extent * 2 + 7) & ~7u) * height <= 4096);
    const unsigned words = append ? WARP_RECT_WORDS : WARP_LOAD_WORDS + WARP_RECT_WORDS;
    if (stage_raw_count > KI_STAGE_RAW_WORDS - words) {
        stage_raw_overflow = true;
        return;
    }
    if (append) {
        load->first_x = left;
        load->last_x = right;
    } else {
        ki_packed_warp_finish_load(load);
        *load = (KiPackedWarpLoad){source, sx, end_x, sy, height, stage_raw_count};
        stage_raw_count += WARP_LOAD_WORDS;
    }
    ki_packed_warp_rect(stage_raw_words + stage_raw_count, dx, dy, sx, sy, width, height);
    stage_raw_count += WARP_RECT_WORDS;
    ++stage_raw_pieces;
}

/* Keep one packet writer shared by both strip encodings to preserve boot heap. */
static __attribute__((noinline)) void ki_packed_warp_piece(KiPackedWarpLoad *load,
                                                           const surface_t *source, unsigned dx,
                                                           unsigned dy, unsigned sx, unsigned sy,
                                                           unsigned width, unsigned height) {
    if (load) {
        ki_packed_warp_group_piece(load, source, dx, dy, sx, sy, width, height);
        return;
    }
    if (stage_raw_count > KI_STAGE_RAW_WORDS - (WARP_LOAD_WORDS + WARP_RECT_WORDS)) {
        stage_raw_overflow = true;
        return;
    }
    uint64_t *q = stage_raw_words + stage_raw_count;
    ki_packed_warp_load(q, source, sx, sy, width, height);
    ki_packed_warp_rect(q + WARP_LOAD_WORDS, dx, dy, sx, sy, width, height);
    stage_raw_count += WARP_LOAD_WORDS + WARP_RECT_WORDS;
    ++stage_raw_pieces;
}
