/* The CPU's ordinary policy step: chooses an attack category and cooldown
 * from the fighters' state, distance and RNG, then accepts it by asking the
 * selector for a script. */

#ifndef KI_CPU_AI_POLICY_H
#define KI_CPU_AI_POLICY_H

#include "cpu_ai_selector.h"

/* A data reader that also receives the arcade PC of the read, so it can
 * answer reads of game state as well as data. False stops the policy.
 * Only the _with_source_read variant uses it. */
typedef bool (*KiCpuAiPolicyReadByte)(void *context, uint32_t source, uint32_t address,
                                      uint8_t *value);

typedef struct {
    KiCpuAiVmRecord *record;
    KiCpuAiVmActor *self;
    const KiCpuAiVmActor *opponent;
    const KiCpuAiVmGlobals *globals; /* Distance is reread where the arcade rereads it. */
    uint8_t hint_delay;              /* arcade +0xD7: copy of the actor's hint delay. */
    KiCpuAiVmReadByte read_byte;
    void *read_context;
    KiCpuAiRandom random;
    void *random_context;
    KiCpuAiCycles *cycles; /* Optional cycle counting. */
    KiCpuAiRandomChecked random_checked;
} KiCpuAiPolicyContext;

typedef enum {
    KI_CPU_AI_POLICY_CATEGORY_READY,
    KI_CPU_AI_POLICY_ACCEPTED,
    KI_CPU_AI_POLICY_UNSUPPORTED_READ,
    KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM,
    KI_CPU_AI_POLICY_UNSUPPORTED_STATE,
    KI_CPU_AI_POLICY_UNSUPPORTED_COUNT
} KiCpuAiPolicyStatus;

typedef struct {
    KiCpuAiPolicyStatus status;
    uint32_t category, cooldown; /* Whole T3/T4 words at the stop. */
    uint32_t script_address;     /* Set only when ACCEPTED; not read here. */
    uint32_t source_address, read_address;
} KiCpuAiPolicyResult;

/* 0x8800f238..f37c: the ordinary policy. local_pc is the incoming T9, which
 * can differ from the stored cursor after an immediate instruction. Clears
 * record +0x1A and +0xD8, then reads script and table bytes, actor fields and
 * distance in arcade order, including the read at 0x8800f368 whose result
 * does not matter. Stops at 0x8800f380, before acceptance. A missing read or
 * draw stops; earlier writes and draws remain. The caller handles
 * eligibility, interrupts, the hint countdown and dispatch. */
KiCpuAiPolicyResult ki_cpu_ai_policy_category(KiCpuAiPolicyContext *context, uint32_t local_pc);

/* The same policy, reading bytes through source_read instead of the context
 * reader. NULL behaves like ki_cpu_ai_policy_category. */
KiCpuAiPolicyResult ki_cpu_ai_policy_category_with_source_read(KiCpuAiPolicyContext *,
                                                               uint32_t local_pc,
                                                               KiCpuAiPolicyReadByte, void *);

/* 0x8800f380..f38c: accept a category, stopping at 0x8800f390 before the next
 * opcode read. Stores the low byte of cooldown to self +0xD8, runs the
 * selector with the category and self's character, and stores the chosen
 * script to the record cursor. It does not clear record +0x1A, because the
 * interrupt path reaches here without passing 0x8800f238. The selector
 * context is copied, not changed. On failure +0xD8 and the selector's earlier
 * writes and draws remain, and no script is stored. */
KiCpuAiPolicyResult ki_cpu_ai_policy_accept(KiCpuAiSelectorContext *selector, KiCpuAiVmActor *self,
                                            uint32_t category, uint32_t cooldown);

#endif
