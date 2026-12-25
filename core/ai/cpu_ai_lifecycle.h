/* Global reset of the shared CPU AI state. */

#ifndef KI_CPU_AI_LIFECYCLE_H
#define KI_CPU_AI_LIFECYCLE_H

#include "cpu_ai_entry.h"

/* The part of the arcade's global reset (0x88000294..0x880002dc) that covers
 * the AI state [0x88089cc8,0x8808a608), 2368 bytes. Call it once, where the
 * arcade resets, with the AI and actors stopped; it is not a per-slot,
 * per-frame or per-bout step. It zeroes every record, history, reserved,
 * selector and hint-table byte. Everything else is outside this function:
 * actor fields (including +0xD4/D6/D7/D8), the 14-byte output, the clock at
 * 0x8808726c, size, latch and other globals, the RNG at 0x88087268, the level
 * at 0xDC2C and the adjustment at 0xDC2E. This is not the complete arcade
 * reset.
 * Bout setup fills the hint tables afterward with ki_cpu_ai_hints_initialize. */
void ki_cpu_ai_state_reset_projection(KiCpuAiState *state);

#endif
