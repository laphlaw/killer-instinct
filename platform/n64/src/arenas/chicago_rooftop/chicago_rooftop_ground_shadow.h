#pragma once

#include "platform/n64/src/arenas/coliseum/coliseum_ground_shadow.h"

/* Keep the projected shadow's fractional sampling and shear. A conservative
 * bounding box lets the interior painter skip clipping checks for each run. */
static __attribute__((noinline)) bool
ki_chicago_rooftop_shadow_interior(uint16_t *pixels, const KiFighter *fighter, const uint8_t *raw,
                                   unsigned bytes, KiScaledSpriteFrame *validated,
                                   unsigned min_scale, bool rooftop) {
    const unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    /* Small shadows are cheaper through the existing painter. */
    if (scale < min_scale || scale > 4352 || bytes < 14) {
        return false;
    }
    const int width = ki_shadow_le16(raw + 4);
    const int height = ki_shadow_le16(raw + 6);
    const int direction = fighter->facing;
    if ((direction != 1 && direction != -1) || width <= 0 || width > 256 || height <= 0 ||
        height > 256) {
        return false;
    }

    const int32_t screen_x =
        fighter->projection_scale ? fighter->screen_x_q16 : (int32_t)(fighter->screen_x * 65536.0f);
    const int ground_y = ki_shadow_ground_y_q8(fighter, scale, 288);
    const int vertical = scale >> 1;
    const int origin_y = (int16_t)ki_shadow_le16(raw + 2);
    const int offset = (((origin_y - 4) * vertical) >> 12) * vertical;
    const int yy = ground_y * 16 + 2048 + (rooftop ? -offset : offset);
    const int fraction = yy & 4095;
    const int32_t physical_x = rooftop ? (int32_t)(0u - (uint32_t)fighter->x_q8) : fighter->x_q8;
    const int shear = ((physical_x >> 8) - 400) * 256;
    const int origin_x = (int16_t)ki_shadow_le16(raw);
    const int xx = (screen_x >> 8) * 16 + 2048 - direction * origin_x * (int)scale +
                   (((rooftop ? (fraction ^ 4095) : fraction) * shear) >> 16);
    const int row_step = scale >> 2;
    const int initial_phase = rooftop ? fraction : fraction ^ 4095;
    const int outputs = (initial_phase + height * row_step) >> 12;
    int y = yy >> 12;
    if (outputs == 0 || y < 0 || y >= 240 || (rooftop ? 240 - y : y + 1) < outputs) {
        return false;
    }

    int x_accumulator = xx * 16;
    const int first_x = x_accumulator >> 16;
    const int last_x = (x_accumulator + (outputs - 1) * shear) >> 16;
    const int left = first_x < last_x ? first_x : last_x;
    const int right = first_x > last_x ? first_x : last_x;
    const int reach = (width * scale + 4095) >> 12;
    if (direction > 0 ? (left < 1 || right + reach >= 320) : (left - reach < 0 || right >= 319)) {
        return false;
    }
    if (!ki_scaled_sprite_frame_valid(raw, bytes, width, height, validated)) {
        return false;
    }

    const uint8_t *limit = raw + bytes - 5;
    const uint8_t *next = raw + 8;
    const int horizontal_phase = (xx & 4095) ^ (direction < 0 ? 4095 : 0);
    int phase = initial_phase + 4096;
    for (int output = 0; output < outputs;
         ++output, y += rooftop ? 1 : -1, x_accumulator += shear) {
        const uint8_t *row;
        phase -= 4096;
        do {
            row = next;
            next += *next;
            phase += row_step;
        } while (phase <= 4095);
        if (row + 1 >= limit) {
            break;
        }
        uint16_t *line = pixels + y * 320;
        int x = x_accumulator >> 16;
        int span_phase = horizontal_phase;
        const uint8_t *end = row + *row;
        for (const uint8_t *run = row + 1; run < end;) {
            const unsigned skip = run[1], length = run[2];
            run += 3 + length;
            span_phase += skip * scale;
            x += direction * (span_phase >> 12);
            span_phase &= 4095;
            span_phase += length * scale;
            const int count = span_phase >> 12;
            span_phase &= 4095;
            if (!count) {
                if (rooftop) {
                    ki_ground_shadow_edge(line + x);
                }
                continue;
            }
            ki_ground_shadow_edge(line + x - direction);
            if (direction > 0) {
                ki_ground_shadow_run(line + x, count);
            } else {
                ki_ground_shadow_run(line + x - count + 1, count);
                if (count == 3 && (x & 3) == 3) {
                    line[x - 2] = line[x];
                }
            }
            x += direction * count;
            ki_ground_shadow_edge(line + x);
        }
    }
    return true;
}
