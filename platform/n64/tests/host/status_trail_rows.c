#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned surface_bgr;
#define KI_FX_BGR_SURFACE surface_bgr
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/render/effects/status_trail_rows.h"

int main(void) {
    /* Four rows with a gap, an empty row, adjacent colors and a long run. */
    static const uint8_t pose[] = {0,    0, 0, 0, 12, 0,    4,    0, 7, 1, 0x12, 0, 2,
                                   0x2b, 0, 1, 5, 0,  0x3e, 0x4c, 0, 4, 2, 0x67, 0};
    static _Alignas(8) uint16_t before[320 * 240], expected[320 * 240], actual[320 * 240];
    const int scales[] = {1, 2049, 4095, 4096, 4097, 6991, 8192, 16384};
    const int xs[] = {-12, -3, 1, 2, 3, 4, 315, 319, 320};
    const int ys[] = {-1, 0, 2, 124, 239, 242};
    uint16_t palette[32];
    for (unsigned i = 0; i < 32; ++i) {
        palette[i] = (uint16_t)(i * 7373);
    }
    for (unsigned i = 0; i < sizeof before / sizeof *before; ++i) {
        before[i] = (uint16_t)(i * 73);
    }

    unsigned cases = 0;
    for (unsigned sx = 0; sx < sizeof scales / sizeof *scales - 1; ++sx) {
        for (unsigned sy = 0; sy < sizeof scales / sizeof *scales; ++sy) {
            for (unsigned i = 0; i < sizeof xs / sizeof *xs; ++i) {
                for (unsigned j = 0; j < sizeof ys / sizeof *ys; ++j) {
                    const KiHitEffectVisual v = {
                        xs[i] * 65536 + 28672, ys[j] * 65536 + 49408, scales[sx], scales[sy], 1, 1};
                    memcpy(expected, before, sizeof before);
                    memcpy(actual, before, sizeof before);
                    ki_hit_effect_draw_raw(expected, &v, pose, palette);
                    assert(draw_trail_rows(actual, &v, pose, palette));
                    assert(!memcmp(expected, actual, sizeof actual));
                    ++cases;
                }
            }
        }
    }

    KiHitEffectVisual v = {.scale_x = 4096, .scale_y = 4096, .facing = -1, .additive = 1};
    assert(!draw_trail_rows(actual, &v, pose, palette));
    v.facing = 1;
    assert(!draw_trail_rows(actual + 1, &v, pose, palette));
    surface_bgr = 1;
    assert(!draw_trail_rows(actual, &v, pose, palette));
    printf("PASS %u scaled status trail comparisons\n", cases);
}
