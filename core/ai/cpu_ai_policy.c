/* The ordinary policy step and category acceptance, declared in
 * cpu_ai_policy.h. */

#include "core/ai/cpu_ai_policy.h"
#include <assert.h>
#include <stddef.h>

static KiCpuAiPolicyResult failure(KiCpuAiPolicyStatus status, uint32_t source, uint32_t address) {
    return (KiCpuAiPolicyResult){
        .status = status, .source_address = source, .read_address = address};
}

static bool read_byte(KiCpuAiPolicyContext *ctx, KiCpuAiPolicyReadByte source_read,
                      void *source_context, uint32_t address, uint32_t source, uint8_t *value,
                      KiCpuAiPolicyResult *error) {
    if (source_read ? source_read(source_context, source, address, value)
                    : (ctx->read_byte && ctx->read_byte(ctx->read_context, address, value))) {
        return true;
    }
    ki_cpu_ai_cycles_missing(ctx->cycles, source);
    *error = failure(KI_CPU_AI_POLICY_UNSUPPORTED_READ, source, address);
    return false;
}

static bool random_word(KiCpuAiPolicyContext *ctx, uint32_t source, uint32_t *value,
                        KiCpuAiPolicyResult *error) {
    if (!ki_cpu_ai_random_request(ctx->random, ctx->random_checked, ctx->random_context, value)) {
        ki_cpu_ai_cycles_missing(ctx->cycles, source);
        *error = failure(KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM, source, 0);
        return false;
    }
    return true;
}

static KiCpuAiPolicyResult ready(uint32_t category) {
    return (KiCpuAiPolicyResult){.status = KI_CPU_AI_POLICY_CATEGORY_READY,
                                 .category = category,
                                 .cooldown = 0,
                                 .source_address = 0x8800f380u};
}

KiCpuAiPolicyResult ki_cpu_ai_policy_category_with_source_read(KiCpuAiPolicyContext *ctx,
                                                               uint32_t local_pc,
                                                               KiCpuAiPolicyReadByte source_read,
                                                               void *source_context) {
    assert(ctx && ctx->record && ctx->self && ctx->opponent && ctx->globals);
    ctx->record->bytes[0x1a] = 0; /* f238 */
    ctx->self->cooldown = 0;      /* f23c */
    KiCpuAiPolicyResult error;
    uint8_t value;
    uint32_t draw;
    if (((uint32_t)ctx->globals->distance >> 8) < 0x131u) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f238u, 0x8800f258u, 0x8800f258u);
        uint32_t character = ctx->self->character;
        if (!read_byte(ctx, source_read, source_context, 0x88033efau + character, 0x8800f268u,
                       &value, &error)) {
            return error;
        }
        bool reactive = !(value & 1u);
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f258u, 0x8800f278u,
                              reactive ? 0x8800f284u : 0x8800f278u);
        if (!reactive) {
            reactive = ctx->opponent->height != 0;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f278u, 0x8800f284u,
                                  reactive ? 0x8800f284u : 0x8800f2c4u);
        }
        if (reactive) {
            uint32_t threshold = value & 0xfeu;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f284u, 0x8800f29cu,
                                  (ctx->opponent->flags & 0x10u) ? 0x8800f37cu : 0x8800f29cu);
            if (ctx->opponent->flags & 0x10u) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f37cu, 0x8800f380u, 0x8800f380u);
                return ready(2);
            }
            if (!read_byte(ctx, source_read, source_context, local_pc + 1u, 0x8800f29cu, &value,
                           &error)) {
                return error;
            }
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f29cu, 0x8800f2acu,
                                  value == 1 ? 0x8800f2acu : 0x8800f2c4u);
            if (value == 1) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2acu, 0x8800f2b4u, 0x88005bdcu);
                if (!random_word(ctx, 0x8800f2acu, &draw, &error)) {
                    return error;
                }
                bool passed = (draw & 255u) < threshold;
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2b4u, 0x8800f2c4u,
                                      passed ? 0x8800f37cu : 0x8800f2c4u);
                if (passed) {
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f37cu, 0x8800f380u, 0x8800f380u);
                    return ready(2);
                }
            }
        }
    } else {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f238u, 0x8800f258u, 0x8800f2c4u);
    }
    if (!ctx->self->height) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2c4u, 0x8800f2d0u, 0x8800f2d0u);
        uint8_t delay = ctx->hint_delay;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2d0u, 0x8800f2dcu,
                              delay ? 0x8800f2dcu : 0x8800f2e4u);
        if (delay) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2dcu, 0x8800f2e4u,
                                  delay < 25 ? 0x8800f378u : 0x8800f2e4u);
            if (delay < 25) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f378u, 0x8800f380u, 0x8800f380u);
                return ready(1);
            }
        }
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2e4u, 0x8800f2ecu, 0x88005bdcu);
        if (!random_word(ctx, 0x8800f2e4u, &draw, &error)) {
            return error;
        }
        /* f2ec/f300/f304 read character, distance, then chance byte. */
        uint32_t address = 0x88033eeeu + ctx->self->character;
        int32_t distance = ctx->globals->distance;
        if (!read_byte(ctx, source_read, source_context, address, 0x8800f304u, &value, &error)) {
            return error;
        }
        uint32_t threshold = value;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2ecu, 0x8800f314u,
                              distance < 0x4801 ? 0x8800f314u : 0x8800f31cu);
        if (distance < 0x4801) {
            threshold += threshold >> 1;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f314u, 0x8800f31cu, 0x8800f31cu);
        }
        bool chance = threshold >= (draw & 255u);
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f31cu, 0x8800f32cu,
                              chance ? 0x8800f32cu : 0x8800f368u);
        bool available = chance && (ctx->self->action_mask & 0x3fu);
        if (chance) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f32cu, 0x8800f33cu,
                                  available ? 0x8800f33cu : 0x8800f368u);
        }
        if (available) {
            distance = ctx->globals->distance; /* f340, after availability. */
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f33cu, 0x8800f354u,
                                  distance < 0x4800 ? 0x8800f37cu : 0x8800f354u);
            if (distance < 0x4800) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f37cu, 0x8800f380u, 0x8800f380u);
                return ready(17);
            }
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f354u, 0x8800f360u,
                                  distance < 0x9000 ? 0x8800f37cu : 0x8800f360u);
            if (distance < 0x9000) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f37cu, 0x8800f380u, 0x8800f380u);
                return ready(18);
            }
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f360u, 0x8800f368u, 0x8800f37cu);
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f37cu, 0x8800f380u, 0x8800f380u);
            return ready(19);
        }
    } else {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f2c4u, 0x8800f2d0u, 0x8800f368u);
    }
    /* f368 reads even though both f370 branches reach f378/category1. */
    if (!read_byte(ctx, source_read, source_context, local_pc + 1u, 0x8800f368u, &value, &error)) {
        return error;
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f368u, 0x8800f380u, 0x8800f380u);
    return ready(1);
}

