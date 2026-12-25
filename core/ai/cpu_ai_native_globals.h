/* Arcade globals the CPU AI shares with the rest of the game, kept as fields
 * of KiGame: difficulty, danger, the selection latch and opponent size. */

#ifndef KI_CPU_AI_NATIVE_GLOBALS_H
#define KI_CPU_AI_NATIVE_GLOBALS_H

#include "cpu_ai_difficulty.h"

/* The game's copies of these arcade globals, not a packed RAM image.
 * 0x7B78 is a little-endian collision actor word whose byte 0 is the AI
 * latch; AI stores to byte 0 must keep bytes 1..3. Danger (0x623C) and size
 * (0x8518) are separate bytes. The save code visits each field by name, so
 * struct padding is never saved. */
typedef struct {
    KiCpuAiDifficultyState difficulty;
    uint8_t global_danger;      /* arcade 0x623C */
    uint8_t selection_latch[4]; /* arcade 0x7B78 */
    uint8_t opponent_size;      /* arcade 0x8518 */
} KiCpuAiNativeSharedGlobals;

#endif
