/* Draws fighter shadows on the floor, as the arcade's shadow routines do,
 * for flat stages and the Canyon's sloped floor. */

#ifndef KI_SHADOW_DRAW_H
#define KI_SHADOW_DRAW_H
#include <stdint.h>
#include <string.h>
#include "core/render_rows.h"
#include "core/simulation/simulation.h"
#include "core/generated/fighter_data.h"
#include "core/stages.h"
#ifndef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#endif

#ifndef KI_SHADOW_BGR_SURFACE
#define KI_SHADOW_BGR_SURFACE 0
#endif
static inline unsigned ki_shadow_le16(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8);
}

static inline unsigned ki_shadow_bgr(unsigned v) {
    if (KI_SHADOW_BGR_SURFACE) {
        return v;
    }
    return ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
}

static inline uint16_t ki_shadow_rgba(unsigned v) {
    if (KI_SHADOW_BGR_SURFACE) {
        return (uint16_t)v;
    }
    return ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
}

static inline void ki_shadow_pixel(uint16_t *pixels, int x, int y, int half) {
    if ((unsigned)x >= 320 || (unsigned)y >= 240 || !ki_feedback_region_row(y)) {
        return;
    }
    unsigned d = pixels[y * 320 + x];
    if (!KI_SHADOW_BGR_SURFACE) {
        pixels[y * 320 + x] =
            (half ? ((d & 0xf7bc) >> 1) : ((d & 0xfffe) - ((d & 0xe738) >> 2))) | 1;
        return;
    }
    d = half ? ((d & 0x7bde) >> 1) : d - ((d & 0x739c) >> 2);
    pixels[y * 320 + x] = ki_shadow_rgba(d);
}

/* The source clips opaque spans to the scanline, then darkens their adjacent
 * pixels through linear framebuffer pointers. An edge at x=-1 or x=320
 * therefore touches the neighboring row when it remains inside the buffer. */
static inline void ki_shadow_edge(uint16_t *pixels, int x, int y) {
    if (KI_PRESENTATION_ROW_CLIP && ((unsigned)x >= 320 || (unsigned)y >= 240)) {
        return;
    }
    int index = y * 320 + x;
    if ((unsigned)index >= 320 * 240 || !ki_feedback_region_row(index / 320)) {
        return;
    }
    unsigned d = pixels[index];
    if (!KI_SHADOW_BGR_SURFACE) {
        pixels[index] = ((d & 0xfffe) - ((d & 0xe738) >> 2)) | 1;
        return;
    }
    pixels[index] = ki_shadow_rgba(d - ((d & 0x739c) >> 2));
}

static inline int ki_shadow_span(uint16_t *pixels, int x, int y, int count, int direction) {
    if (direction > 0) {
        if (x < 0 && x + count > 0) {
            count += x;
            x = 0;
        }
        if (x >= 0 && x < 320 && x + count > 320) {
            count = 320 - x;
        }
    } else if (x >= 320 && x - count < 320) {
        count = 320 - (x - count);
        x = 319;
    } else if (x >= 0 && x < 320 && x - count < -1) {
        count = x + 1;
    }
    if (x >= 0 && x < 320) {
        ki_shadow_edge(pixels, x - direction, y);
        if (count > 0 && (direction == 1 || direction == -1) && (unsigned)y < 240 &&
            ki_feedback_region_row(y) && x + (direction < 0 ? 1 - count : 0) >= 0 &&
            x + (direction > 0 ? count - 1 : 0) < 320) {
            uint16_t *dst = pixels + y * 320 + x + (direction < 0 ? 1 - count : 0);
            uint64_t mask =
                KI_SHADOW_BGR_SURFACE ? UINT64_C(0x7bde7bde7bde7bde) : UINT64_C(0xf7bcf7bcf7bcf7bc);
            uint64_t alpha = KI_SHADOW_BGR_SURFACE ? 0 : UINT64_C(0x0001000100010001);
            int i = 0;
            for (; i + 4 <= count; i += 4) {
                uint64_t v;
                memcpy(&v, dst + i, 8);
                v = ((v & mask) >> 1) | alpha;
                memcpy(dst + i, &v, 8);
            }
            for (; i < count; ++i) {
                dst[i] = ((dst[i] & (KI_SHADOW_BGR_SURFACE ? 0x7bde : 0xf7bc)) >> 1) |
                         (KI_SHADOW_BGR_SURFACE ? 0 : 1);
            }
        } else {
            for (int i = 0; i < count; ++i) {
                ki_shadow_pixel(pixels, x + direction * i, y, 1);
            }
        }
        /* 117cc–117fc's mirrored three-pixel packed-word quirk. */
        if (direction < 0 && count == 3 && (x & 3) == 3 && (unsigned)y < 240 && x >= 2 &&
            ki_feedback_region_row(y)) {
            pixels[y * 320 + x - 2] = pixels[y * 320 + x];
        }
        ki_shadow_edge(pixels, x + direction * count, y);
    }
    return x + direction * count;
}

