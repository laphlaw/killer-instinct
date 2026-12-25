/* Compare the N64 run accelerator against the scalar arcade renderer, including
 * clipped antialiasing and the original adjacent-framebuffer-row edge writes.
 * cc -O2 -I. platform/n64/tests/host/scaled_sprite_clip.c -o /tmp/scaled-clip
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/effects/hit_effects_render.h"
#include "core/effects/shadow_draw.h"
#include "platform/n64/src/render/sprites/scaled_sprite_rows.h"
#include "platform/n64/src/arenas/coliseum/coliseum_ground_shadow.h"
static const unsigned surface_bgr = 0;
#include "platform/n64/src/render/fighters/raw_fighters/shadow_spans.inc"
#include "core/render/fighter_frame_bounds.h"
#include "core/generated/fighter_stream_data.h"
static uint16_t expected[320 * 240], actual[320 * 240], palette[128];
static unsigned seed = 0x517ac31;

static unsigned random32(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static void put16(uint8_t *p, unsigned v) {
    p[0] = v;
    p[1] = v >> 8;
}

static void original_frames(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    assert(!fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size > 0);
    rewind(file);
    uint8_t *bank = malloc(size);
    assert(bank);
    assert(fread(bank, 1, size, file) == (size_t)size);
    fclose(file);
    unsigned cases = 0, unsupported = 0;
    for (unsigned ch = 0; ch < KI_FIGHTER_ASSET_CHARACTERS; ++ch) {
        for (unsigned group = 0; group < 200; ++group) {
            const KiFighterGroup *g = &ki_fighter_groups[ch][group];
            if (!g->body_rle || !g->frames) {
                continue;
            }
            assert((size_t)g->offset + g->bytes <= (size_t)size);
            const uint8_t *packed = bank + g->offset;
            for (unsigned f = 0; f < g->frames; ++f) {
                unsigned off = ki_fighter_frame_word(packed + 8 + f * 4);
                if (off == g->bytes) {
                    continue;
                }
                const uint8_t *raw = packed + off;
                unsigned bytes = ki_fighter_frame_bytes(packed, g->frames, off);
                int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
                KiScaledSpriteFrame status = KI_SCALED_SPRITE_UNCHECKED;
                for (unsigned pose = 0; pose < 12; ++pose) {
                    int d = pose & 1 ? -1 : 1, scale = pose % 3 == 0   ? 4009
                                                       : pose % 3 == 1 ? 4251
                                                                       : 4096;
                    int x = pose < 4 ? (d < 0 ? 340 : -20) : pose < 8 ? (d < 0 ? 319 : 0) : 160;
                    int y = pose < 4 ? 200 : pose < 8 ? 60 : 250;
                    KiHitEffectVisual v = {x * 65536 + d * ox * scale * 16 + 213 * 16,
                                           y * 65536 - oy * scale * 16 + 379 * 16,
                                           scale,
                                           scale,
                                           d,
                                           0};
                    for (unsigned i = 0; i < 320 * 240; ++i) {
                        expected[i] = (uint16_t)(i * 91 + cases * 17);
                    }
                    memcpy(actual, expected, sizeof actual);
                    if (!ki_draw_scaled_sprite_interior(actual, &v, raw, bytes, palette, 0, 320,
                                                        240, &status)) {
                        assert(!memcmp(actual, expected, sizeof actual));
                        ++unsupported;
                        continue;
                    }
                    ki_hit_effect_draw_rect_raw(expected, &v, raw, palette, 0, 320, 240);
                    if (memcmp(actual, expected, sizeof actual)) {
                        fprintf(stderr,
                                "Original mismatch character=%u group=%u frame=%u pose=%u\n", ch,
                                group, f, pose);
                        exit(1);
                    }
                    ++cases;
                }
            }
        }
    }
    printf("PASS: %u original-frame comparisons, %u safely declined\n", cases, unsupported);
    free(bank);
}

/* Unit projection samples every fourth row. Compare all four starting
 * rows and both facings against the Mountain Temple ground painter. */
