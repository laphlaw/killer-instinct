/* The start of an AI call, declared in cpu_ai_entry.h, with optional cycle
 * counting. */

#include "core/ai/cpu_ai_entry.h"
#include <assert.h>

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (i * 8u));
    }
}

typedef enum { ENTRY_PREFIX, ENTRY_THROUGH_HISTORY, ENTRY_INTERRUPT_HANDOFF } EntryObservation;

static KiCpuAiEntryResult entry_begin(KiCpuAiEntryContext *ctx, KiCpuAiCycles *cycles,
                                      EntryObservation observation) {
    bool continuation = observation != ENTRY_PREFIX;
    assert(ctx && ctx->state && ctx->output && ctx->actors && ctx->globals);
    assert(ctx->self_slot < 2 && ctx->globals->global_danger && ctx->globals->selection_latch);
    unsigned self = ctx->self_slot, opponent = 1u - self;
    const KiCpuAiEntryGlobals *globals = ctx->globals;
    *globals->selection_latch = 0;        /* ebbc */
    put_word(ctx->output + self * 4u, 0); /* ebc8 */
    ctx->output[self * 4u + 8u] = 0;      /* ebcc: original halfword store. */
    ctx->output[self * 4u + 9u] = 0;
    *globals->global_danger = 0; /* ebe0, before all eligibility returns. */
    uint8_t second_bar = ctx->actors[opponent].second_bar;
    ki_cpu_ai_cycles_span(cycles, 0x8800ebacu, 0x8800ec14u, second_bar ? 0x8800ec14u : 0x8800ec50u);
    if (second_bar) {
        uint16_t life = ctx->actors[opponent].life;
        ki_cpu_ai_cycles_span(cycles, 0x8800ec14u, 0x8800ec24u,
                              life < 0x2000u ? 0x8800ec24u : 0x8800ec50u);
        if (life < 0x2000u) {
            /* EC3C branches to its own fallthrough. Only the first
             * CPU flag affects how many instructions reach the store. */
            ki_cpu_ai_cycles_span(cycles, 0x8800ec24u, 0x8800ec34u,
                                  globals->cpu_p1 ? 0x8800ec34u : 0x8800ec44u);
            if (globals->cpu_p1) {
                ki_cpu_ai_cycles_span(cycles, 0x8800ec34u, 0x8800ec44u, 0x8800ec44u);
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800ec44u, 0x8800ec50u, 0x8800ec50u);
            *globals->global_danger = 1; /* ec4c */
        }
    }
    uint8_t round = globals->round_ticks;
    ki_cpu_ai_cycles_span(cycles, 0x8800ec50u, 0x8800ec64u,
                          round >= 33 ? 0x8800eb98u : 0x8800ec64u);
    if (round >= 33) {
        return (KiCpuAiEntryResult){KI_CPU_AI_ENTRY_RETURN, 0x8800eb98u, 0};
    }
    uint8_t result_owner = globals->result_owner;
    ki_cpu_ai_cycles_span(cycles, 0x8800ec64u, 0x8800ec74u,
                          result_owner ? 0x8800eb98u : 0x8800ec74u);
    if (result_owner) {
        return (KiCpuAiEntryResult){KI_CPU_AI_ENTRY_RETURN, 0x8800eb98u, 0};
    }
    /* EC78 reads the byte reserved[8], not the halfword around it. */
    uint8_t lock = ctx->state->reserved[8];
    ki_cpu_ai_cycles_span(cycles, 0x8800ec74u, 0x8800ec84u, lock ? 0x8800eb98u : 0x8800ec84u);
    if (lock) {
        return (KiCpuAiEntryResult){KI_CPU_AI_ENTRY_RETURN, 0x8800eb98u, 0};
    }
    /* The prefix-only variant stops counting at EC84; the continuation
     * variants keep counting through maintenance and history. */
    if (!continuation) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800ec84u);
    }
    KiCpuAiSelectorResult maintained = ki_cpu_ai_selector_maintain_with_cycles(
        &ctx->state->selector, ctx->actors[self].flags, ctx->actors[opponent].flags,
        continuation ? cycles : NULL);
    if (maintained.status != KI_CPU_AI_SELECTOR_OK) {
        return (KiCpuAiEntryResult){KI_CPU_AI_ENTRY_UNSUPPORTED_STATE, maintained.source_address,
                                    maintained.read_address};
    }
    KiCpuAiCycles *history_cycles = continuation ? cycles : NULL;
    uint8_t *record = ctx->state->records[self].bytes;
    uint32_t recent = word(record + 0x10); /* ED64, before the unused +E4 read. */
    ki_cpu_ai_cycles_span(history_cycles, 0x8800ed64u, 0x8800ed68u, 0x8800ed68u);
    /* The arcade reads +E4 at ED68 and overwrites the register at ED6C. The
     * read is kept to mirror the arcade; the value is not used. */
    uint8_t danger = ctx->actors[self].danger; /* arcade +0xE4 */
    (void)danger;
    ki_cpu_ai_cycles_span(history_cycles, 0x8800ed68u, 0x8800ed6cu, 0x8800ed6cu);
    uint8_t flags = ctx->actors[self].flags;
    put_word(record + 0x10, (recent << 8) + flags);
    KiCpuAiEntryHistoryView *history = &ctx->history[self];
    assert(history->history_cursor);
    uint8_t cursor = *history->history_cursor;
    uint8_t ticks = history->ticks;
    cursor = (uint8_t)(((unsigned)cursor + 1u) & 127u);
    *history->history_cursor = cursor; /* ED9C before the threat gates. */
    ki_cpu_ai_cycles_span(history_cycles, 0x8800ed6cu, 0x8800eda8u,
                          ticks ? 0x8800eda8u : 0x8800edccu);
    uint8_t sample = 0;
    if (ticks) {
        uint8_t source = history->source;
        ki_cpu_ai_cycles_span(history_cycles, 0x8800eda8u, 0x8800edb4u,
                              source ? 0x8800edb4u : 0x8800edccu);
        if (source) {
            uint8_t air = history->source_air;
            ki_cpu_ai_cycles_span(history_cycles, 0x8800edb4u, 0x8800edc4u,
                                  air ? 0x8800edccu : 0x8800edc4u);
            if (!air) {
                sample = (uint8_t)(history->kind | 0x10u);
                ki_cpu_ai_cycles_span(history_cycles, 0x8800edc4u, 0x8800edccu, 0x8800edccu);
            }
        }
    }
    unsigned plane = 0x40u + self * 0x80u;
    unsigned char *raw = (unsigned char *)ctx->state;
    raw[plane + cursor] = sample;                                /* EDD0 */
    ctx->state->selector.bytes[0x0c] = raw[plane + cursor - 8u]; /* EDE0; not masked. */
    raw[plane + cursor + 0x100u] =
        (uint8_t)((ctx->actors[self].flags & 0xf0u) |
                  (ctx->actors[opponent].flags & 0x0fu)); /* EDF8 rereads flags. */
    ki_cpu_ai_cycles_span(history_cycles, 0x8800edccu, 0x8800edfcu, 0x8800edfcu);
    if (observation == ENTRY_THROUGH_HISTORY) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800edfcu);
    }
    return (KiCpuAiEntryResult){KI_CPU_AI_ENTRY_READY, 0x8800edfcu, 0};
}

KiCpuAiEntryResult ki_cpu_ai_entry_begin_with_cycles(KiCpuAiEntryContext *ctx,
                                                     KiCpuAiCycles *cycles) {
    return entry_begin(ctx, cycles, ENTRY_PREFIX);
}

KiCpuAiEntryResult ki_cpu_ai_entry_begin_with_continuation_cycles(KiCpuAiEntryContext *ctx,
                                                                  KiCpuAiCycles *cycles) {
    return entry_begin(ctx, cycles, ENTRY_THROUGH_HISTORY);
}

KiCpuAiEntryResult ki_cpu_ai_entry_begin(KiCpuAiEntryContext *ctx) {
    return entry_begin(ctx, NULL, ENTRY_PREFIX);
}

KiCpuAiEntryResult ki_cpu_ai_entry_begin_for_interrupt_with_cycles(KiCpuAiEntryContext *ctx,
                                                                   KiCpuAiCycles *cycles) {
    return entry_begin(ctx, cycles, ENTRY_INTERRUPT_HANDOFF);
}
