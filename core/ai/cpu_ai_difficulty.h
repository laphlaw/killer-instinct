/* CPU difficulty: derives the effective level from the operator setting, the
 * progression through the CPU ladder and the result adjustment, and updates
 * the adjustment after each bout. */

#ifndef KI_CPU_AI_DIFFICULTY_H
#define KI_CPU_AI_DIFFICULTY_H

#include "cpu_ai_vm.h"

enum { KI_ARCADE_DIFFICULTY_MEDIUM = 2, KI_ARCADE_DIFFICULTY_COUNT = 5 };

typedef enum {
    KI_CPU_BREAKERS_ARCADE,
    KI_CPU_BREAKERS_REDUCED,
    KI_CPU_BREAKERS_OFF,
    KI_CPU_BREAKERS_COUNT
} KiCpuBreakerFrequency;

/* The game's difficulty values; not the arcade RAM layout. Reset clears
 * special_actor alone and keeps both bytes. Every consumer reads these
 * fields, so there is one copy. */
typedef struct {
    uint8_t effective_level; /* arcade 0xDC2C */
    uint8_t adjustment;      /* arcade 0xDC2E */
    uint32_t special_actor;  /* arcade 0x8578 */
} KiCpuAiDifficultyState;

typedef struct {
    KiCpuAiDifficultyState *state;  /* Required on entry. */
    const uint8_t *progression_low; /* arcade 0xF3E4 */
    const uint8_t *operator_low;    /* arcade 0xA168 */
    const uint8_t *cpu_p1;          /* arcade 0xF5F3 */
    const uint8_t *cpu_p2;          /* arcade 0xF5F7 */
    KiCpuAiVmReadByte read_byte;    /* Reads the arcade's level table. */
    void *read_context;
} KiCpuAiDifficultyContext;

typedef enum {
    KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED,
    KI_CPU_AI_DIFFICULTY_RESET_REQUIRED,
    KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT,
    KI_CPU_AI_DIFFICULTY_UNSUPPORTED_READ,
    KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE,
    KI_CPU_AI_DIFFICULTY_PROGRESSION_TERMINAL
} KiCpuAiDifficultyStatus;

typedef struct {
    KiCpuAiDifficultyStatus status;
    uint32_t source_address, read_address;
} KiCpuAiDifficultyResult;

/* 0x88020b2c..20b54: checks the operator difficulty word at 0x8803A168.
 * Values 0..4 stay; anything else, negatives included, becomes 2. This is
 * separate from the clamp in ki_cpu_ai_difficulty_derive, which works on the
 * low byte. Not yet called by the game. */
void ki_cpu_ai_difficulty_validate_operator(uint32_t *operator_word /* arcade 0xA168 */);

/* 0x88022e74..22eb4: moves the CPU ladder on one step. Loads the mode word
 * and clears the entry byte; only when mode is 1 does it increment the
 * progression. If the new value (signed) is below 11 it is stored and the
 * result is CONTINUE (0x88022eb8); otherwise the old value stays and the
 * result is TERMINAL (0x8802be1c). A NULL pointer stops when it is reached,
 * keeping earlier writes. Not yet called by the game. */
KiCpuAiDifficultyResult
ki_cpu_ai_difficulty_advance_progression(const uint32_t *mode_word /* arcade 0xF3AC */,
                                         uint32_t *progression_word /* arcade 0xF3E4 */,
                                         uint8_t *entry_byte /* arcade 0xF3E2 */);

/* The stage-independent part of 0x8800053c, 0x88000548..558 and
 * 0x880005ac..00690: computes the effective level and special actor. It
 * does not store the stage (0x6238), validate the setting (0x88020b2c) or run
 * the initializer at 0x8800e188, where it stops. Optional inputs are needed
 * only when read. A failed read keeps earlier stores. The level table
 * [0x8800055c,0x880005ac) is read through read_byte. */
KiCpuAiDifficultyResult ki_cpu_ai_difficulty_derive(KiCpuAiDifficultyContext *context);

/* 0x880070bc..711c, stopping before the reset at 0x88000294: adjusts the
 * difficulty after a bout. result_a1 is the arcade's A1 register value, not
 * the game's winner code or the stored word at 0x6204. Any value other than 1,
 * including a draw (0), swaps the CPU flags. The byte wraps; derive clamps it
 * later. Each call applies the adjustment again. */
KiCpuAiDifficultyResult ki_cpu_ai_difficulty_adjust_result(KiCpuAiDifficultyContext *context,
                                                           uint32_t result_a1);

/* Publish F5F3 and F5F7 from the physical fight slots before applying A1. */
KiCpuAiDifficultyResult ki_cpu_ai_difficulty_adjust_slots(KiCpuAiDifficultyState *state,
                                                          uint8_t progression, unsigned cpu_mask,
                                                          uint32_t result_a1);

#endif
