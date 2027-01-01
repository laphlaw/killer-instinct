#pragma once
#include "runtime/ai_clock/idle.h"

/* 1882C projected panoramas. The first record may clear rows above
 * the texture. A solid fill (18BB8) is independent of the textured
 * rows and overlaps the Desert panorama by up to eight rows. */
static inline unsigned roof_sky_cycles(const KiGame *game) {
    unsigned stage = game->simulation.stage;
    const KiProjectedScreen6 *a = &game->projected_scene6.screen;
    const KiProjectedScreen7 *b = &game->projected_scene7.screen;
    const KiProjectedScreen8 *c = &game->projected_scene8.screen;
    int shift = stage == 6 ? a->vertical_shift : stage == 7 ? b->vertical_shift : c->vertical_shift;
    int first = shift + (stage == 6 ? 0 : stage == 7 ? -15 : 8);
    int solid = shift + (stage == 6 ? 204 : stage == 7 ? 301 : 240);
    int bottom = solid + 8 * (stage == 8);
    int clear = first > 0 ? first : 0;
    int limit = bottom > 240 ? 240 : bottom;
    int rows = limit - clear;
    int fill = solid < 240 ? 240 - solid : 0;
    int pan = stage == 6 ? a->pan[1] : stage == 7 ? b->pan[1] : c->pan;
    int last_rows = stage == 8 ? rows : limit - shift - (stage == 6 ? 100 : 59);
    /* 18CB4 skips the first Chicago texture when wholly above the
     * screen. The second texture may itself need top clipping. */
    int clipped = 0;
    if (stage == 7 && shift <= -59) {
        clipped = -43 + 14 * (shift < -59);
        last_rows = limit;
    }
    /* Only the final texture can cross the
     * right edge. 18DE0 splits each row into two four-pixel loops
     * instead of the unrolled sixteen-pixel copy at 18D78. */
    unsigned split = pan > 644 ? 13 + 242 * last_rows : 0;
    unsigned setup = (stage == 8 ? 210 : 320) + 20 * (first > 0) + 12 * (first < 0) +
                     (bottom > 240) + 7 * (fill > 0);
    return setup + clipped - 2 * (stage == 8 && bottom == 240) + 320 * clear + 324 * (rows + fill) +
           split;
}
