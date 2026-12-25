#include "ki2_scenery_weather.h"
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int half(const uint8_t *p) {
    unsigned u = p[0] | (unsigned)p[1] << 8;
    return u < 32768 ? (int)u : (int)u - 65536;
}

static unsigned uhalf(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static void put(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (i * 8));
    }
}

static void phalf(uint8_t *p, int n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)((unsigned)n >> 8);
}

int ki2_scenery_weather_asset_open(Ki2SceneryWeatherAsset *out, const uint8_t *b, size_t n) {
    if (!out || !b || n < 32 || memcmp(b, "K2SW", 4)) {
        return 0;
    }
    unsigned templates = word(b + 4) == 1 ? 64 : word(b + 4) == 2 ? 96 : 0;
    if (!templates || n != 8488 + templates || word(b + 8) != n || word(b + 12) != templates ||
        word(b + 16) != 4 || word(b + 20) != 0x88097f9c || word(b + 24) != 8452 || word(b + 28)) {
        return 0;
    }
    *out = (Ki2SceneryWeatherAsset){
        b + 32, b + 32 + templates, {b + 36 + templates, 8452, 0x88097f9c, {0}}, templates};
    return 1;
}

int ki2_scenery_weather_emit(Ki2SceneryProps *s, const Ki2SceneryPropAsset *a,
                             const Ki2SceneryWeatherAsset *w, unsigned parent, uint32_t frame,
                             unsigned intro, uint32_t rate, Ki2SceneryRandom random,
                             void *context) {
    if (!s || !a || !w || parent < 2 || parent >= 40 || !random) {
        return 0;
    }
    uint8_t *p = s->actor[parent];
    unsigned offset = p[0x5b];
    if (offset % 32 || offset >= w->template_bytes) {
        return 0;
    }
    const uint8_t *t = w->templates + offset;
    int mask = half(t + 18);
    if (mask < 0) {
        if (intro) {
            return 1;
        }
        if (mask & 0x4000) {
            if (!(random(context) & 127)) {
                phalf(p + 0x38, (int)(random(context) & 127) + 24);
            }
            unsigned burst = uhalf(p + 0x38);
            if (!burst) {
                return 1;
            }
            phalf(p + 0x38, (int)burst - 1);
        }
    }
    if (frame & (unsigned)(mask & 1023)) {
        return 1;
    }
    uint8_t scratch[KI2_SCENERY_ACTOR_BYTES];
    uint8_t *n = ki2_scenery_birth_record(s, scratch);
    memset(n, 0, 256);
    n[0] = t[0];
    memcpy(n + 4, p + 4, 12);
    int speed = (int)(random(context) & 255);
    if (t[24]) {
        speed *= 2;
    }
    speed += half(t + 2) - 128;
    int heading = 80;
    if (speed < 0) {
        speed = -speed;
        heading = -80;
    }
    phalf(n + 0x7c, heading);
    phalf(n + 0x84, speed);
    n[0x55] = 16;
    phalf(n + 0x58, uhalf(t + 4));
    phalf(n + 0x5a, uhalf(t + 6));
    n[0x24] = 2;
    phalf(n + 0x3c, -10);
    put(n + 16, 160);
    unsigned selector = uhalf(t + 8);
    if (selector >= 4) {
        return 0;
    }
    unsigned sequence = w->sequences[selector];
    put(n + 0x40, 0xc800c8);
    put(n + 0x4c, 0xc800c8);
    if (!ki2_scenery_prop_sequence_init(n, a, sequence)) {
        return 0;
    }
    phalf(n + 0x94, half(t + 10));
    phalf(n + 0x3c, half(t + 14));
    put(n + 16, (uint32_t)half(t + 12));
    phalf(n + 0xa0, t[26]);
    phalf(n + 0x3a, uhalf(t + 20));
    n[0x8e] = 12;
    phalf(n + 0x38, half(t + 16));
    (void)rate; /* Original133e4 supplies constant c800c8, not globalEA28. */
    return 1;
}
