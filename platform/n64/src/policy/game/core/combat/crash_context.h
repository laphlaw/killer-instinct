#pragma once

/* Replaces core/combat/crash_context.h. */
#include "platform/n64/src/diagnostics/crash_context.h"

#define KI_CRASH_CINEMATIC(simulation, player_, fighter, action_, script_, opcode_, target, index, \
                           operand_y_)                                                             \
    ki_n64_crash_vm((KiN64CrashVm){                                                                \
        .tick = (simulation)->tick,                                                                \
        .stage = (simulation)->stage,                                                              \
        .player = (player_),                                                                       \
        .character = (fighter)->character,                                                         \
        .action = (action_),                                                                       \
        .script = (script_),                                                                       \
        .opcode = (opcode_),                                                                       \
        .target_player = (target),                                                                 \
        .target_character = (simulation)->fighters[target].character,                              \
        .cinematic_index = (index),                                                                \
        .operand_y = (operand_y_),                                                                 \
    })
