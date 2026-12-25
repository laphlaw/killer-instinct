/* One complete AI call for one CPU slot: entry, interruption checks, then
 * policy, acceptance, selection, and the initial and timed script opcodes,
 * in arcade order, until the call returns or stops. */

#ifndef KI_CPU_AI_ENGINE_H
#define KI_CPU_AI_ENGINE_H

#include "cpu_ai_entry.h"
#include "cpu_ai_initial.h"
#include "cpu_ai_interrupt.h"
#include "cpu_ai_policy.h"
#include "cpu_ai_timed.h"

typedef struct {
    KiCpuAiEntryContext *entry;
    KiCpuAiInterruptContext *interrupt;
    KiCpuAiVmDirectContext *vm;
    KiCpuAiInitialReadActorByte read_actor_byte;
    void *actor_read_context;
    const uint16_t *opponent_field_28;     /* meaning unknown */
    const uint16_t *opponent_danger_ticks; /* arcade +0x92 */
    const uint8_t *self_boundary_hold;     /* arcade +0xDE */
    const KiCpuAiObjectsContext *objects;  /* Shared by every step that scans. */
    KiCpuAiCycles *cycles;                 /* Optional cycle counting. */
} KiCpuAiEngineContext;

typedef enum {
    KI_CPU_AI_ENGINE_ENTRY,
    KI_CPU_AI_ENGINE_INTERRUPT,
    KI_CPU_AI_ENGINE_POLICY,
    KI_CPU_AI_ENGINE_ACCEPT,
    KI_CPU_AI_ENGINE_INITIAL,
    KI_CPU_AI_ENGINE_TIMED,
    KI_CPU_AI_ENGINE_SELECTOR
} KiCpuAiEngineStage;

typedef enum {
    KI_CPU_AI_ENGINE_RETURN,
    KI_CPU_AI_ENGINE_RETURN_WAIT,
    KI_CPU_AI_ENGINE_RETURN_QUEUED,
    KI_CPU_AI_ENGINE_UNSUPPORTED
} KiCpuAiEngineEvent;

typedef struct {
    KiCpuAiEngineEvent event;
    KiCpuAiEngineStage stage;
    uint32_t stage_status; /* That stage's own status or event value. */
    uint32_t source_address, read_address;
    uint32_t local_pc; /* Script cursor in T9 at the last step, for diagnostics. */
} KiCpuAiEngineResult;

/* One AI call for one enabled slot: entry once, interruption once, then
 * policy, acceptance, selection, initial and timed steps in arcade order.
 * Entry, interrupt and VM contexts must share the same state, output, slot,
 * actors, record, reader and RNG; this is asserted.
 * interrupt.self_hint holds +0xD6/D7/D8. The VM actor's +0xD8 is a copy that
 * the engine syncs back, even when a step stops partway. The initial and
 * timed steps need interrupt_globals with its opponent size pointer; other
 * views and readers are needed only by steps that use them. The objects
 * context is checked against the record and slot when a step first uses it.
 * Entry updates +0xD4 before the interruption checks. 0x8800f390 reloads the
 * stored cursor, 0x8800f394 keeps the local one, and timed dispatch reloads
 * the stored cursor at 0x8800f3e0.
 * An UNSUPPORTED result ends the call; earlier writes remain. Scripts run with
 * no step limit, so the reader must reject addresses it has no data for. The
 * caller runs slot 0 then slot 1, and runs the actors afterward. */
KiCpuAiEngineResult ki_cpu_ai_engine_call(KiCpuAiEngineContext *context);

/* The same call, with the policy step reading through the given reader. Other
 * steps keep the context reader. NULL behaves like ki_cpu_ai_engine_call. */
KiCpuAiEngineResult ki_cpu_ai_engine_call_with_policy_read(KiCpuAiEngineContext *,
                                                           KiCpuAiPolicyReadByte, void *);

/* The same call, counting cycles through entry, history and interruption in
 * the context's window, which the caller opens and closes. In the first
 * tested case the first RNG draw (0x88005bdc) comes after 184 instructions;
 * the caller can close the window there. In the second the window goes
 * INCOMPLETE at 0x8800f3dc, before timed opcode 5. The AI's decisions are
 * the same whether or not counting completes. */
KiCpuAiEngineResult ki_cpu_ai_engine_call_with_entry_cycles(KiCpuAiEngineContext *context);

/* As above, and also counts timed opcode 5 and initial opcode 0. Opcode 5
 * reads the whole +0x50 halfword, which mask50 supplies for the CPU slot.
 * If it is missing or disagrees with the actor's low byte, only counting
 * stops, at 0x88010364; the AI runs on unchanged. */
KiCpuAiEngineResult ki_cpu_ai_engine_call_with_mask50_cycles(KiCpuAiEngineContext *context,
                                                             const KiCpuAiMask50Borrow *mask50);

#endif
