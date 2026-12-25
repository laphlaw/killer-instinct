#pragma once
#include "core/game/game.h"

/* Device-independent record packing; both frontends consume the same KiGame API.
 * Pending up/attack edges are drained once by main before this call. */
static inline KiTickInput ki_n64_tick_record(const KiGame *game, const KiInput input[2]) {
    KiTickInput record = {.tick = game->simulation.tick};
    for (unsigned p = 0; p < 2; ++p) {
        record.held[p] = (input[p].direction < 0   ? 1
                          : input[p].direction > 0 ? 2
                                                   : 0) |
                         (input[p].up ? 4 : 0) | (input[p].down ? 8 : 0) |
                         ((unsigned)input[p].attacks << 4);
        record.pressed[p] =
            (input[p].pressed_up ? 4 : 0) | ((unsigned)input[p].pressed_attacks << 4);
    }
    return record;
}
