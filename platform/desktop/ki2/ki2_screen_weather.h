#pragma once
#include "ki2_scenery_particles.h"

enum {
    KI2_SCREEN_WEATHER_POINTS = 200,
    KI2_SCREEN_WEATHER_PIXELS = 320 * 240,
    KI2_SCREEN_WEATHER_GUARD = 640
};

/* Original887f9f38 point records; the third word is retained, not repurposed. */
typedef struct {
    uint32_t point[KI2_SCREEN_WEATHER_POINTS][3];
    uint8_t intensity;
} Ki2ScreenWeather;

/* Original0f450: final rain/snow screen OR pass, excluding the separate
 * Jungle2d58 ground-particle emitter. BGR555 pixels are linear (right wrapping
 * is intentional). A viewport-only output explicitly crops guard writes; the
 * original-call verifier includes both following guard rows. */
int ki2_screen_weather_step(Ki2ScreenWeather *, uint16_t *pixels, size_t pixel_count, unsigned slot,
                            uint16_t clock, int32_t camera_step, unsigned intro, Ki2SceneryRandom,
                            void *);
/* Draw the already advanced point state without consuming RNG or a tick. */
int ki2_screen_weather_draw(const Ki2ScreenWeather *, uint16_t *, size_t, unsigned slot,
                            uint16_t clock, unsigned intro);

/* Tick-owned advancement, independent of render frequency. */
int ki2_screen_weather_advance(Ki2ScreenWeather *, unsigned slot, uint16_t clock,
                               int32_t camera_step, unsigned intro, Ki2SceneryRandom, void *);