KiCpuAiPolicyResult ki_cpu_ai_policy_category(KiCpuAiPolicyContext *ctx, uint32_t local_pc) {
    return ki_cpu_ai_policy_category_with_source_read(ctx, local_pc, NULL, NULL);
}

KiCpuAiPolicyResult ki_cpu_ai_policy_accept(KiCpuAiSelectorContext *selector, KiCpuAiVmActor *self,
                                            uint32_t category, uint32_t cooldown) {
    assert(selector && selector->record && selector->shared && self);
    self->cooldown = (uint8_t)cooldown; /* f380, before all selector effects. */
    ki_cpu_ai_cycles_span(selector->cycles, 0x8800f380u, 0x8800f38cu, 0x8800f400u);
    KiCpuAiSelectorContext call = *selector;
    call.category = category;
    call.original_character = self->character;
    KiCpuAiSelectorResult selection = ki_cpu_ai_select(&call);
    KiCpuAiPolicyResult result = {.category = category,
                                  .cooldown = cooldown,
                                  .source_address = selection.source_address,
                                  .read_address = selection.read_address};
    switch (selection.status) {
    case KI_CPU_AI_SELECTOR_OK:
        ki_cpu_ai_cycles_span(selector->cycles, 0x8800f620u, 0x8800f638u, 0x8800f38cu);
        for (unsigned i = 0; i < 4; ++i) {
            selector->record->bytes[i] = (uint8_t)(selection.script_address >> (i * 8u));
        }
        ki_cpu_ai_cycles_span(selector->cycles, 0x8800f38cu, 0x8800f390u, 0x8800f390u);
        result.status = KI_CPU_AI_POLICY_ACCEPTED;
        result.script_address = selection.script_address;
        result.source_address = 0x8800f390u;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_READ:
        result.status = KI_CPU_AI_POLICY_UNSUPPORTED_READ;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM:
        result.status = KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE:
        result.status = KI_CPU_AI_POLICY_UNSUPPORTED_STATE;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_COUNT:
        result.status = KI_CPU_AI_POLICY_UNSUPPORTED_COUNT;
        break;
    }
    return result;
}
