#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const uint16_t *palette;
    uint32_t hue;
    _Alignas(16) uint16_t tlut[36];
} KiShockwaveImpact;

/* An impact can use either of two gradients at sixteen fade levels. */
enum { SHOCKWAVE_FADES = 2 * 16 };

typedef struct {
    KiShockwaveImpact fades[SHOCKWAVE_FADES];
    _Alignas(16) uint8_t shape[40 * 39];
    bool shape_ready;
} KiShockwaveImpacts;

KiShockwaveImpacts *ki_n64_shockwave_impacts(unsigned player);

/* Four 5-bit samples form one RGB texel. Alpha carries its brightness. */
static inline uint32_t glacius_texel(unsigned r, unsigned g, unsigned b) {
    unsigned peak = r > g ? r : g;
    if (b > peak) {
        peak = b;
    }
    if (!peak) {
        return 0;
    }
    return (r * 255 / peak << 24) | (g * 255 / peak << 16) | (b * 255 / peak << 8) |
           ((peak * 255 + 62) / 124);
}

static inline unsigned shockwave_tlut(uint16_t *tlut, const uint16_t *pal) {
    unsigned hue = 0;
    for (unsigned j = 0; j < 32; ++j) {
        unsigned c = pal[j];
        unsigned r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        unsigned peak = r > g ? r : g;
        if (b > peak) {
            peak = b;
        }
        if (!hue && peak) {
            hue = glacius_texel(r * 4, g * 4, b * 4) | 255;
        }
        unsigned min = r < g ? r : g;
        if (b < min) {
            min = b;
        }
        tlut[j + 1] = peak ? ((255 * min / peak) << 8) | ((255 * peak + 15) / 31) : 0;
    }
    tlut[0] = 0;
    return hue;
}