/* Actor95 mask9: 01e28 selects the 113e8 background-darkening renderer at
 * the body's position. Unlike the ground shadow, this has no shear or
 * elevation cancellation. Its first source-row step is half the vertical
 * scale; 113b8's branch delay slot restores the full step thereafter. */
static inline void ki_shadow_body(uint16_t *pixels, const KiFighter *fighter, const uint8_t *raw,
                                  unsigned raw_bytes) {
    int direction = fighter->facing;
    unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    unsigned sx = fighter->sprite_scale_x ? (scale * fighter->sprite_scale_x) >> 12 : scale;
    unsigned sy = fighter->sprite_scale_y ? (scale * fighter->sprite_scale_y) >> 12 : scale;
    if (!sx || !sy || raw_bytes < 9) {
        return;
    }
    int xx =
        (fighter->screen_x_q16 >> 8) * 16 + 2048 - direction * (int16_t)ki_shadow_le16(raw) * sx;
    int yy = (fighter->screen_y_q16 >> 8) * 16 + 2048 + (int16_t)ki_shadow_le16(raw + 2) * sy;
    int phase = ((yy & 4095) ^ 4095) + 4096, y = yy >> 12;
    int horizontal_phase = (xx & 4095) ^ (direction < 0 ? 4095 : 0);
    unsigned rows = (ki_shadow_le16(raw + 6) * sy) >> 12, step = sy >> 1;
    const uint8_t *p = raw + 8, *row = p, *limit = raw + raw_bytes - 5;
    for (unsigned output = 0; output < rows; ++output, --y, step = sy) {
        phase -= 4096;
        while (phase <= 4095) {
            if (p >= limit) {
                return;
            }
            row = p;
            p += *p;
            phase += step;
        }
        if (row + 1 >= limit) {
            return;
        }
        int x = xx >> 12, span_phase = horizontal_phase;
        const uint8_t *r = row + 1, *end = row + *row;
        while (r < end) {
            int raw_count = r[2];
            span_phase += r[1] * sx;
            x += direction * (span_phase >> 12);
            span_phase &= 4095;
            span_phase += raw_count * sx;
            int count = span_phase >> 12;
            span_phase &= 4095;
            if (!count) {
                r += 3 + raw_count;
                continue;
            }
            x = ki_shadow_span(pixels, x, y, count, direction);
            r += 3 + raw_count;
        }
    }
}

/* 01950..019a4. During a roof fall the floor is 65536 units below the
 * deck. Keep the anchor wide until the offscreen position is in Q8. */
static inline int ki_shadow_ground_y_q8(const KiFighter *fighter, unsigned scale,
                                        unsigned coefficient) {
    int32_t y =
        fighter->projection_scale ? fighter->screen_y_q16 : (int32_t)(fighter->screen_y * 65536.0f);
    int64_t offset = (int64_t)fighter->shadow_height_q8 * ((coefficient * scale) >> 8);
    return (int)((y + (offset >> 4)) >> 8);
}

/* Original grounded shadow: quarter-height source row sampler,
 * stage-specific direction/anchor, moving shear, and packed BGR555 darkening.
 * See tools/verify/verify_fighters.py for the shadow verification check. */
