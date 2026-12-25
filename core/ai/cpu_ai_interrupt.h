/* The interruption checks that follow AI entry: hint expiry, breaking out of
 * reactions, Eyedol's size check, threat and knockdown responses. Each call
 * ends in one disposition that says where the AI call continues. */

#ifndef KI_CPU_AI_INTERRUPT_H
#define KI_CPU_AI_INTERRUPT_H

#include "cpu_ai_entry.h"
#include "cpu_ai_objects.h"

typedef struct {
    uint8_t source_air;      /* arcade +0x27 */
    uint8_t guard_interrupt; /* arcade +0x2E */
    uint8_t group_34;        /* meaning unknown */
    uint8_t finish;          /* arcade +0x91 */
    uint8_t threat_ticks;    /* arcade +0x5F */
    uint8_t history_cursor;  /* arcade +0xD4: T9 at edfc, copied after entry_begin. */
} KiCpuAiInterruptActor;

typedef struct {
    uint8_t effective_level;
    int8_t adjustment; /* arcade 0xDC2E */
    uint8_t breaker_frequency;
    uint8_t *breaker_delay; /* Current CPU slot's reaction timer. Required for Reduced. */
    uint32_t special_actor; /* arcade 0x8578: original address, not a host pointer. */
    uint8_t *opponent_size; /* arcade 0x8518: written when the arcade writes it. */
} KiCpuAiInterruptGlobals;

/* Word access to the actor's +0x60 field, which the game keeps split across
 * fields. A callback, when set, is used instead of self_field_60. They cannot
 * fail; with neither, the routine stops when it reaches +0x60. The engine
 * passes the same callbacks to timed opcode 4. Initial dispatch never reads
 * +0x60. */
typedef uint32_t (*KiCpuAiInterruptRead60)(void *context);
typedef void (*KiCpuAiInterruptWrite60)(void *context, uint32_t value);
typedef bool (*KiCpuAiInterruptReadGroup34)(void *context, unsigned original_slot, uint8_t *value);

typedef struct {
    KiCpuAiState *state;
    uint8_t *output; /* The shared 14-byte output from entry_begin; not cleared here. */
    const KiCpuAiVmActor *actors;
    unsigned self_slot;
    KiCpuAiInterruptActor views[2];
    KiCpuAiHint *self_hint;          /* The fighter's own +0xD6/D7/D8 hint. */
    uint32_t *self_field_60;         /* meaning unknown */
    uint32_t *self_script;           /* arcade +0x20 */
    const KiCpuAiVmGlobals *globals; /* Distance only. */
    const KiCpuAiInterruptGlobals *interrupt_globals;
    KiCpuAiVmReadByte read_byte;
    void *read_context;
    KiCpuAiRandom random;
    void *random_context;
    const KiCpuAiObjectsContext *objects;   /* Used only by the threat classifier. */
    KiCpuAiInterruptRead60 read_field_60;   /* meaning unknown */
    KiCpuAiInterruptWrite60 write_field_60; /* meaning unknown */
    void *field_60_context;
    /* NULL uses views[].group_34. False stops at Eyedol's read at efc4, after
     * the size read and the store to 0x8518. */
    KiCpuAiInterruptReadGroup34 read_group_34; /* meaning unknown */
    void *group_read_context;
    KiCpuAiRandomChecked random_checked;
} KiCpuAiInterruptContext;

typedef enum {
    KI_CPU_AI_INTERRUPT_RETURN,
    KI_CPU_AI_INTERRUPT_ACCEPT,
    KI_CPU_AI_INTERRUPT_TIMED,
    KI_CPU_AI_INTERRUPT_INITIAL,
    KI_CPU_AI_INTERRUPT_POLICY,
    KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ,
    KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM,
    KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT,
    KI_CPU_AI_INTERRUPT_UNSUPPORTED_CLASSIFIER
} KiCpuAiInterruptEvent;

typedef struct {
    KiCpuAiInterruptEvent event;
    uint32_t source_address, local_pc; /* T9 at the stop; not always a script. */
    uint32_t category, cooldown;       /* ACCEPT: full T3/T4, before f380 D8 store. */
    uint32_t read_address;
} KiCpuAiInterruptResult;

/* 0x8800edfc..f234, after one entry_begin that returned READY. It only
 * decides where the call continues; it never selects a script, runs the VM,
 * clears the output or moves an actor. Each event names the arcade stop:
 * RETURN 0x8800eb98; ACCEPT 0x8800f380, before the +0xD8 store; TIMED
 * 0x8800f3c8, timer in T9; INITIAL 0x8800f390, before the cursor reload;
 * POLICY 0x8800f238, with the incoming T9.
 * Hint expiry writes +0xD6/D7/60 but leaves +0xD8 until acceptance. The
 * ordinary cooldown changes self_hint; the actor copy's +0xD8 is not used.
 * Without the objects context the classifier stops at 0x8800f1f0, after
 * +0x60 was cleared. Any missing read or draw stops at its arcade PC and
 * keeps earlier writes. Category 4 counts outside 1..69 stop with UNSUPPORTED;
 * there is no clamp. Pointers other than state, output, actors and slot are
 * needed only on paths that use them. */
KiCpuAiInterruptResult ki_cpu_ai_interrupt_evaluate(KiCpuAiInterruptContext *context);

/* ki_cpu_ai_interrupt_evaluate with cycle counting from 0x8800edfc. Two
 * routes are timed: 77 instructions to POLICY at 0x8800f238 and 74 to TIMED
 * at 0x8800f3c8, for either slot. Any other branch or a
 * missing read marks the window INCOMPLETE at that point; the result is the
 * same either way. The caller opens and closes the window. The 228-instruction
 * threat route, Eyedol's +0x34 check, RNG and object paths are not timed. */
KiCpuAiInterruptResult ki_cpu_ai_interrupt_evaluate_with_cycles(KiCpuAiInterruptContext *context,
                                                                KiCpuAiCycles *cycles);

#endif
