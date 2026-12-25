/* The CPU's strategy selector. Given an attack category it picks a script
 * from that category's list, weighting choices by shared scores that rise
 * and fall with how the chosen scripts worked out. Also the per-call
 * maintenance that ages those scores. */

#ifndef KI_CPU_AI_SELECTOR_H
#define KI_CPU_AI_SELECTOR_H

#include "cpu_ai_vm.h"
#include "cpu_ai_cycles.h"

/* The shared selector state at [0x88089f18,0x8808a588): 816 score and packed
 * byte pairs, reserved bytes, the feedback pointer and window, and the age.
 * Both players share it. Routines read it at several widths, so it is bytes. */
typedef struct {
    uint8_t bytes[0x670];
} KiCpuAiSelectorState;

typedef struct {
    KiCpuAiVmRecord *record;
    KiCpuAiSelectorState *shared;
    uint32_t category; /* Whole T3 word; its SH store also covers record byte +19. */
    uint8_t original_character;
    KiCpuAiVmReadByte read_byte;
    void *read_context;
    KiCpuAiRandom random;
    void *random_context;
    KiCpuAiCycles *cycles; /* Optional cycle counting. */
    KiCpuAiRandomChecked random_checked;
} KiCpuAiSelectorContext;

typedef enum {
    KI_CPU_AI_SELECTOR_OK,
    KI_CPU_AI_SELECTOR_UNSUPPORTED_READ,
    KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM,
    KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE,
    KI_CPU_AI_SELECTOR_UNSUPPORTED_COUNT
} KiCpuAiSelectorStatus;

typedef struct {
    KiCpuAiSelectorStatus status;
    uint32_t script_address; /* Successful selection only; not dereferenced. */
    uint32_t source_address; /* Arcade address where it stopped, otherwise zero. */
    uint32_t read_address;   /* Failed original byte address, otherwise zero. */
} KiCpuAiSelectorResult;

/* 0x8800f400..f634: pick a script for a category. The caller stores the
 * cursor (0x8800f38c), and before that stores the low byte of the policy
 * cooldown to +0xD8 (0x8800f380); the script itself is not checked here. A missing read, draw or
 * state byte stops the selection, and writes and draws made before it remain. A list count of zero
 * stops with UNSUPPORTED_COUNT, because the arcade's modulo by zero is not modelled. Category,
 * count and target are not clamped. */
KiCpuAiSelectorResult ki_cpu_ai_select(KiCpuAiSelectorContext *context);

/* 0x8800ec84..ed60: runs once per eligible AI call, before history and
 * selection. Ages the scores first, then applies each fighter's +0x2C flags
 * as feedback on the last chosen script. No RNG. */
KiCpuAiSelectorResult ki_cpu_ai_selector_maintain(KiCpuAiSelectorState *shared,
                                                  uint8_t self_flags /* arcade +0x2C */,
                                                  uint8_t opponent_flags /* arcade +0x2C */);

/* The same maintenance, also counting cycles for 0x8800ec84..ed64. The caller
 * opens and closes the window. If the feedback target falls outside the
 * selector state, the age and window writes stay and the window is marked
 * INCOMPLETE at 0x8800ed30. */
KiCpuAiSelectorResult ki_cpu_ai_selector_maintain_with_cycles(
    KiCpuAiSelectorState *shared, uint8_t self_flags /* arcade +0x2C */,
    uint8_t opponent_flags /* arcade +0x2C */, KiCpuAiCycles *cycles);

#endif
