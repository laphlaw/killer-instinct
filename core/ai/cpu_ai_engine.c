/* The full AI call declared in cpu_ai_engine.h, as a loop over steps that
 * each choose the next one. */

#include "core/ai/cpu_ai_entry.h"
#include "core/ai/cpu_ai_engine.h"
#include "core/inline.h"
#include <assert.h>

static uint32_t cursor(const KiCpuAiVmRecord *record) {
    const uint8_t *b = record->bytes;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static KiCpuAiEngineResult stop(KiCpuAiEngineEvent event, KiCpuAiEngineStage stage, uint32_t status,
                                uint32_t source, uint32_t read, uint32_t local_pc) {
    return (KiCpuAiEngineResult){event, stage, status, source, read, local_pc};
}

static void assert_bindings(const KiCpuAiEngineContext *ctx) {
    assert(ctx && ctx->entry && ctx->interrupt && ctx->vm);
    const KiCpuAiEntryContext *entry = ctx->entry;
    const KiCpuAiInterruptContext *interrupt = ctx->interrupt;
    const KiCpuAiVmDirectContext *vm = ctx->vm;
    assert(entry->state && entry->output && vm->actors && vm->self_slot < 2);
    assert(interrupt->state == entry->state && interrupt->output == entry->output);
    assert(entry->self_slot == vm->self_slot && interrupt->self_slot == vm->self_slot);
    assert(entry->actors == vm->actors && interrupt->actors == vm->actors);
    assert(vm->record == &entry->state->records[vm->self_slot]);
    assert(!interrupt->globals || interrupt->globals == &vm->globals);
    assert(interrupt->read_byte == vm->read_byte && interrupt->read_context == vm->read_context);
    assert(interrupt->random == vm->random && interrupt->random_context == vm->random_context);
    assert(interrupt->random_checked == vm->random_checked);
    assert(interrupt->self_hint); /* Holds D6/D7/D8; the actor copy of D8 may be stale. */
}

static void project_cooldown(KiCpuAiEngineContext *ctx) {
    ctx->vm->actors[ctx->vm->self_slot].cooldown = ctx->interrupt->self_hint->cooldown;
}

static void publish_cooldown(KiCpuAiEngineContext *ctx) {
    /* Copy back D8 only; D6/D7 are written only by interruption and hints. */
    ctx->interrupt->self_hint->cooldown = ctx->vm->actors[ctx->vm->self_slot].cooldown;
}

static void assert_objects_binding(const KiCpuAiEngineContext *ctx,
                                   const KiCpuAiInterruptGlobals *globals) {
    if (ctx->objects) {
        assert(ctx->objects->record == ctx->vm->record &&
               ctx->objects->self_slot == ctx->vm->self_slot &&
               ctx->objects->opponent_size == globals->opponent_size);
    }
}

static KiCpuAiSelectorContext selector_context(KiCpuAiEngineContext *ctx, uint32_t category) {
    KiCpuAiVmDirectContext *vm = ctx->vm;
    return (KiCpuAiSelectorContext){.record = vm->record,
                                    .shared = &ctx->entry->state->selector,
                                    .category = category,
                                    .original_character = vm->actors[vm->self_slot].character,
                                    .read_byte = vm->read_byte,
                                    .read_context = vm->read_context,
                                    .random = vm->random,
                                    .random_context = vm->random_context,
                                    .cycles = ctx->cycles,
                                    .random_checked = vm->random_checked};
}

enum Phase { POLICY, ACCEPT, INITIAL_RELOAD, INITIAL, TIMED, SELECT };

/* Entry, then the interruption checks, choose the first phase. True when *out
 * is the result. */
KI_ALWAYS_INLINE bool engine_begin(KiCpuAiEngineContext *ctx, KiCpuAiVmDirectContext *vm,
                                   KiCpuAiInterruptContext *interrupt, bool entry_observation,
                                   enum Phase *phase, uint32_t *local_pc, uint32_t *category,
                                   uint32_t *cooldown, KiCpuAiEngineResult *out) {
    project_cooldown(ctx);
    KiCpuAiEntryResult entry =
        entry_observation
            ? ki_cpu_ai_entry_begin_for_interrupt_with_cycles(ctx->entry, ctx->cycles)
            : ki_cpu_ai_entry_begin_with_cycles(ctx->entry, ctx->cycles); /* Once per call. */
    if (entry.status != KI_CPU_AI_ENTRY_READY) {
        *out = stop(entry.status == KI_CPU_AI_ENTRY_RETURN ? KI_CPU_AI_ENGINE_RETURN
                                                           : KI_CPU_AI_ENGINE_UNSUPPORTED,
                    KI_CPU_AI_ENGINE_ENTRY, (uint32_t)entry.status, entry.source_address,
                    entry.read_address, 0);
        return true;
    }
    assert(ctx->entry->history[vm->self_slot].history_cursor);
    interrupt->views[vm->self_slot].history_cursor =
        *ctx->entry->history[vm->self_slot].history_cursor;
    interrupt->objects = ctx->objects; /* The same objects context for every step. */
    KiCpuAiInterruptResult disposition =
        entry_observation ? ki_cpu_ai_interrupt_evaluate_with_cycles(interrupt, ctx->cycles)
                          : ki_cpu_ai_interrupt_evaluate(interrupt);
    project_cooldown(ctx); /* self_hint stays the real value if a step stops. */
    *local_pc = disposition.local_pc;
    *category = disposition.category;
    *cooldown = disposition.cooldown;
    switch (disposition.event) {
    case KI_CPU_AI_INTERRUPT_ACCEPT:
        *phase = ACCEPT;
        return false;
    case KI_CPU_AI_INTERRUPT_POLICY:
        *phase = POLICY;
        return false;
    case KI_CPU_AI_INTERRUPT_INITIAL:
        *phase = INITIAL_RELOAD;
        return false;
    case KI_CPU_AI_INTERRUPT_TIMED:
        *phase = TIMED;
        return false;
    case KI_CPU_AI_INTERRUPT_RETURN:
        *out =
            stop(KI_CPU_AI_ENGINE_RETURN, KI_CPU_AI_ENGINE_INTERRUPT, (uint32_t)disposition.event,
                 disposition.source_address, disposition.read_address, *local_pc);
        return true;
    default:
        *out = stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_INTERRUPT,
                    (uint32_t)disposition.event, disposition.source_address,
                    disposition.read_address, *local_pc);
        return true;
    }
}