static inline void ki_shadow_draw_stage(uint16_t *pixels, const KiFighter *fighter,
                                        const KiSpriteFrame *frame, const uint8_t *blob,
                                        unsigned stage) {
    const uint8_t *raw = blob + frame->raw_offset;
    int ox = (int16_t)ki_shadow_le16(raw), oy = (int16_t)ki_shadow_le16(raw + 2);
    int height = ki_shadow_le16(raw + 6), direction = fighter->facing;
    unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    int screen_x_q8 = (fighter->projection_scale ? fighter->screen_x_q16
                                                 : (int32_t)(fighter->screen_x * 65536.0f)) >>
                      8;
    /* 018E8..019DC. Rooftops share Canyon's negative framebuffer
     * stride but retain the standard ground offset. Their native
     * horizontal coordinate is opposite the actor's physical X. */
    int roof = stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_DESERT_ROOFTOP;
    int downward = stage == KI1_STAGE_CANYON || roof;
    unsigned coefficient = 288;
    if (stage == KI1_STAGE_CANYON) {
        int extra = (int)((uint32_t)fighter->shadow_height_q8 >> 9) - 16;
        if (extra < 0) {
            extra = 0;
        }
        if (extra > 76) {
            extra = 76;
        }
        coefficient = 196 + (unsigned)extra;
    }
    int screen_y_q8 = ki_shadow_ground_y_q8(fighter, scale, coefficient);
    int vertical = scale >> 1;
    int origin_y = (((oy - 4) * vertical) >> 12) * vertical;
    int yy = screen_y_q8 * 16 + 2048 + (downward ? -origin_y : origin_y);
    int32_t physical_x = roof ? (int32_t)(0u - (uint32_t)fighter->x_q8) : fighter->x_q8;
    int shear = ((physical_x >> 8) - 400) * 256;
    /* 109d0 applies fractional-row shear before saving6254. The scaled
     * 10c2c path keeps that x accumulator and mirrors only the run phase. */
    int xx = screen_x_q8 * 16 + 2048 - direction * ox * scale;
    int fraction = yy & 4095;
    xx += ((downward ? fraction ^ 4095 : fraction) * shear) >> 16;
    int phase = (downward ? fraction : fraction ^ 4095) + 4096;
    int y = yy >> 12, source = 0, xacc = xx * 16;
    int horizontal_phase = (xx & 4095) ^ (direction < 0 ? 4095 : 0);
    const uint8_t *p = raw + 8, *row = p;
    while (source < height) {
        phase -= 4096;
        while (phase <= 4095) {
            if (source >= height) {
                return;
            }
            row = p;
            p += *p;
            ++source;
            phase += scale >> 2;
        }
        /* Original source safety boundary is next frame offset minus5. */
        if (frame->reserved && (int)(row + 1 - raw) >= (int)frame->raw_bytes - 5) {
            return;
        }
        int x = xacc >> 16, span_phase = horizontal_phase;
        const uint8_t *r = row + 1, *end = row + *row;
        while (r < end) {
            int skip = r[1], raw_count = r[2];
            span_phase += skip * scale;
            x += direction * (span_phase >> 12);
            span_phase &= 4095;
            span_phase += raw_count * scale;
            int count = span_phase >> 12;
            span_phase &= 4095;
            if (!count) {
                /* 11594/116d8 branch straight to the trailing edge store
                 * when a scaled run rounds to zero, as on Canyon. */
                if (downward && x >= 0 && x < 320) {
                    ki_shadow_edge(pixels, x, y);
                }
                r += 3 + raw_count;
                continue;
            }
            x = ki_shadow_span(pixels, x, y, count, direction);
            r += 3 + raw_count;
        }
        y += downward ? 1 : -1;
        xacc += shear;
    }
}

/* The older entry point, kept for tests; it uses the Mountain Temple projection. */
static inline void ki_shadow_draw(uint16_t *pixels, const KiFighter *fighter,
                                  const KiSpriteFrame *frame, const uint8_t *blob) {
    ki_shadow_draw_stage(pixels, fighter, frame, blob, KI1_STAGE_MOUNTAIN_TEMPLE);
}

#endif