static void temple_ground_shadow(const uint8_t *raw, unsigned bytes) {
    KiSpriteFrame frame = {.raw_bytes = bytes, .reserved = 1};
    KiScaledSpriteFrame status = KI_SCALED_SPRITE_UNCHECKED;
    for (int d = -1; d <= 1; d += 2) {
        for (int phase = 0; phase < 4; ++phase) {
            KiFighter fighter = {.projection_scale = 4096,
                                 .facing = d,
                                 .x_q8 = (400 + d * 64) * 256,
                                 .screen_x_q16 =
                                     (160 - d * 80 + d * (int16_t)ki_fx_le16(raw)) * 65536,
                                 .screen_y_q16 = 180 * 65536 + phase * 16384};
            for (unsigned i = 0; i < 320 * 240; ++i) {
                expected[i] = (uint16_t)(i * 91 + phase * 17);
            }
            memcpy(actual, expected, sizeof actual);
            ki_shadow_draw_stage(expected, &fighter, &frame, raw, KI1_STAGE_MOUNTAIN_TEMPLE);
            assert(ki_coliseum_shadow_unit(actual, &fighter, raw, bytes, &status));
            assert(!memcmp(actual, expected, sizeof actual));
        }
    }
}

static void ultra_shadow_shading(void) {
    /* Preserve several shades within a single run, including clipped and
     * mirrored poses. Bit zero of each source byte is camera data. */
    uint8_t pose[] = {0, 0,  0,  0,  16,   0,  2,  0,   16,  0xc0, 1,   12, 8,
                      9, 32, 33, 64, 65,   96, 97, 128, 129, 192,  193, 14, 0xc0,
                      0, 2,  8,  32, 0xc0, 6,  5,  64,  96,  128,  160, 192};
    uint16_t colors[128] = {0};
    for (unsigned i = 0; i < 120; ++i) {
        colors[i] = (i >> 2) * 0x421;
    }
    const int starts[] = {0, 150, 151, 152, 153, 319};
    for (int d = -1; d <= 1; d += 2) {
        for (int scale = 4095; scale <= 4608; scale = scale == 4095 ? 4096 : scale + 64) {
            for (unsigned i = 0; i < sizeof starts / sizeof starts[0]; ++i) {
                int x = starts[i];
                for (int y = 0; y <= 100; y += 100) {
                    KiHitEffectVisual v = {x << 16, y << 16, scale, scale, d, 0};
                    memset(actual, 0, sizeof actual);
                    memset(expected, 0, sizeof expected);
                    ki_hit_effect_draw_rect_raw(expected, &v, pose, colors, 0, 320, 240);
                    draw_shadow_spans(actual, &v, pose, colors, 0, 320, 240);
                    assert(!memcmp(actual, expected, sizeof actual));
                    if (x == 150) {
                        assert(actual[y * 320 + x + 2 * d] != actual[y * 320 + x + 10 * d]);
                    }
                }
            }
        }
    }
}

static void afterimage_palette_offsets(void) {
    /* Bit zero carries camera-map data in the installed fighter bank. */
    uint8_t pose[] = {0, 0, 0, 0, 8, 0, 1, 0, 12, 0xc0, 0, 8, 2, 255, 6, 8, 10, 12, 14, 16};
    uint16_t colors[128] = {0};
    colors[127] = 0x7fff;
    for (int facing = -1; facing <= 1; facing += 2) {
        for (int scale = 4096; scale <= 4256; scale += 160) {
            KiHitEffectVisual v = {150 << 16, 100 << 16, scale, 4096, facing, 0};
            memset(actual, 0, sizeof actual);
            memset(expected, 0, sizeof expected);
            ki_hit_effect_draw_rect_raw(expected, &v, pose, colors, 0, 320, 240);
            draw_shadow_spans(actual, &v, pose, colors, 0, 320, 240);
            assert(actual[100 * 320 + 150 + facing] == 0xffff);
            assert(memcmp(actual, expected, sizeof actual) == 0);
        }
    }
}

static void enlarged_body_clip(void) {
    /* Axe Uppercut reaches a Q12 scale of 597436 as the pose crosses
     * the camera. Include runs that cross each edge and miss entirely. */
    const uint8_t pose[] = {0, 0, 0, 0, 8, 0, 1, 0, 12, 0x36, 0, 8, 2, 5, 6, 8, 10, 12, 14, 16};
    const int starts[] = {-1400, -340, 0, 319, 720, 1800};
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = i * 141;
    }
    for (int d = -1; d <= 1; d += 2) {
        for (unsigned i = 0; i < sizeof starts / sizeof *starts; ++i) {
            for (int y = -1; y <= 481; y += 241) {
                KiHitEffectVisual v = {starts[i] * 65536 + 12345, y * 65536, 597436, 597436, d, 0};
                memset(actual, 0x55, sizeof actual);
                memcpy(expected, actual, sizeof actual);
                ki_hit_effect_draw_rect_raw(expected, &v, pose, palette, 0, 320, 240);
                draw_shadow_spans(actual, &v, pose, palette, 0, 320, 240);
                assert(!memcmp(actual, expected, sizeof actual));
            }
        }
    }
}