/* F238: the category policy, then acceptance. True when *out is the result. */
KI_ALWAYS_INLINE bool engine_policy(KiCpuAiEngineContext *ctx, KiCpuAiVmDirectContext *vm,
                                    KiCpuAiPolicyReadByte policy_read, void *policy_context,
                                    enum Phase *phase, uint32_t *local_pc, uint32_t *category,
                                    uint32_t *cooldown, KiCpuAiEngineResult *out) {
    KiCpuAiPolicyContext call = {.record = vm->record,
                                 .self = &vm->actors[vm->self_slot],
                                 .opponent = &vm->actors[1u - vm->self_slot],
                                 .globals = &vm->globals,
                                 .hint_delay = ctx->interrupt->self_hint->delay,
                                 .read_byte = vm->read_byte,
                                 .read_context = vm->read_context,
                                 .random = vm->random,
                                 .random_context = vm->random_context,
                                 .cycles = ctx->cycles,
                                 .random_checked = vm->random_checked};
    KiCpuAiPolicyResult policy =
        ki_cpu_ai_policy_category_with_source_read(&call, *local_pc, policy_read, policy_context);
    publish_cooldown(ctx); /* f23c, also when a later read/draw fails. */
    if (policy.status != KI_CPU_AI_POLICY_CATEGORY_READY) {
        *out = stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_POLICY, (uint32_t)policy.status,
                    policy.source_address, policy.read_address, *local_pc);
        return true;
    }
    *category = policy.category;
    *cooldown = policy.cooldown;
    *phase = ACCEPT;
    return false;
}

/* F380: accept the category and select its script. True when *out is the result. */
KI_ALWAYS_INLINE bool engine_accept(KiCpuAiEngineContext *ctx, KiCpuAiVmDirectContext *vm,
                                    enum Phase *phase, uint32_t *local_pc, uint32_t *category,
                                    uint32_t *cooldown, KiCpuAiEngineResult *out) {
    KiCpuAiSelectorContext call = selector_context(ctx, *category);
    KiCpuAiPolicyResult accepted =
        ki_cpu_ai_policy_accept(&call, &vm->actors[vm->self_slot], *category, *cooldown);
    publish_cooldown(ctx); /* f380 precedes selector, even on partial stop. */
    if (accepted.status != KI_CPU_AI_POLICY_ACCEPTED) {
        *out =
            stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_ACCEPT, (uint32_t)accepted.status,
                 accepted.source_address, accepted.read_address, *local_pc);
        return true;
    }
    *phase = INITIAL_RELOAD; /* f38c stored selected script; f390 reloads. */
    return false;
}

