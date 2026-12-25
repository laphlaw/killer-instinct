#pragma once

typedef uint64_t KiShadowWord __attribute__((may_alias));

static inline void ki_ground_shadow_run(uint16_t *dst, unsigned count) {
    while (count && ((uintptr_t)dst & 7)) {
        *dst = ((*dst & 0xf7bc) >> 1) | 1;
        ++dst;
        --count;
    }
    while (count >= 4) {
        KiShadowWord *word = (KiShadowWord *)dst;
        *word = ((*word & UINT64_C(0xf7bcf7bcf7bcf7bc)) >> 1) | UINT64_C(0x0001000100010001);
        dst += 4;
        count -= 4;
    }
    while (count--) {
        *dst = ((*dst & 0xf7bc) >> 1) | 1;
        ++dst;
    }
}

static inline void ki_ground_shadow_edge(uint16_t *dst) {
    const unsigned pixel = *dst;
    *dst = ((pixel & 0xfffe) - ((pixel & 0xe738) >> 2)) | 1;
}

/* At unit projection there are no horizontal fractional samples. Each
 * output scanline consumes four source rows and retains the original shear. */
static __attribute__((noinline)) bool ki_coliseum_shadow_unit(uint16_t *pixels,
                                                              const KiFighter *fighter,
                                                              const uint8_t *raw, unsigned bytes,
                                                              KiScaledSpriteFrame *validated) {
    const unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    if (scale != 4096 || bytes < 14) {
        return false;
    }
    const int width = ki_shadow_le16(raw + 4);
    const int height = ki_shadow_le16(raw + 6);
    const int direction = fighter->facing;
    if ((direction != 1 && direction != -1) || width <= 0 || width > 256 || height <= 0 ||
        height > 256) {
        return false;
    }

    const int32_t sx =
        fighter->projection_scale ? fighter->screen_x_q16 : (int32_t)(fighter->screen_x * 65536.0f);
    const int32_t sy =
        fighter->projection_scale ? fighter->screen_y_q16 : (int32_t)(fighter->screen_y * 65536.0f);
    const int y_anchor = (int32_t)(sy + (int64_t)fighter->shadow_height_q8 * 288) >> 8;
    const int origin_y = (int16_t)ki_shadow_le16(raw + 2);
    const int yy = y_anchor * 16 + 2048 + (((origin_y - 4) >> 1) * 2048);
    const int fraction = yy & 4095;
    const int shear = ((fighter->x_q8 >> 8) - 400) * 256;
    const int origin_x = (int16_t)ki_shadow_le16(raw);
    const int xx = (sx >> 8) * 16 + 2048 - direction * origin_x * 4096 + ((fraction * shear) >> 16);
    const int first_row = fraction >> 10;
    if (first_row >= height) {
        return false;
    }
    int y = yy >> 12;
    const int outputs = (height - first_row + 3) >> 2;
    if (y >= 240 || y + 1 < outputs) {
        return false;
    }

    /* Require the two edge pixels of every possible run to fit on the
     * same scanline. The original handles clipping and wrapped edges. */
    int x_accumulator = xx * 16;
    const int first_x = x_accumulator >> 16;
    const int last_x = (x_accumulator + (outputs - 1) * shear) >> 16;
    const int left = first_x < last_x ? first_x : last_x;
    const int right = first_x > last_x ? first_x : last_x;
    if (direction > 0 ? (left < 1 || right + width >= 320) : (left - width < 0 || right >= 319)) {
        return false;
    }
    if (!ki_scaled_sprite_frame_valid(raw, bytes, width, height, validated)) {
        return false;
    }

    const uint8_t *limit = raw + bytes - 5;
    const uint8_t *row = raw + 8;
    for (int i = 0; i < first_row; ++i) {
        row += *row;
    }
    for (int source = first_row; source < height; source += 4, --y, x_accumulator += shear) {
        if (row + 1 >= limit) {
            break;
        }
        uint16_t *line = pixels + y * 320;
        int x = x_accumulator >> 16;
        const uint8_t *end = row + *row;
        for (const uint8_t *run = row + 1; run < end;) {
            const unsigned count = run[2];
            x += direction * (int)run[1];
            run += 3 + count;
            if (!count) {
                continue;
            }
            ki_ground_shadow_edge(line + x - direction);
            if (direction > 0) {
                ki_ground_shadow_run(line + x, count);
            } else {
                ki_ground_shadow_run(line + x - (int)count + 1, count);
                /* Preserve the original mirrored packed three-pixel store. */
                if (count == 3 && (x & 3) == 3) {
                    line[x - 2] = line[x];
                }
            }
            x += direction * (int)count;
            ki_ground_shadow_edge(line + x);
        }
        if (source + 4 < height) {
            row = end;
            row += *row;
            row += *row;
            row += *row;
        }
    }
    return true;
}
