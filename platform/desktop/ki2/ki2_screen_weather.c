#include "ki2_screen_weather.h"
#include "ki2_stages.h"
#include <string.h>

static int32_t signed_word(uint32_t value) {
    int32_t n;
    memcpy(&n, &value, 4);
    return n;
}

static void blend(uint16_t *pixels, size_t count, size_t index, uint16_t mask) {
    if (index < count) {
        pixels[index] |= mask;
    }
}

int ki2_screen_weather_step(Ki2ScreenWeather *s, uint16_t *pixels, size_t pixels_count,
                            unsigned slot, uint16_t clock, int32_t camera_step, unsigned intro,
                            Ki2SceneryRandom random, void *context) {
    if (!s || !pixels || pixels_count < KI2_SCREEN_WEATHER_PIXELS) {
        return 0;
    }
    if (!ki2_screen_weather_advance(s, slot, clock, camera_step, intro, random, context)) {
        return 0;
    }
    return ki2_screen_weather_draw(s, pixels, pixels_count, slot, clock, intro);
}

int ki2_screen_weather_advance(Ki2ScreenWeather *s, unsigned slot, uint16_t clock,
                               int32_t camera_step, unsigned intro, Ki2SceneryRandom random,
                               void *context) {
    if (!s) {
        return 0;
    }
    if (intro ||
        (slot != KI2_STAGE_JUNGLE && slot != KI2_STAGE_SPACESHIP && slot != KI2_STAGE_SHIP)) {
        return 1;
    }
    unsigned phase = (uint16_t)(clock - 120) & 2047;
    if (phase >= 1024) {
        return 1;
    }
    unsigned count = (phase < 512 ? phase : (phase ^ 1023)) + 1;
    if (count > 200) {
        count = 200;
    }
    s->intensity = (uint8_t)count;
    unsigned snow = slot == KI2_STAGE_SPACESHIP, mask = snow ? 255 : 511, bias = snow ? 256 : 168,
             stride = snow          ? 192
                      : count < 200 ? 448
                                    : 576;
    if (snow) {
        count = (count >> 1) + 1;
    }
    int32_t drift = signed_word((uint32_t)camera_step * 160) >> 8;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t position = s->point[i][0];
        if (position) {
            position += s->point[i][1] - (uint32_t)drift;
        }
        if (!s->point[i][0] || (position >> 24) >= 235) {
            if (!random) {
                return 0;
            }
            uint32_t r = random(context), speed = (r & mask) + stride;
            s->point[i][1] = (speed << 17) + speed - bias;
            position = ((r >> 8) & 255) << 8;
        }
        s->point[i][0] = position;
    }
    return 1;
}

int ki2_screen_weather_draw(const Ki2ScreenWeather *s, uint16_t *pixels, size_t pixels_count,
                            unsigned slot, uint16_t clock, unsigned intro) {
    if (!s || !pixels || pixels_count < KI2_SCREEN_WEATHER_PIXELS) {
        return 0;
    }
    if (intro ||
        (slot != KI2_STAGE_JUNGLE && slot != KI2_STAGE_SPACESHIP && slot != KI2_STAGE_SHIP)) {
        return 1;
    }
    unsigned phase = (uint16_t)(clock - 120) & 2047;
    if (phase >= 1024) {
        return 1;
    }
    unsigned count = (phase < 512 ? phase : (phase ^ 1023)) + 1;
    if (count > 200) {
        count = 200;
    }
    unsigned snow = slot == KI2_STAGE_SPACESHIP;
    if (snow) {
        count = (count >> 1) + 1;
    }
    for (unsigned i = 0; i < count; ++i) {
        uint32_t position = s->point[i][0];
        size_t index = (position >> 24) * 320 + 96 + ((position >> 7) & 511);
        if (snow) {
            static const uint16_t pattern[4][4] = {{0, 0x2108, 0x2108, 0},
                                                   {0x2108, 0x6318, 0x6318, 0x2108},
                                                   {0x2108, 0x6318, 0x6318, 0x2108},
                                                   {0, 0x2108, 0x2108, 0}};
            for (unsigned y = 0; y < 4; ++y) {
                for (unsigned x = 0; x < 4; ++x) {
                    blend(pixels, pixels_count, index + y * 320 + x, pattern[y][x]);
                }
            }
        } else {
            static const unsigned offset[5] = {0, 642, 1284, 1605, 1926};
            static const uint16_t color[5] = {0x18c6, 0x2108, 0x294a, 0x2d6b, 0x39ce};
            for (unsigned j = 0; j < 5; ++j) {
                blend(pixels, pixels_count, index + offset[j], color[j]);
            }
        }
    }
    return 1;
}