/* F394: one initial opcode. True when *out is the result. */
KI_ALWAYS_INLINE bool engine_initial(KiCpuAiEngineContext *ctx, KiCpuAiInterruptContext *interrupt,
                                     bool timed5_observation, enum Phase *phase, uint32_t *local_pc,
                                     KiCpuAiEngineResult *out) {
    const KiCpuAiInterruptGlobals *globals = interrupt->interrupt_globals;
    assert(globals && globals->opponent_size);
    assert_objects_binding(ctx, globals); /* Checked here, not at entry. */
    KiCpuAiInitialContext call = {.vm = ctx->vm,
                                  .shared = &ctx->entry->state->selector,
                                  .opponent_size = *globals->opponent_size,
                                  .selection_latch = ctx->entry->globals->selection_latch,
                                  .level = globals->effective_level,
                                  .self_hint = interrupt->self_hint,
                                  .read_actor_byte = ctx->read_actor_byte,
                                  .actor_read_context = ctx->actor_read_context,
                                  .objects = ctx->objects,
                                  .cycles = ctx->cycles};
    KiCpuAiInitialResult initial = timed5_observation
                                       ? ki_cpu_ai_initial_step_with_zero_cycles(&call, *local_pc)
                                       : ki_cpu_ai_initial_step(&call, *local_pc);
    publish_cooldown(ctx); /* Includes partially completed setup. */
    *local_pc = initial.next_pc;
    switch (initial.status) {
    case KI_CPU_AI_INITIAL_CONTINUE:
        *phase = INITIAL;
        return false;
    case KI_CPU_AI_INITIAL_TIMED_READY:
        *phase = TIMED;
        return false;
    case KI_CPU_AI_INITIAL_CATEGORY_POLICY_REQUIRED:
        *phase = POLICY;
        return false;
    case KI_CPU_AI_INITIAL_RETURN_WAIT:
    case KI_CPU_AI_INITIAL_RETURN_QUEUED:
        *out =
            stop(initial.status == KI_CPU_AI_INITIAL_RETURN_WAIT ? KI_CPU_AI_ENGINE_RETURN_WAIT
                                                                 : KI_CPU_AI_ENGINE_RETURN_QUEUED,
                 KI_CPU_AI_ENGINE_INITIAL, (uint32_t)initial.status, initial.source_address,
                 initial.read_address, *local_pc);
        return true;
    default:
        *out =
            stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_INITIAL, (uint32_t)initial.status,
                 initial.source_address, initial.read_address, *local_pc);
        return true;
    }
}

/* F3C8: one timed opcode. True when *out is the result. */
KI_ALWAYS_INLINE bool engine_timed(KiCpuAiEngineContext *ctx, KiCpuAiVmDirectContext *vm,
                                   KiCpuAiInterruptContext *interrupt, bool timed5_observation,
                                   const KiCpuAiMask50Borrow *mask50, enum Phase *phase,
                                   uint32_t *local_pc, uint32_t *category,
                                   KiCpuAiEngineResult *out) {
    const KiCpuAiInterruptGlobals *globals = interrupt->interrupt_globals;
    assert(globals && globals->opponent_size);
    assert_objects_binding(ctx, globals);
    if (!timed5_observation) {
        /* Load the cursor now, unless the opcode 5 counting variant
         * (timed5_observation) is in use; it loads it at F3E0 in dispatch. */
        *local_pc = cursor(vm->record);
    }
    KiCpuAiTimedContext call = {.vm = vm,
                                .output = ctx->entry->output + vm->self_slot * 4u,
                                .self_field_60 = interrupt->self_field_60,
                                .opponent_size = *globals->opponent_size,
                                .effective_level = globals->effective_level,
                                .selection_latch = ctx->entry->globals->selection_latch,
                                .self_hint = interrupt->self_hint,
                                .opponent_field_28 = ctx->opponent_field_28,
                                .self_threat_ticks = &interrupt->views[vm->self_slot].threat_ticks,
                                .self_boundary_hold = ctx->self_boundary_hold,
                                .opponent_finish = &interrupt->views[1u - vm->self_slot].finish,
                                .opponent_danger_ticks = ctx->opponent_danger_ticks,
                                .objects = ctx->objects,
                                .read_field_60 = interrupt->read_field_60,
                                .write_field_60 = interrupt->write_field_60,
                                .field_60_context = interrupt->field_60_context,
                                .cycles = ctx->cycles};
    KiCpuAiTimedResult timed = timed5_observation
                                   ? ki_cpu_ai_vm_timed_with_mask50_cycles(&call, mask50, local_pc)
                                   : ki_cpu_ai_vm_timed(&call);
    switch (timed.event) {
    case KI_CPU_AI_TIMED_INITIAL_CONTINUE:
        *phase = INITIAL_RELOAD;
        return false;
    case KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE:
        *local_pc = timed.local_pc;
        *phase = INITIAL;
        return false;
    case KI_CPU_AI_TIMED_RESELECT:
        *category = timed.category;
        *phase = SELECT;
        return false;
    case KI_CPU_AI_TIMED_RETURN:
    case KI_CPU_AI_TIMED_RETURN_WAIT:
    case KI_CPU_AI_TIMED_RETURN_QUEUED: {
        KiCpuAiEngineEvent event = timed.event == KI_CPU_AI_TIMED_RETURN ? KI_CPU_AI_ENGINE_RETURN
                                   : timed.event == KI_CPU_AI_TIMED_RETURN_WAIT
                                       ? KI_CPU_AI_ENGINE_RETURN_WAIT
                                       : KI_CPU_AI_ENGINE_RETURN_QUEUED;
        *out = stop(event, KI_CPU_AI_ENGINE_TIMED, (uint32_t)timed.event, timed.source_address,
                    timed.read_address, *local_pc);
        return true;
    }
    default:
        *out = stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_TIMED, (uint32_t)timed.event,
                    timed.source_address, timed.read_address, *local_pc);
        return true;
    }
}

