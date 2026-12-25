/* Start of one CPU slot's AI call: the shared AI state layout, the entry
 * checks that decide whether the slot runs this tick, selector maintenance,
 * and the input history the later steps read. */

#ifndef KI_CPU_AI_ENTRY_H
#define KI_CPU_AI_ENTRY_H

#include "cpu_ai_selector.h"
#include <stddef.h>

/* All shared AI state, laid out as the arcade's [0x88089cc8,0x8808a608).
 * The delayed history read is not masked and can land in
 * records[1].bytes[0x18..0x1f]; the global at 0x88089f24 is
 * selector.bytes[0x0c]. Keep every byte, including padding. */
typedef struct {
    KiCpuAiVmRecord records[2];
    uint8_t history[0x200];
    uint8_t reserved[0x10];
    KiCpuAiSelectorState selector;
    KiCpuAiHints hints;
} KiCpuAiState;

_Static_assert(sizeof(KiCpuAiVmRecord) == 0x20, "original AI record size");
_Static_assert(sizeof(KiCpuAiSelectorState) == 0x670, "original selector span");
_Static_assert(sizeof(KiCpuAiHints) == 0x80, "original shared hint span");
_Static_assert(_Alignof(KiCpuAiState) == 1, "original byte-aligned AI state");
_Static_assert(offsetof(KiCpuAiState, records) == 0, "original records offset");
_Static_assert(offsetof(KiCpuAiState, history) == 0x40, "original history offset");
_Static_assert(offsetof(KiCpuAiState, reserved) == 0x240, "original reserved offset");
_Static_assert(offsetof(KiCpuAiState, reserved) + 8 == 0x248, "original byte lock9f10 offset");
_Static_assert(offsetof(KiCpuAiState, selector) == 0x250, "original selector offset");
_Static_assert(offsetof(KiCpuAiState, hints) == 0x8c0, "original hints offset");
_Static_assert(sizeof(KiCpuAiState) == 0x940, "original shared AI extent");

typedef struct {
    uint8_t source;          /* arcade +0x5C */
    uint8_t kind;            /* arcade +0x5D */
    uint8_t ticks;           /* arcade +0x5F */
    uint8_t source_air;      /* arcade +0x27 */
    uint8_t *history_cursor; /* arcade +0xD4: points at the actor's byte. */
} KiCpuAiEntryHistoryView;

typedef struct {
    uint8_t round_ticks;  /* arcade 0x6228 */
    uint8_t result_owner; /* arcade 0x8522 */
    /* Entry reads have no effective branch gate. */
    uint8_t cpu_p1;           /* arcade 0xF5F3 */
    uint8_t cpu_p2;           /* arcade 0xF5F7 */
    uint8_t *global_danger;   /* arcade 0x623C */
    uint8_t *selection_latch; /* arcade 0x7B78 */
} KiCpuAiEntryGlobals;

typedef struct {
    KiCpuAiState *state;
    uint8_t *output;              /* The 14 bytes at 0x88087280; slots 4 bytes apart. */
    const KiCpuAiVmActor *actors; /* Both players, by arcade slot. */
    KiCpuAiEntryHistoryView history[2];
    const KiCpuAiEntryGlobals *globals;
    unsigned self_slot;
} KiCpuAiEntryContext;

typedef enum {
    KI_CPU_AI_ENTRY_READY,
    KI_CPU_AI_ENTRY_RETURN,
    KI_CPU_AI_ENTRY_UNSUPPORTED_STATE
} KiCpuAiEntryStatus;

typedef struct {
    KiCpuAiEntryStatus status;
    uint32_t source_address; /* Next instruction, or maintenance rejection PC. */
    uint32_t read_address;   /* Shared-state address it could not use, otherwise 0. */
} KiCpuAiEntryResult;

/* 0x8800ebac..edf8: the start of an AI call. Call it once per enabled slot,
 * slot 0 then slot 1; READY stops at 0x8800edfc. It clears the latch, the
 * slot's output and danger, checks whether the slot may act, runs selector
 * maintenance, then records recent flags and the input history. RETURN
 * (0x8800eb98) skips maintenance and history. An UNSUPPORTED stop keeps the
 * writes before it. No RNG is drawn.
 * The caller samples the pads, sets the CPU flags, and runs the actors
 * afterward, including during hit freeze. The +0xD4 pointer is needed only
 * when maintenance succeeds. */
KiCpuAiEntryResult ki_cpu_ai_entry_begin(KiCpuAiEntryContext *context);

/* ki_cpu_ai_entry_begin, counting cycles from 0x8800ebac to 0x8800ec84 or
 * the return at 0x8800eb98. The caller opens and closes the window. The
 * CPU-flag branch at 0x8800ec28 has no timing, so reaching it marks the
 * window INCOMPLETE. An eligible slot also marks it INCOMPLETE at
 * 0x8800ec84, unless the caller closed it there. */
KiCpuAiEntryResult ki_cpu_ai_entry_begin_with_cycles(KiCpuAiEntryContext *context,
                                                     KiCpuAiCycles *cycles);

/* As above, but also counts maintenance and history up to 0x8800edfc, where
 * the window is marked INCOMPLETE unless the caller closes it. An earlier
 * failure stays. The actor and history views must hold the raw bytes as they
 * are before the actors run, including +0xE4, which is read but unused. */
KiCpuAiEntryResult ki_cpu_ai_entry_begin_with_continuation_cycles(KiCpuAiEntryContext *context,
                                                                  KiCpuAiCycles *cycles);

/* As above, but leaves the window open at 0x8800edfc so the interrupt step
 * can keep counting. It never restarts, clears or closes the window; the
 * caller closes it after the next step. */
KiCpuAiEntryResult ki_cpu_ai_entry_begin_for_interrupt_with_cycles(KiCpuAiEntryContext *context,
                                                                   KiCpuAiCycles *cycles);

#endif
