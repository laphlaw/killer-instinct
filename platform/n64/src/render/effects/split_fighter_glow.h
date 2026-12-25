#pragma once

/* The normal framebuffer and the glow are already in native RGBA mode. Each
 * engine owns whole scanlines, with a local syncpoint before the next painter. */
static __attribute__((noinline)) bool
ki_split_fighter_glow(uint16_t *pixels, const KiHitEffectVisual *visual, const uint8_t *raw,
                      const uint16_t colors[32], int left, int right, int bottom,
                      const uint8_t *owner, unsigned capacity) {
    enum { row_dma_bytes = 96, framebuffer_dma_bytes = 512 };

    const uint32_t overlay = ki_n64_fighter_glow_overlay();
    if (!overlay || ((uintptr_t)pixels & 63)) {
        return false;
    }

    const int width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    const int direction = visual->facing;
    const int x = (((visual->screen_x_q16 >> 8) + 128) >> 8) - direction * (int16_t)ki_fx_le16(raw);
    const int y = (((visual->screen_y_q16 >> 8) + 128) >> 8) + (int16_t)ki_fx_le16(raw + 2);
    const int after = direction > 0 ? x + width : x + 1;
    const int first = after - width;
    const int aligned_left = first & ~7;
    const int aligned_right = (after + 7) & ~7;
    const int top = y - height + 1;
    const int first_y = top > 0 ? top : 0;
    const int last_y = y < bottom ? y : bottom - 1;
    const int visible = last_y - first_y + 1;
    if (first < left || after > right ||
        (aligned_right - aligned_left) * 2 > framebuffer_dma_bytes || visible < 128 ||
        height > 320) {
        return false;
    }

    const int band_first = visible * 7 / 16;
    const int band_rows = visible * 3 / 8;
    const int band_end = band_first + band_rows;
    const int band_bottom_y = last_y - band_first;
    const int band_top_y = last_y - band_end + 1;
    const uintptr_t storage = (uintptr_t)owner;
    const uintptr_t limit = storage + capacity;
    if ((uintptr_t)raw < storage || (uintptr_t)raw + 8 > limit) {
        return false;
    }

    /* The asset loader validates the packed rows. The RSP uses a fixed DMA
     * window for each one, so also check its aligned address in the owner. */
    const uint8_t *row = raw + 8, *visible_src = NULL, *band_src = NULL, *tail_src = NULL;
    for (int i = last_y - y; i < visible; ++i) {
        const uintptr_t start = (uintptr_t)row;
        const uintptr_t dma = start & ~(uintptr_t)7;
        if (start >= limit || !*row || start + *row > limit) {
            return false;
        }
        if (i >= band_first && i < band_end &&
            (start - dma + *row > row_dma_bytes || dma < storage || dma + row_dma_bytes > limit)) {
            return false;
        }
        if (i == 0) {
            visible_src = row;
        } else if (i == band_first) {
            band_src = row;
        } else if (i == band_end) {
            tail_src = row;
        }
        row += *row;
    }

    _Alignas(16) struct {
        uint16_t palette[32];
        int16_t x, dx;
        uint16_t rows, framebuffer_bytes;
        uint16_t padding[4];
    } job = {
        .x = (x - aligned_left) * 2,
        .dx = direction * 2,
        .rows = band_rows,
        .framebuffer_bytes = (aligned_right - aligned_left) * 2,
    };

    for (unsigned i = 0; i < 32; ++i) {
        job.palette[i] = colors[i] ? colors[i] : 0x8000;
    }

    data_cache_hit_writeback(&job, sizeof job);
    data_cache_hit_writeback(band_src, tail_src - band_src);
    data_cache_hit_writeback_invalidate(pixels + band_top_y * 320, band_rows * 640);
    rspq_write(overlay, 1, PhysicalAddr(pixels + band_bottom_y * 320 + aligned_left),
               PhysicalAddr(&job), PhysicalAddr(band_src));
    const rspq_syncpoint_t done = rspq_syncpoint_new();
    rspq_flush();

    const int origin = x + (direction < 0);
    row = visible_src;
    for (int screen_y = last_y; screen_y > band_bottom_y; --screen_y) {
        const uint8_t *end = row + *row;
        ki_large_glow_row(pixels + screen_y * 320, row + 1, end, colors, origin, direction, 0, left,
                          right);
        row = end;
    }
    row = tail_src;
    for (int screen_y = band_top_y - 1; screen_y >= first_y; --screen_y) {
        const uint8_t *end = row + *row;
        ki_large_glow_row(pixels + screen_y * 320, row + 1, end, colors, origin, direction, 0, left,
                          right);
        row = end;
    }
    rspq_syncpoint_wait(done);
    return true;
}
