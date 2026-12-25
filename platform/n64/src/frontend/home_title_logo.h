#pragma once
#include "core/effects/hit_effects_render.h"
#include "title_storm.h"
#include <stdbool.h>
#include <stdint.h>

/* Original home title wordmark extension. Each packed span stores X, run
 * length, and two-bit coverage. The per-row BGR555 ramp follows the chrome
 * colors of the retained title still. flash, if not NULL (RGBA only), is the
 * storm's lightning, caught by the chrome as by the rest of the logo. */
static inline void ki_n64_home_title_logo(uint16_t *pixels, bool rgba,
                                          const TitleStormFlash *flash) {
    static const uint8_t row_start[] = {
        0,  0,  0,  0,  5,  9,  15,  20,  27,  35,  41,  49,  57,
        63, 72, 76, 83, 90, 98, 107, 112, 117, 123, 129, 129,
    };
    static const uint16_t chrome[] = {
        0x7b59, 0x7fdd, 0x7ffe, 0x7f9b, 0x6ef6, 0x6672, 0x5e50, 0x55cd,
        0x496a, 0x55cc, 0x6a92, 0x7b37, 0x7fde, 0x7fbc, 0x7f79, 0x76f5,
        0x72b3, 0x6a50, 0x622f, 0x6a71, 0x72d4, 0x7f59, 0x7fbc, 0x7316,
    };
    static const uint16_t spans[] = {
        0x1047, 0x3448, 0x1061, 0x31e2, 0x2069, 0x3447, 0x2058, 0x31e1, 0x2068, 0x2046, 0x3447,
        0x1058, 0x2060, 0x31a1, 0x2067, 0x1045, 0x3486, 0x1058, 0x105f, 0x31e0, 0x3185, 0x204b,
        0x31df, 0x1066, 0x106b, 0x316c, 0x2071, 0x2044, 0x3185, 0x205e, 0x319f, 0x1065, 0x206b,
        0x316c, 0x2071, 0x3184, 0x104a, 0x105d, 0x319e, 0x1064, 0x31ab, 0x1043, 0x3144, 0x2049,
        0x319d, 0x1063, 0x106a, 0x316b, 0x2070, 0x2043, 0x3484, 0x1056, 0x205c, 0x315d, 0x1062,
        0x31aa, 0x1070, 0x3503, 0x315c, 0x2061, 0x1069, 0x316a, 0x206f, 0x1042, 0x3503, 0x2057,
        0x105b, 0x311c, 0x2060, 0x2069, 0x316a, 0x106f, 0x1042, 0x3543, 0x205b, 0x35dc, 0x2042,
        0x3143, 0x1051, 0x3152, 0x2057, 0x35db, 0x2072, 0x3142, 0x2047, 0x3152, 0x1057, 0x105a,
        0x35db, 0x1072, 0x1041, 0x3142, 0x1047, 0x1051, 0x3152, 0x205a, 0x35db, 0x1072, 0x2041,
        0x3142, 0x1047, 0x2051, 0x3112, 0x2056, 0x1066, 0x31a7, 0x106d, 0x3541, 0x1056, 0x2066,
        0x3167, 0x206c, 0x2041, 0x34c2, 0x2055, 0x31a6, 0x106c, 0x2042, 0x3443, 0x1054, 0x1065,
        0x3166, 0x206b, 0x2043, 0x3384, 0x2052, 0x2065, 0x3166, 0x106b,
    };

    enum { WIDTH = 320, X = 251, Y = 124, ROWS = 24 };

    const unsigned first_shift = rgba ? 1 : 0;

    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned y = 0; y < ROWS; ++y) {
            unsigned color = pass ? chrome[y] : 0x1c63;
            if (rgba) {
                color = ki_fx_bgr_to_rgba(color);
                if (pass && flash) {
                    color = title_storm_flash(flash, (uint16_t)color);
                }
            }
            uint16_t *row = pixels + (Y + y + (pass ? 0 : 2)) * WIDTH + X - !pass;
            for (unsigned i = row_start[y]; i < row_start[y + 1]; ++i) {
                unsigned span = spans[i], alpha = span >> 12;
                unsigned x = span & 63, end = x + ((span >> 6) & 63);
                for (; x < end; ++x) {
                    if (alpha == 3) {
                        row[x] = (uint16_t)color;
                    } else {
                        unsigned blended = rgba;
                        for (unsigned shift = first_shift; shift <= first_shift + 10; shift += 5) {
                            unsigned from = (row[x] >> shift) & 31;
                            unsigned to = (color >> shift) & 31;
                            blended |= ((from * (3 - alpha) + to * alpha + 1) / 3) << shift;
                        }
                        row[x] = (uint16_t)blended;
                    }
                }
            }
        }
    }
}
