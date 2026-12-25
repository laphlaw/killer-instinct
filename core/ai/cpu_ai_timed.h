/* Timed AI script opcodes: each runs once per AI call while its timer lasts,
 * holding buttons, waiting on the opponent, or choosing a new category,
 * until it finishes and the script continues. */

#ifndef KI_CPU_AI_TIMED_H
#define KI_CPU_AI_TIMED_H

#include "cpu_ai_vm.h"
#include "cpu_ai_cycles.h"
#include "cpu_ai_objects.h"

typedef struct {
    KiCpuAiVmDirectContext *vm;
    /* A0: this slot's output. The ten bytes it covers can run into the other
     * slot's output, so point into the shared 14-byte output. */
    uint8_t *output;
    uint32_t *self_field_60; /* meaning unknown: raw +60/+62; used when no callback is set. */
    uint8_t opponent_size;   /* arcade 0x8518 */
    uint8_t effective_level;
    uint8_t *selection_latch;          /* arcade 0x7B78: shared byte, written here. */
    const KiCpuAiHint *self_hint;      /* +0xD6/D7/D8; only D7 is read. */
    const uint16_t *opponent_field_28; /* meaning unknown: raw LH bits. */
    /* Each pointer is needed only when its load is reached. */
    const uint8_t *self_threat_ticks;      /* arcade +0x5F */
    const uint8_t *self_boundary_hold;     /* arcade +0xDE */
    const uint8_t *opponent_finish;        /* arcade +0x91 */
    const uint16_t *opponent_danger_ticks; /* arcade +0x92 */
    const KiCpuAiObjectsContext *objects;  /* Object scan; opcode 9 only. */
    /* Opcode 4's access to +0x60, the same callbacks as the interruption
     * step. A missing callback falls back to self_field_60. They cannot fail
     * and write the field directly. */
    uint32_t (*read_field_60)(void *context);              /* meaning unknown */
    void (*write_field_60)(void *context, uint32_t value); /* meaning unknown */
    void *field_60_context;
    KiCpuAiCycles *cycles; /* Optional cycle counting. */
} KiCpuAiTimedContext;

typedef enum {
    KI_CPU_AI_TIMED_RETURN,
    KI_CPU_AI_TIMED_RETURN_WAIT,
    KI_CPU_AI_TIMED_RETURN_QUEUED,
    KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE,
    KI_CPU_AI_TIMED_INITIAL_CONTINUE,
    KI_CPU_AI_TIMED_RESELECT,
    KI_CPU_AI_TIMED_UNSUPPORTED_OPCODE,
    KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT,
    KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM,
    KI_CPU_AI_TIMED_UNSUPPORTED_READ
} KiCpuAiTimedEvent;

typedef struct {
    KiCpuAiTimedEvent event;
    uint32_t handler_address; /* Arcade handler from the timed table, if known. */
    uint32_t source_address;  /* Arcade address where it continues or stopped. */
    uint32_t local_pc;        /* T9 to continue at; not always the stored cursor. */
    uint32_t category;        /* RESELECT: T3, before the selector runs. */
    uint32_t read_address;    /* Failed original byte address, otherwise zero. */
} KiCpuAiTimedResult;

/* 0x8800f3c8..f3fc: run timed opcode 1..39 once. Initial setup has already
 * stored the advanced cursor. INITIAL_CONTINUE stops at 0x8800f390 after
 * clearing the timer. INITIAL_LOCAL_CONTINUE (opcode 7) stops at 0x8800f394
 * without clearing the timer or storing local_pc. RETURN ends at 0x8800f3ec,
 * including when the timer runs from 1 to 0. WAIT and QUEUED come from the
 * direct-action routine (opcodes 6 and 12); neither writes output. RESELECT
 * has set the latch at 0x8800ff8c; the caller then selects a script for the
 * category and continues at local_pc at 0x8800f394, without the cursor store
 * at 0x8800f38c.
 * An UNSUPPORTED stop keeps earlier writes and draws. The caller runs the
 * entry checks, clears the output and orders the slots.
 * Recorded arcade runs cover the grounded D5 path and opcodes 4 and 5. Other
 * branches follow the arcade code but no recording checks them yet; the
 * opcode 39 test lacks some inputs. Character data is read in arcade order,
 * and a failed read stops; characters are not clamped. */
KiCpuAiTimedResult ki_cpu_ai_vm_timed(KiCpuAiTimedContext *context);

/* The CPU slot's whole +0x50 halfword, which timed opcode 5 loads with LHU at
 * 0x88010364. Checked only there, and only while counting cycles: the slot
 * must match and the low byte must equal the actor's action_mask. */
typedef struct {
    unsigned self_slot;
    const uint16_t *value;
} KiCpuAiMask50Borrow;

/* ki_cpu_ai_vm_timed, also counting opcode 5's cycles, including its table
 * entry at 0x8800f6e4 and the cursor load at 0x8800f3e0. dispatch_cursor is
 * the caller's local; it receives the cursor at 0x8800f3e0 for opcode 5, or
 * the earlier load for other opcodes, whether or not counting is active. A
 * missing or mismatched mask50 stops only the counting, at 0x88010364; the
 * opcode runs the same. Other opcodes are counted as before. */
KiCpuAiTimedResult ki_cpu_ai_vm_timed_with_mask50_cycles(KiCpuAiTimedContext *context,
                                                         const KiCpuAiMask50Borrow *mask50,
                                                         uint32_t *dispatch_cursor);

#endif
