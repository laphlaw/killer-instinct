#pragma once

#include "runtime/arcade_ai.h"

/* Start or resume the shared recovered CPU for this arena's first fight tick. */
void ki_n64_arcade_cpu_begin(KiArcadeAi *cpu, KiCpuAiDifficultyState *difficulty, KiGame *game,
                             const unsigned characters[2], unsigned arena, bool attract,
                             unsigned progression, uint8_t setting, uint32_t session_seed,
                             uint8_t speed_ports);
