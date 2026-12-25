#pragma once

/* Replaces core/game/game_policy.h. */
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_fall_tick.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_layers.h"
#include "platform/n64/src/diagnostics/crash_context.h"

extern bool ki_castle_rooftop_rdp, ki_castle_rooftop_fast;
extern bool ki_desert_rooftop_compact_geometry;
extern bool ki_desert_rooftop_original_walls;
extern bool ki_desert_rooftop_rdp;

#define KI_COMPACT_CASTLE_ROOFTOP (ki_castle_rooftop_rdp && ki_castle_rooftop_fast)
#define KI_COMPACT_DESERT_ROOFTOP                                                                  \
    (ki_desert_rooftop_rdp && ki_desert_rooftop_compact_geometry &&                                \
     !ki_desert_rooftop_original_walls)
#define KI_COMPACT_CHICAGO_ROOFTOP                                                                 \
    (ki_chicago_rooftop_rdp_fast && !ki_chicago_rooftop_layer(KI_CHICAGO_ROOFTOP_MONITOR))
#define KI_COMPACT_CHICAGO_FALL 1
#define KI_PROJECT_CHICAGO_FALL ki_chicago_rooftop_fall_project_tick

/* A macro, so that the tick keeps the stack layout it has with this code in place. */
#define KI_GAME_CRASH_TICK(g, s, in, raw14)                                                        \
    KiN64CrashTick crash_tick = {                                                                  \
        .tick = (s)->tick, .stage = (s)->stage, .hit_serial = (g)->combat.hit_event.serial};       \
    for (unsigned p = 0; p < 2; ++p) {                                                             \
        crash_tick.actions[p] = (g)->combat.players[p].action;                                     \
        if (raw14) {                                                                               \
            const uint8_t *pad = (raw14) + p * 4;                                                  \
            crash_tick.input[p] = (uint32_t)pad[0] | (uint32_t)pad[1] << 8 |                       \
                                  (uint32_t)pad[2] << 16 | (uint32_t)pad[3] << 24;                 \
        } else {                                                                                   \
            const KiInput *pad = &(in)[p];                                                         \
            const unsigned held = (pad->direction < 0   ? 256                                      \
                                   : pad->direction > 0 ? 512                                      \
                                                        : 0) |                                     \
                                  (pad->up ? 64 : 0) | (pad->down ? 128 : 0) | pad->attacks;       \
            crash_tick.input[p] =                                                                  \
                held | ((pad->pressed_attacks | (pad->pressed_up ? 64 : 0)) << 16);                \
        }                                                                                          \
    }                                                                                              \
    ki_n64_crash_tick(&crash_tick)
