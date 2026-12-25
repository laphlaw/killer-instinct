#pragma once

/* These rows use the same integer anchor and edge blend as the prepared-run
 * painter. Preparation has already checked the row lengths and X bounds. */
static void ki_sky_platform_draw_unity_body(uint16_t *pixels, const FrameCache *frame,
                                            const uint16_t *palette, int x0, int y0, int facing) {
    uint16_t rgba[128];
    for (unsigned i = 0; i < 128; ++i) {
        rgba[i] = cached_rgba(palette[i]);
    }

    const uint8_t *row = frame->raw + 8;
    unsigned runs = 0, colors = 0;
    for (int i = 0; i < frame->height; ++i) {
        const uint8_t *end = row + *row;
        int y = y0 - i, x = x0;
        for (const uint8_t *run = row + 1; run < end;) {
            unsigned flags = run[0], count = run[2];
            x += facing * run[1];
            const uint8_t *samples = run + 3;
            assert(count && runs < KI_BODY_RUN_CAPACITY &&
                   colors + count <= KI_BODY_COLOR_CAPACITY);
            ++runs;
            colors += count;
            if ((unsigned)y < 240) {
                edge(pixels, x - facing, y, palette[samples[0] >> 1], (flags >> 1) & 3);
                uint16_t *dst = pixels + y * 320 + x;
                for (unsigned j = 0; j < count; ++j) {
                    *dst = rgba[samples[j] >> 1];
                    dst += facing;
                }
                edge(pixels, x + facing * (int)count, y, palette[samples[count - 1] >> 1],
                     (flags >> 4) & 3);
            }
            x += facing * (int)count;
            run = samples + count;
        }
        row = end;
    }
}
