#pragma once

#include <stdint.h>

typedef struct {
    uint32_t tick, stage, player, character, action, script, opcode;
    uint32_t target_player, target_character, cinematic_index, operand_y;
} KiN64CrashVm;

typedef struct {
    uint32_t tick, stage, input[2], actions[2], hit_serial;
} KiN64CrashTick;

void ki_n64_crash_vm(KiN64CrashVm vm);
void ki_n64_crash_tick(const KiN64CrashTick *tick);