/* FF8C: reselect a script for the timed category. True when *out is the result. */
KI_ALWAYS_INLINE bool engine_select(KiCpuAiEngineContext *ctx, enum Phase *phase,
                                    uint32_t *local_pc, uint32_t *category,
                                    KiCpuAiEngineResult *out) {
    KiCpuAiSelectorContext call = selector_context(ctx, *category);
    KiCpuAiSelectorResult selected = ki_cpu_ai_select(&call);
    if (selected.status != KI_CPU_AI_SELECTOR_OK) {
        *out =
            stop(KI_CPU_AI_ENGINE_UNSUPPORTED, KI_CPU_AI_ENGINE_SELECTOR, (uint32_t)selected.status,
                 selected.source_address, selected.read_address, *local_pc);
        return true;
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f620u, 0x8800f638u, 0x8800ff90u);
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800ff90u, 0x8800ff98u, 0x8800f394u);
    *local_pc = selected.script_address;
    *phase = INITIAL; /* ff80 return to f394: no f380 D8/f38c cursor stores. */
    return false;
}

/* One CPU actor's engine call: entry and interruption, then phases until one
 * returns. Every part stores into the one result, which is returned in place. */
static KiCpuAiEngineResult engine_call(KiCpuAiEngineContext *ctx, bool entry_observation,
                                       bool timed5_observation, const KiCpuAiMask50Borrow *mask50,
                                       KiCpuAiPolicyReadByte policy_read, void *policy_context) {
    assert_bindings(ctx);
    KiCpuAiEngineResult result;
    KiCpuAiEngineResult *out = &result;
    KiCpuAiVmDirectContext *vm = ctx->vm;
    KiCpuAiInterruptContext *interrupt = ctx->interrupt;
    enum Phase phase;
    uint32_t local_pc, category, cooldown;
    if (engine_begin(ctx, vm, interrupt, entry_observation, &phase, &local_pc, &category, &cooldown,
                     out)) {
        return result;
    }
    for (;;) {
        switch (phase) {
        case POLICY:
            if (engine_policy(ctx, vm, policy_read, policy_context, &phase, &local_pc, &category,
                              &cooldown, out)) {
                return result;
            }
            break;
        case ACCEPT:
            if (engine_accept(ctx, vm, &phase, &local_pc, &category, &cooldown, out)) {
                return result;
            }
            break;
        case INITIAL_RELOAD:
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f390u, 0x8800f394u, 0x8800f394u);
            local_pc = cursor(vm->record); /* f390, only on paths that reach it. */
            phase = INITIAL;
            break;
        case INITIAL:
            if (engine_initial(ctx, interrupt, timed5_observation, &phase, &local_pc, out)) {
                return result;
            }
            break;
        case TIMED:
            if (engine_timed(ctx, vm, interrupt, timed5_observation, mask50, &phase, &local_pc,
                             &category, out)) {
                return result;
            }
            break;
        case SELECT:
            if (engine_select(ctx, &phase, &local_pc, &category, out)) {
                return result;
            }
            break;
        }
    }
}

KiCpuAiEngineResult ki_cpu_ai_engine_call(KiCpuAiEngineContext *ctx) {
    return engine_call(ctx, false, false, NULL, NULL, NULL);
}

KiCpuAiEngineResult ki_cpu_ai_engine_call_with_entry_cycles(KiCpuAiEngineContext *ctx) {
    return engine_call(ctx, true, false, NULL, NULL, NULL);
}

KiCpuAiEngineResult ki_cpu_ai_engine_call_with_mask50_cycles(KiCpuAiEngineContext *ctx,
                                                             const KiCpuAiMask50Borrow *mask50) {
    return engine_call(ctx, true, true, mask50, NULL, NULL);
}

KiCpuAiEngineResult ki_cpu_ai_engine_call_with_policy_read(KiCpuAiEngineContext *ctx,
                                                           KiCpuAiPolicyReadByte reader,
                                                           void *context) {
    return engine_call(ctx, false, false, NULL, reader, context);
}