int main(int argc, char **argv) {
    enlarged_body_clip();
    ultra_shadow_shading();
    afterimage_palette_offsets();
    const int scales[] = {1024, 2048, 3072, 4009, 4095, 4096, 4097, 4251, 6144, 8192};
    const int xs[] = {-140, -2, -1, 0, 1, 2, 79, 159, 239, 318, 319, 320, 321, 460};
    const int ys[] = {-2, -1, 0, 1, 30, 99, 159, 238, 239, 240, 241, 300};
    unsigned cases = 0;
    for (unsigned frame = 0; frame < 12; ++frame) {
        uint8_t raw[8 + 160 * 256] = {0};
        unsigned width = 32 + random32() % 128, height = 16 + random32() % 144;
        int ox = (int)(random32() % 80) - 40, oy = (int)(random32() % 80) - 40;
        put16(raw, ox);
        put16(raw + 2, oy);
        put16(raw + 4, width);
        put16(raw + 6, height);
        uint8_t *end = raw + 8;
        for (unsigned y = 0; y < height; ++y) {
            uint8_t *row = end++;
            unsigned x = 0;
            while (x < width && end - row < 210) {
                unsigned skip = random32() % 9;
                if (skip > width - x) {
                    skip = width - x;
                }
                x += skip;
                unsigned n = random32() % 24;
                if (n > width - x) {
                    n = width - x;
                }
                *end++ = random32() & 63;
                *end++ = skip;
                *end++ = n;
                for (unsigned i = 0; i < n; ++i) {
                    *end++ = random32() & 255;
                }
                x += n;
                if (!skip && !n) {
                    break;
                }
            }
            *row = end - row;
        }
        temple_ground_shadow(raw, end - raw);
        for (unsigned i = 0; i < 128; ++i) {
            palette[i] = random32() & 32767;
        }
        for (unsigned sc = 0; sc < 10; ++sc) {
            for (int d = -1; d <= 1; d += 2) {
                for (unsigned xi = 0; xi < 14; ++xi) {
                    for (unsigned yi = 0; yi < 12; ++yi) {
                        int sx = scales[sc], sy = scales[(sc + frame) % 10],
                            fraction = (cases * 173) & 4095;
                        KiHitEffectVisual v = {xs[xi] * 65536 + d * ox * sx * 16 + fraction * 16,
                                               ys[yi] * 65536 - oy * sy * 16 + fraction * 16,
                                               sx,
                                               sy,
                                               d,
                                               0};
                        int left = frame % 3 == 0 ? 17 : 0, right = frame % 3 == 0 ? 301 : 320,
                            bottom = frame % 4 == 0 ? 220 : 240;
                        for (unsigned i = 0; i < 320 * 240; ++i) {
                            expected[i] = (uint16_t)(i * 91 + cases * 17);
                        }
                        memcpy(actual, expected, sizeof actual);
                        KiScaledSpriteFrame status = KI_SCALED_SPRITE_UNCHECKED;
                        assert(ki_draw_scaled_sprite_interior(actual, &v, raw, end - raw, palette,
                                                              left, right, bottom, &status));
                        ki_hit_effect_draw_rect_raw(expected, &v, raw, palette, left, right,
                                                    bottom);
                        if (memcmp(actual, expected, sizeof actual)) {
                            for (unsigned i = 0; i < 320 * 240; ++i) {
                                if (actual[i] != expected[i]) {
                                    fprintf(stderr,
                                            "case=%u frame=%u scale=%d,%d dir=%d pos=%d,%d "
                                            "pixel=%u,%u got=%04x expected=%04x\n",
                                            cases, frame, sx, sy, d, xs[xi], ys[yi], i % 320,
                                            i / 320, actual[i], expected[i]);
                                    break;
                                }
                            }
                            return 1;
                        }
                        ++cases;
                    }
                }
            }
        }
    }
    printf("PASS: %u exact framebuffer comparisons\n", cases);
    if (argc > 1) {
        original_frames(argv[1]);
    }
    return 0;
}
