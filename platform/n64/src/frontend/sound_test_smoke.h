#pragma once

#include <libdragon.h>
#include <string.h>

enum {
    SOUND_SMOKE_WIDTH = 80,
    SOUND_SMOKE_HEIGHT = 60,
    SOUND_SMOKE_SCALE = 4,
    SOUND_SMOKE_PIXELS = SOUND_SMOKE_WIDTH * SOUND_SMOKE_HEIGHT,
    SOUND_SMOKE_NOISE = 64,
};

typedef struct {
    uint16_t lighting[SOUND_SMOKE_PIXELS], frame[SOUND_SMOKE_PIXELS];
    uint8_t noise[SOUND_SMOKE_NOISE][SOUND_SMOKE_NOISE];
    uint8_t shade[32][32];
} SoundTestSmoke;

static inline int smoke_lattice(unsigned x, unsigned y) {
    uint32_t value = x * 0x9e3779b9u + y * 0x85ebca6bu + 0x1b873593u;
    value = (value ^ (value >> 15)) * 0x2c1b3c6du;
    return (value ^ (value >> 12)) >> 24;
}

static inline int smoke_lerp(int a, int b, unsigned weight, unsigned step) {
    return (a * (int)(step - weight) + b * (int)weight) / (int)step;
}

static inline int smoke_noise(unsigned x, unsigned y, unsigned cell) {
    const unsigned mask = SOUND_SMOKE_NOISE / cell - 1;
    const unsigned u = x / cell & mask, v = y / cell & mask;
    const unsigned u1 = (u + 1) & mask, v1 = (v + 1) & mask;
    const unsigned dx = x % cell, dy = y % cell;
    return smoke_lerp(smoke_lerp(smoke_lattice(u, v), smoke_lattice(u1, v), dx, cell),
                      smoke_lerp(smoke_lattice(u, v1), smoke_lattice(u1, v1), dx, cell), dy, cell);
}

static inline void sound_test_smoke_prepare(void *scratch) {
    SoundTestSmoke *smoke = scratch;
    const uint16_t *background = scratch;

    enum { SCALE = SOUND_SMOKE_SCALE, STRIDE = SOUND_SMOKE_WIDTH * SCALE };

    /* The BGR555 backdrop is in this scratch buffer. Shrink it in place from top left
     * to keep the lighting in its source positions and release the rest of the buffer. */
    for (unsigned y = 0; y < SOUND_SMOKE_HEIGHT; ++y) {
        for (unsigned x = 0; x < SOUND_SMOKE_WIDTH; ++x) {
            const uint16_t *source = background + (y * STRIDE + x) * SCALE;
            unsigned r = 0, g = 0, b = 0;
            for (unsigned sy = 0; sy < SCALE; ++sy) {
                for (unsigned sx = 0; sx < SCALE; ++sx) {
                    const unsigned c = source[sy * STRIDE + sx];
                    r += c & 31;
                    g += c >> 5 & 31;
                    b += c >> 10 & 31;
                }
            }
            const unsigned area = SCALE * SCALE;
            smoke->lighting[y * SOUND_SMOKE_WIDTH + x] =
                (b / area) << 10 | (g / area) << 5 | r / area;
        }
    }
    /* Soften hard color edges once so the moving smoke reads as backlit haze. */
    for (unsigned y = 0; y < SOUND_SMOKE_HEIGHT; ++y) {
        for (unsigned x = 0; x < SOUND_SMOKE_WIDTH; ++x) {
            const unsigned i = y * SOUND_SMOKE_WIDTH + x;
            const unsigned neighbors[] = {
                i - (y ? SOUND_SMOKE_WIDTH : 0),
                i + (y + 1 < SOUND_SMOKE_HEIGHT ? SOUND_SMOKE_WIDTH : 0),
                i - (x != 0),
                i + (x + 1 < SOUND_SMOKE_WIDTH),
            };
            unsigned color = 0;
            for (unsigned shift = 0; shift < 15; shift += 5) {
                unsigned sum = 4 * (smoke->lighting[i] >> shift & 31);
                for (unsigned tap = 0; tap < sizeof neighbors / sizeof *neighbors; ++tap) {
                    sum += smoke->lighting[neighbors[tap]] >> shift & 31;
                }
                color |= ((sum + 4) / 8) << shift;
            }
            smoke->frame[i] = color;
        }
    }
    memcpy(smoke->lighting, smoke->frame, sizeof smoke->lighting);
    for (unsigned y = 0; y < SOUND_SMOKE_NOISE; ++y) {
        for (unsigned x = 0; x < SOUND_SMOKE_NOISE; ++x) {
            const unsigned u = x + 64 + (smoke_noise(x, y + 21, 16) - 128) / 12;
            const unsigned v = y + 64 + (smoke_noise(x + 33, y, 16) - 128) / 12;
            smoke->noise[y][x] = (5 * smoke_noise(u, v, 16) + 3 * smoke_noise(u + 29, v, 8) +
                                  2 * smoke_noise(u, v + 53, 4)) /
                                 10;
        }
    }
    for (unsigned level = 0; level < 32; ++level) {
        for (unsigned channel = 0; channel < 32; ++channel) {
            const unsigned v = (channel * (14 + 3 * level / 2) + 16) / 32;
            smoke->shade[level][channel] = v > 31 ? 31 : v;
        }
    }
}

static inline void smoke_present(uint16_t *pixels, unsigned width, unsigned height, float scale) {
    surface_t image = surface_make_linear(pixels, FMT_RGBA16, width, height);
    data_cache_hit_writeback(pixels, width * height * sizeof *pixels);
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_BAYER_NONE);
    rdpq_tex_blit(&image, 0, 0,
                  &(rdpq_blitparms_t){.scale_x = scale, .scale_y = scale, .filtering = true});
}

static inline void sound_test_smoke_draw(SoundTestSmoke *smoke, unsigned tick) {
    enum { WIDTH = SOUND_SMOKE_WIDTH, HEIGHT = SOUND_SMOKE_HEIGHT, MASK = SOUND_SMOKE_NOISE - 1 };

    const int phase = (int)(tick * 3 % (8 * SOUND_SMOKE_NOISE * HEIGHT));
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const uint8_t *broad = smoke->noise[(y + tick / 5) & MASK];
        const uint8_t *fine = smoke->noise[(y * 2 + tick / 3 + 19) & MASK];
        /* The two density fields flow against each other. Small row-dependent
         * offsets shear the billows while the color field stays in screen space. */
        const unsigned curl = smoke->noise[(y / 2 + tick / 7) & MASK][y & MASK] >> 4;
        const unsigned shear = (unsigned)((HEIGHT - 2 * (int)y) * phase / HEIGHT);
        const unsigned drift = (shear >> 3) + curl;
        const unsigned fraction = shear & 7;
        const unsigned counter = 28 + y / 2 - tick / 3;
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned u = (x + drift) & MASK;
            const unsigned v = (x + x / 2 + counter) & MASK;
            const unsigned a = broad[u] * (8 - fraction) + broad[(u + 1) & MASK] * fraction;
            const unsigned level = (a * 3 + fine[v] * 8) >> 8;
            const uint8_t *shade = smoke->shade[level];
            const unsigned color = smoke->lighting[y * WIDTH + x];
            smoke->frame[y * WIDTH + x] = shade[color & 31] << 11 | shade[color >> 5 & 31] << 6 |
                                          shade[color >> 10 & 31] << 1 | 1;
        }
    }

    smoke_present(smoke->frame, SOUND_SMOKE_WIDTH, SOUND_SMOKE_HEIGHT, SOUND_SMOKE_SCALE);
}
