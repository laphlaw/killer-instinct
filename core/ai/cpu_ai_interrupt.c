/* The interruption checks declared in cpu_ai_interrupt.h, with optional
 * cycle counting for the observed routes. */

#include "core/ai/cpu_ai_interrupt.h"
#include "core/ai/cpu_ai_difficulty.h"
#include "core/inline.h"
#include <assert.h>

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (i * 8u));
    }
}

static KiCpuAiInterruptResult stop(KiCpuAiInterruptEvent event, uint32_t source, uint32_t local) {
    return (KiCpuAiInterruptResult){.event = event, .source_address = source, .local_pc = local};
}

static KiCpuAiInterruptResult accept(uint32_t category, uint32_t cooldown, uint32_t local) {
    KiCpuAiInterruptResult result = stop(KI_CPU_AI_INTERRUPT_ACCEPT, 0x8800f380u, local);
    result.category = category;
    result.cooldown = cooldown;
    return result;
}

static bool draw_word(KiCpuAiInterruptContext *ctx, uint32_t source, uint32_t local, uint32_t *draw,
                      KiCpuAiInterruptResult *error) {
    if (!ki_cpu_ai_random_request(ctx->random, ctx->random_checked, ctx->random_context, draw)) {
        *error = stop(KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM, source, local);
        return false;
    }
    return true;
}

static bool read_byte(KiCpuAiInterruptContext *ctx, uint32_t address, uint32_t source,
                      uint32_t local, uint8_t *value, KiCpuAiInterruptResult *error) {
    if (ctx->read_byte && ctx->read_byte(ctx->read_context, address, value)) {
        return true;
    }
    *error = stop(KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ, source, local);
    error->read_address = address;
    return false;
}

static KiCpuAiInterruptResult missing(uint32_t source, uint32_t local) {
    return stop(KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT, source, local);
}

static bool read_field_60(KiCpuAiInterruptContext *ctx, uint32_t source, uint32_t local,
                          uint32_t *value, KiCpuAiInterruptResult *error) {
    if (ctx->read_field_60) {
        *value = ctx->read_field_60(ctx->field_60_context);
        return true;
    }
    if (ctx->self_field_60) {
        *value = *ctx->self_field_60;
        return true;
    }
    *error = missing(source, local);
    return false;
}

static bool write_field_60(KiCpuAiInterruptContext *ctx, uint32_t value, uint32_t source,
                           uint32_t local, KiCpuAiInterruptResult *error) {
    if (ctx->write_field_60) {
        ctx->write_field_60(ctx->field_60_context, value);
        return true;
    }
    if (ctx->self_field_60) {
        *ctx->self_field_60 = value;
        return true;
    }
    *error = missing(source, local);
    return false;
}

/* Counts a span on one of the two timed routes. On any other branch it counts
 * up to the branch, then marks the window INCOMPLETE there. */
static void profile_branch(KiCpuAiCycles *cycles, uint32_t first, uint32_t end, uint32_t next,
                           uint32_t branch, bool admitted) {
    if (!admitted) {
        if (first < branch) {
            ki_cpu_ai_cycles_span(cycles, first, branch, branch);
        }
        ki_cpu_ai_cycles_missing(cycles, branch);
    } else {
        ki_cpu_ai_cycles_span(cycles, first, end, next);
    }
}

/* EE0C..EF44, while the self actor is reacting: a chance to break out of a
 * permitted reaction, or the hint's reaction tick. True when *out is the result. */
KI_ALWAYS_INLINE bool interrupt_reaction(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                                         unsigned slot, const KiCpuAiVmActor *self,
                                         const KiCpuAiInterruptActor *view, uint8_t *record,
                                         uint32_t local, KiCpuAiInterruptResult *out) {
    uint32_t draw;
    unsigned permission = self->command_gate & 0x3fu;
    bool allowed = permission == 14 || (permission >= 8 && permission < 11);
    ki_cpu_ai_cycles_span(cycles, 0x8800ee0cu, 0x8800ee20u,
                          permission == 14 ? 0x8800ee30u : 0x8800ee20u);
    if (permission != 14) {
        ki_cpu_ai_cycles_span(cycles, 0x8800ee20u, 0x8800ee28u,
                              permission < 8 ? 0x8800eed0u : 0x8800ee28u);
        if (permission >= 8) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ee28u, 0x8800ee30u,
                                  allowed ? 0x8800ee30u : 0x8800eed0u);
        }
    }
    if (allowed) {
        ki_cpu_ai_cycles_span(cycles, 0x8800ee30u, 0x8800ee3cu,
                              self->life ? 0x8800ee3cu : 0x8800eed0u);
    }
    if (allowed && self->life) {
        ki_cpu_ai_cycles_span(cycles, 0x8800ee3cu, 0x8800ee44u, 0x88005bdcu);
        if (!draw_word(ctx, 0x8800ee3cu, local, &draw, out)) {
            return true;
        }
        if (!ctx->interrupt_globals) {
            *out = missing(0x8800ee48u, local);
            return true;
        }
        unsigned level = ctx->interrupt_globals->effective_level;
        ki_cpu_ai_cycles_span(cycles, 0x8800ee44u, 0x8800ee5cu,
                              level < 21 ? 0x8800eb98u : 0x8800ee5cu);
        if (level < 21) {
            *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
            return true;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800ee5cu, 0x8800ee68u,
                              level < 33 ? 0x8800ee8cu : 0x8800ee68u);
        if (level >= 33) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ee68u, 0x8800ee74u,
                                  level < 46 ? 0x8800ee8cu : 0x8800ee74u);
        }
        if (level >= 46) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ee74u, 0x8800ee88u,
                                  self->character == 11 ? 0x8800ee88u : 0x8800ee8cu);
            if (self->character == 11) {
                ki_cpu_ai_cycles_span(cycles, 0x8800ee88u, 0x8800ee8cu, 0x8800ee8cu);
            }
        }
        unsigned threshold = level < 33 ? 1u : level < 46 ? 2u : self->character == 11 ? 5u : 4u;
        uint32_t opponent_address = 0x8808bd00u - slot * 0x100u;
        bool special = ctx->interrupt_globals->special_actor == opponent_address;
        ki_cpu_ai_cycles_span(cycles, 0x8800ee8cu, 0x8800ee9cu,
                              special ? 0x8800ee9cu : 0x8800eeb8u);
        if (special) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ee9cu, 0x8800eeb4u,
                                  ctx->interrupt_globals->adjustment >= 11 ? 0x8800eeb4u
                                                                           : 0x8800eeb8u);
            threshold *= 2u;
            if (ctx->interrupt_globals->adjustment >= 11) {
                ki_cpu_ai_cycles_span(cycles, 0x8800eeb4u, 0x8800eeb8u, 0x8800eeb8u);
                threshold *= 4u;
            }
        }
        const uint8_t frequency = ctx->interrupt_globals->breaker_frequency;
        bool ready = true;
        if (frequency == KI_CPU_BREAKERS_REDUCED) {
            uint8_t *delay = ctx->interrupt_globals->breaker_delay;
            assert(delay);
            ready = *delay == 1;
            if (!*delay) {
                /* Wait 12–30 reaction ticks from the first eligible check.
                 * Use bits outside the breaker roll, with no extra RNG draw. */
                *delay = 13u + ((draw >> 10) % 19u);
            }
        }
        /* Reduced accepts one quarter of the arcade draw range for each threshold. */
        const uint32_t mask = frequency == KI_CPU_BREAKERS_REDUCED ? 1023u : 255u;
        bool accept_breaker =
            ready && (draw & mask) < threshold && frequency != KI_CPU_BREAKERS_OFF;
        if (frequency != KI_CPU_BREAKERS_ARCADE) {
            ki_cpu_ai_cycles_missing(cycles, 0x8800eeb8u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800eeb8u, 0x8800eec4u,
                              accept_breaker ? 0x8800eec4u : 0x8800eb98u);
        if (accept_breaker) {
            ki_cpu_ai_cycles_span(cycles, 0x8800eec4u, 0x8800eed0u, 0x8800f380u);
            *out = accept(34, 20, local);
            return true;
        }
        *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
        return true;
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800eed0u, 0x8800eee0u,
                          (self->action_mask & 63) ? 0x8800ef44u : 0x8800eee0u);
    if (!(self->action_mask & 63)) {
        ki_cpu_ai_cycles_span(cycles, 0x8800eee0u, 0x8800eef0u,
                              (view->guard_interrupt & 2) ? 0x8800ef44u : 0x8800eef0u);
    }
    if (!(self->action_mask & 0x3fu) && !(view->guard_interrupt & 2u)) {
        ki_cpu_ai_cycles_span(cycles, 0x8800eef0u, 0x8800ef00u,
                              record[0x18] == 6 ? 0x8800ef10u : 0x8800ef00u);
        if (record[0x18] != 6) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef00u, 0x8800ef08u,
                                  record[0x18] == 7 ? 0x8800ef10u : 0x8800ef08u);
        }
        if (record[0x18] != 6 && record[0x18] != 7) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef08u, 0x8800ef10u, 0x8800ef10u);
            put_word(record + 4, 0);
            put_word(record, 0); /* ef08/ef0c */
        }
        if (!ctx->self_hint) {
            *out = missing((self->flags & 0x20u) ? 0x8800ef20u : 0x8800ef24u, local);
            return true;
        }
        unsigned delay = ctx->self_hint->delay;
        ki_cpu_ai_cycles_span(cycles, 0x8800ef10u, 0x8800ef20u,
                              (self->flags & 32) ? 0x8800ef20u : 0x8800ef24u);
        if (self->flags & 32) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef20u, 0x8800ef24u, 0x8800ef24u);
            delay = 0;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800ef24u, 0x8800ef30u, delay ? 0x8800ef30u : 0x8800eb98u);
        if (delay) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef30u, 0x8800ef3cu,
                                  delay > 1 ? 0x8800ef3cu : 0x8800eb98u);
        }
        if (delay > 1) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef3cu, 0x8800ef44u, 0x8800eb98u);
        }
        ki_cpu_ai_hint_reaction_tick(ctx->self_hint, self->flags);
        *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
        return true;
    }
    return false;
}

/* EF98..F02C: publish the opponent's size, then cancel Eyedol's group-20
 * script when the source does. True when *out is the result. */
KI_ALWAYS_INLINE bool interrupt_boss_group(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                                           unsigned slot, const KiCpuAiVmActor *self,
                                           const KiCpuAiVmActor *opponent,
                                           const KiCpuAiInterruptActor *view, uint32_t local,
                                           KiCpuAiInterruptResult *out) {
    uint8_t size;
    uint8_t opponent_character = opponent->character;
    ki_cpu_ai_cycles_span(cycles, 0x8800ef98u, 0x8800efa8u, 0x8800efa8u);
    if (!read_byte(ctx, 0x88033eacu + opponent_character, 0x8800efa8u, local, &size, out)) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800efa8u);
        return true;
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800efa8u, 0x8800efb0u, 0x8800efb0u);
    if (!ctx->interrupt_globals || !ctx->interrupt_globals->opponent_size) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800efb0u);
        *out = missing(0x8800efb0u, local);
        return true;
    }
    *ctx->interrupt_globals->opponent_size = size;
    ki_cpu_ai_cycles_span(cycles, 0x8800efb0u, 0x8800efb4u, 0x8800efb4u);
    bool boss_group = false;
    uint8_t character = self->character;
    if (character == 11 && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800efb4u, 0x8800efc4u, 0x8800efc4u);
    } else {
        profile_branch(cycles, 0x8800efb4u, 0x8800efc4u, 0x8800f02cu, 0x8800efbcu, character != 11);
    }
    if (character == 11) {
        uint8_t group;
        if (ctx->read_group_34) {
            if (!ctx->read_group_34(ctx->group_read_context, slot, &group)) {
                *out = stop(KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ, 0x8800efc4u, local);
                out->read_address = 0x8808bc34u + slot * 0x100u;
                return true;
            }
        } else {
            group = view->group_34;
        }
        boss_group = group == 0x20;
        ki_cpu_ai_cycles_span(cycles, 0x8800efc4u, 0x8800efd4u,
                              boss_group ? 0x8800efd4u : 0x8800f02cu);
    }
    if (boss_group) {
        bool cancel = self->life >= 0x7800u;
        ki_cpu_ai_cycles_span(cycles, 0x8800efd4u, 0x8800efe4u, cancel ? 0x8800f024u : 0x8800efe4u);
        if (!cancel) {
            if (!ctx->self_hint) {
                *out = missing(0x8800efe4u, local);
                return true;
            }
            cancel = ctx->self_hint->delay != 0 || self->danger != 0;
            ki_cpu_ai_cycles_span(cycles, 0x8800efe4u, 0x8800eff0u,
                                  ctx->self_hint->delay ? 0x8800f024u : 0x8800eff0u);
            if (!ctx->self_hint->delay) {
                ki_cpu_ai_cycles_span(cycles, 0x8800eff0u, 0x8800effcu,
                                      self->danger ? 0x8800f024u : 0x8800effcu);
            }
            if (!cancel) {
                ki_cpu_ai_cycles_span(cycles, 0x8800effcu, 0x8800f00cu,
                                      (opponent->flags & 16) ? 0x8800f02cu : 0x8800f00cu);
            }
            if (!cancel && !(opponent->flags & 0x10u)) {
                if (!ctx->globals) {
                    *out = missing(0x8800f010u, local);
                    return true;
                }
                cancel = ctx->globals->distance < 0x10000; /* signed SRA8<256 */
                ki_cpu_ai_cycles_span(cycles, 0x8800f00cu, 0x8800f024u,
                                      cancel ? 0x8800f024u : 0x8800f02cu);
            }
        }
        if (cancel) {
            if (!ctx->self_script) {
                *out = missing(0x8800f028u, local);
                return true;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f024u, 0x8800f02cu, 0x8800eb98u);
            *ctx->self_script = 0;
            *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
            return true;
        }
    }
    return false;
}

/* F0D4..F14C: a close opponent that stayed down through the recent history
 * selects category 4. True when *out is the result. */
KI_ALWAYS_INLINE bool interrupt_history_match(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                                              unsigned slot, const KiCpuAiVmActor *self,
                                              uint32_t local, KiCpuAiInterruptResult *out) {
    ki_cpu_ai_cycles_span(cycles, 0x8800f0d0u, 0x8800f0d4u, 0x8800f0d4u);
    if (!ctx->globals) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800f0d4u);
        *out = missing(0x8800f0d4u, local);
        return true;
    }
    int32_t distance = ctx->globals->distance;
    bool close = distance < 0x10f00; /* signed SRA8<271 */
    bool extended = cycles && cycles->extended_history;
    if (extended && !close) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f0d4u, 0x8800f0e8u, 0x8800f14cu);
    } else {
        profile_branch(cycles, 0x8800f0d4u, 0x8800f0e8u, 0x8800f0e8u, 0x8800f0e0u, close);
    }
    if (close) {
        uint32_t index = self->character; /* F0EC overwrites cursor. */
        ki_cpu_ai_cycles_span(cycles, 0x8800f0e8u, 0x8800f0f8u, 0x8800f0f8u);
        if (!ctx->interrupt_globals) {
            ki_cpu_ai_cycles_missing(cycles, 0x8800f0f8u);
            *out = missing(0x8800f0f8u, local);
            return true;
        }
        uint32_t count = 59u + (index == 11 ? 10u : 0u) - ctx->interrupt_globals->effective_level;
        if (extended && index == 11) {
            ki_cpu_ai_cycles_span(cycles, 0x8800f0f8u, 0x8800f108u, 0x8800f108u);
        } else {
            profile_branch(cycles, 0x8800f0f8u, 0x8800f104u, 0x8800f108u, 0x8800f0fcu, index != 11);
        }
        if (!count || count > 69) {
            ki_cpu_ai_cycles_missing(cycles, 0x8800f108u);
            *out = missing(0x8800f108u, local);
            return true;
        }
        bool matched = true;
        for (uint32_t i = 0; i < count; ++i) {
            index &= 127u;
            unsigned at = slot * 128u + index;
            uint8_t sample = ctx->state->history[at];
            /* F108 subtracts level only once. Subsequent iterations branch to F10C. */
            if (extended) {
                ki_cpu_ai_cycles_span(cycles, i ? 0x8800f10cu : 0x8800f108u, 0x8800f120u,
                                      sample ? 0x8800f14cu : 0x8800f120u);
            } else {
                profile_branch(cycles, 0x8800f108u, 0x8800f120u, 0x8800f120u, 0x8800f118u, !sample);
            }
            if (sample) {
                matched = false;
                break;
            }
            uint8_t flags = ctx->state->history[at + 0x100u];
            if (extended && (flags & 1)) {
                ki_cpu_ai_cycles_span(cycles, 0x8800f120u, 0x8800f130u, 0x8800f130u);
            } else {
                profile_branch(cycles, 0x8800f120u, 0x8800f130u, 0x8800f14cu, 0x8800f128u,
                               !(flags & 1u));
            }
            if (!(flags & 1u)) {
                matched = false;
                break;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f130u, 0x8800f13cu,
                                  i + 1 == count ? 0x8800f13cu : 0x8800f10cu);
            --index;
        }
        if (matched) {
            ki_cpu_ai_cycles_span(cycles, 0x8800f13cu, 0x8800f14cu, 0x8800f380u);
            if (!write_field_60(ctx, 0, 0x8800f13cu, local, out)) {
                return true;
            }
            *out = accept(4, 12, local);
            return true;
        }
    }
    return false;
}

/* F14C..F214: while the threat timer runs, the latest of 18 history codes
 * from the level's lookback selects a response. True when *out is the result. */
KI_ALWAYS_INLINE bool interrupt_threat(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                                       unsigned slot, const KiCpuAiVmActor *self,
                                       const KiCpuAiVmActor *opponent,
                                       const KiCpuAiInterruptActor *view, uint8_t *record,
                                       uint32_t local, KiCpuAiInterruptResult *out) {
    uint8_t ticks = view->threat_ticks;
    if (ticks && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f14cu, 0x8800f158u, 0x8800f158u);
    } else {
        profile_branch(cycles, 0x8800f14cu, 0x8800f158u, 0x8800f214u, 0x8800f150u, !ticks);
    }
    if (!ticks) {
        return false;
    }
    if (!ctx->interrupt_globals) {
        *out = missing(0x8800f15cu, local);
        return true;
    }
    uint32_t lookback = 61u - ctx->interrupt_globals->effective_level;
    bool max_level = ctx->interrupt_globals->effective_level == 50;
    ki_cpu_ai_cycles_span(cycles, 0x8800f158u, 0x8800f170u, max_level ? 0x8800f170u : 0x8800f184u);
    if (max_level) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f170u, 0x8800f180u,
                              self->character == 11 ? 0x8800f180u : 0x8800f184u);
    }
    if (max_level && self->character == 11) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f180u, 0x8800f184u, 0x8800f184u);
        lookback = 3;
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800f184u, 0x8800f18cu, 0x8800f18cu);
    local -= lookback;
    for (unsigned i = 0; i < 18; ++i) {
        local &= 127u;
        uint8_t code = ctx->state->history[slot * 128u + local];
        ki_cpu_ai_cycles_span(cycles, 0x8800f18cu, 0x8800f1a0u, code ? 0x8800f1b4u : 0x8800f1a0u);
        if (code) {
            ki_cpu_ai_cycles_span(cycles, 0x8800f1b4u, 0x8800f1ccu,
                                  (opponent->flags & 0x10u) ? 0x8800f214u : 0x8800f1ccu);
            if (!write_field_60(ctx, 0, 0x8800f1b4u, local, out)) {
                return true;
            }
            if (opponent->flags & 0x10u) {
                break;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f1ccu, 0x8800f1d4u,
                                  code == 0x1a ? 0x8800f1f0u : 0x8800f1d4u);
            if (code == 0x1a) {
                ki_cpu_ai_cycles_span(cycles, 0x8800f1f0u, 0x8800f1f8u, 0x8800fe68u);
                if (!ctx->objects) {
                    *out = stop(KI_CPU_AI_INTERRUPT_UNSUPPORTED_CLASSIFIER, 0x8800f1f0u, local);
                    return true;
                }
                assert(ctx->objects->record == &ctx->state->records[slot] &&
                       ctx->objects->self_slot == slot);
                assert(ctx->interrupt_globals &&
                       ctx->objects->opponent_size == ctx->interrupt_globals->opponent_size);
                KiCpuAiObjectsResult scan =
                    ki_cpu_ai_objects_scan_with_cycles(ctx->objects, cycles, 0x8800f1f8u);
                if (scan.status != KI_CPU_AI_OBJECTS_OK) {
                    KiCpuAiInterruptResult failure =
                        stop(scan.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ
                                 ? KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ
                                 : KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT,
                             scan.source_address, local);
                    failure.read_address = scan.read_address;
                    *out = failure;
                    return true;
                }
                ki_cpu_ai_cycles_span(cycles, 0x8800f1f8u, 0x8800f204u,
                                      scan.nearest == KI_CPU_AI_OBJECT_SENTINEL ? 0x8800f214u
                                                                                : 0x8800f204u);
                if (scan.nearest == KI_CPU_AI_OBJECT_SENTINEL) {
                    break;
                }
                ki_cpu_ai_cycles_span(cycles, 0x8800f204u, 0x8800f214u, 0x8800f380u);
                put_word(record + 0x0c, 0); /* f210, before acceptance. */
                *out = accept(9, 12, local);
                return true;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f1d4u, 0x8800f1e0u,
                                  opponent->height ? 0x8800f214u : 0x8800f1e0u);
            if (opponent->height) {
                break;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f1e0u, 0x8800f1f0u, 0x8800f20cu);
            ki_cpu_ai_cycles_span(cycles, 0x8800f20cu, 0x8800f214u, 0x8800f380u);
            put_word(record + 0x0c, 0); /* f210 jump delay slot. */
            *out = accept(6u + (opponent->flags & 1u), 12, local);
            return true;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800f1a0u, 0x8800f1acu,
                              i == 17 ? 0x8800f1acu : 0x8800f18cu);
        if (i == 17) {
            ki_cpu_ai_cycles_span(cycles, 0x8800f1acu, 0x8800f1b4u, 0x8800f214u);
        }
        --local; /* The f1a8 delay slot runs after the 18th read too. */
    }
    return false;
}

/* F088..F214: with no cooldown and a nonnegative field60, two grounded actors
 * check the recent history and the threat timer. True when *out is the result. */
KI_ALWAYS_INLINE bool interrupt_cooldown(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                                         unsigned slot, const KiCpuAiVmActor *self,
                                         const KiCpuAiVmActor *opponent,
                                         const KiCpuAiInterruptActor *view, uint8_t *record,
                                         uint32_t local, KiCpuAiInterruptResult *out) {
    uint32_t cancellation;
    if (!read_field_60(ctx, 0x8800f094u, local, &cancellation, out)) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800f094u);
        return true;
    }
    bool nonnegative60 = !(cancellation & 0x8000u); /* Source signed LH. */
    ki_cpu_ai_cycles_span(cycles, 0x8800f094u, 0x8800f0a0u,
                          nonnegative60 ? 0x8800f0a0u : 0x8800f214u);
    if (!nonnegative60) {
        return false;
    }
    /* The arcade loads +50 at F0A0/F0A4, then overwrites it with the
     * height. Kept to mirror the arcade; the value is unused. */
    uint8_t masked50 = (uint8_t)(self->action_mask & 0x3fu);
    (void)masked50;
    ki_cpu_ai_cycles_span(cycles, 0x8800f0a0u, 0x8800f0a8u, 0x8800f0a8u);
    int32_t self_height = self->height;
    if (self_height && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f0a8u, 0x8800f0b4u, 0x8800f214u);
    } else {
        profile_branch(cycles, 0x8800f0a8u, 0x8800f0b4u, 0x8800f0b4u, 0x8800f0acu, !self_height);
    }
    if (self_height) {
        return false;
    }
    int32_t opponent_height = opponent->height;
    if (opponent_height && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f0b4u, 0x8800f0c0u, 0x8800f214u);
    } else {
        profile_branch(cycles, 0x8800f0b4u, 0x8800f0c0u, 0x8800f0c0u, 0x8800f0b8u,
                       !opponent_height);
    }
    if (opponent_height) {
        return false;
    }
    bool prior4 = record[0x1a] == 4;
    if (prior4 && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f0c0u, 0x8800f0d0u, 0x8800f14cu);
    } else {
        profile_branch(cycles, 0x8800f0c0u, 0x8800f0d0u, 0x8800f0d0u, 0x8800f0c8u, !prior4);
    }
    if (!prior4 && interrupt_history_match(ctx, cycles, slot, self, local, out)) {
        return true;
    }
    return interrupt_threat(ctx, cycles, slot, self, opponent, view, record, local, out);
}

/* EDFC..F22C: the interruption checks of one CPU actor's tick, in source order. */
static void interrupt_evaluate(KiCpuAiInterruptContext *ctx, KiCpuAiCycles *cycles,
                               KiCpuAiInterruptResult *out) {
    assert(ctx && ctx->state && ctx->output && ctx->actors && ctx->self_slot < 2);
    unsigned slot = ctx->self_slot;
    const KiCpuAiVmActor *self = &ctx->actors[slot], *opponent = &ctx->actors[1u - slot];
    const KiCpuAiInterruptActor *view = &ctx->views[slot];
    uint32_t local = view->history_cursor;
    uint8_t *record = ctx->state->records[slot].bytes;
    uint32_t draw;
    bool reaction = (self->flags & 0x10u) != 0;
    if (reaction && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800edfcu, 0x8800ee0cu, 0x8800ee0cu);
    } else {
        profile_branch(cycles, 0x8800edfcu, 0x8800ee0cu, 0x8800ef44u, 0x8800ee04u, !reaction);
    }
    if (reaction && interrupt_reaction(ctx, cycles, slot, self, view, record, local, out)) {
        return;
    }
    uint8_t finish = view->finish;
    if (finish && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800ef44u, 0x8800ef50u, 0x8800ef50u);
    } else {
        profile_branch(cycles, 0x8800ef44u, 0x8800ef50u, 0x8800ef8cu, 0x8800ef48u, !finish);
    }
    if (finish) {
        if (!ctx->interrupt_globals) {
            *out = missing(0x8800ef58u, local);
            return;
        }
        uint32_t threshold = (uint32_t)ctx->interrupt_globals->effective_level * 2u;
        /* T4 holds 3*level (from +E4) but is unused; the test uses T3 = 2*level. */
        ki_cpu_ai_cycles_span(cycles, 0x8800ef50u, 0x8800ef64u,
                              self->danger ? 0x8800ef68u : 0x8800ef64u);
        if (!self->danger) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef64u, 0x8800ef68u, 0x8800ef68u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800ef68u, 0x8800ef70u, 0x88005bdcu);
        if (!draw_word(ctx, 0x8800ef68u, local, &draw, out)) {
            return;
        }
        bool press = threshold >= (draw & 255u);
        ki_cpu_ai_cycles_span(cycles, 0x8800ef70u, 0x8800ef80u, press ? 0x8800ef80u : 0x8800eb98u);
        if (press) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ef80u, 0x8800ef8cu, 0x8800eb98u);
            ctx->output[slot * 4u + 2u] = 1;
            ctx->output[slot * 4u + 3u] = 0;
        }
        *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
        return;
    }
    uint16_t life = self->life; /* Source signed LH; equality with zero only. */
    profile_branch(cycles, 0x8800ef8cu, 0x8800ef98u, 0x8800ef98u, 0x8800ef90u, life != 0);
    if (!life) {
        *out = stop(KI_CPU_AI_INTERRUPT_RETURN, 0x8800eb98u, local);
        return;
    }
    if (interrupt_boss_group(ctx, cycles, slot, self, opponent, view, local, out)) {
        return;
    }
    if (!ctx->self_hint) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800f02cu);
        *out = missing(0x8800f02cu, local);
        return;
    }
    KiCpuAiHint hint = *ctx->self_hint;
    ki_cpu_ai_cycles_span(cycles, 0x8800f02cu, 0x8800f038u, hint.delay ? 0x8800f038u : 0x8800f074u);
    uint32_t cancellation = 0;
    if (hint.delay) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f038u, 0x8800f044u,
                              hint.delay == 1 ? 0x8800f044u : 0x8800f070u);
        if (hint.delay == 1) {
            if (!read_field_60(ctx, 0x8800f044u, local, &cancellation, out)) {
                ki_cpu_ai_cycles_missing(cycles, 0x8800f044u);
                return;
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800f044u, 0x8800f050u,
                                  cancellation & 0x8000u ? 0x8800f070u : 0x8800f050u);
            if (!(cancellation & 0x8000u)) {
                ki_cpu_ai_cycles_span(cycles, 0x8800f050u, 0x8800f05cu,
                                      self->height ? 0x8800f074u : 0x8800f05cu);
            }
        }
        if (hint.delay != 1 || (cancellation & 0x8000u)) {
            ki_cpu_ai_cycles_span(cycles, 0x8800f070u, 0x8800f074u, 0x8800f074u);
        }
    }
    bool had_cooldown = hint.cooldown != 0;
    KiCpuAiHintDecision decision =
        ki_cpu_ai_hint_tick(&hint, &cancellation, (uint32_t)self->height);
    ctx->self_hint->category = hint.category;
    ctx->self_hint->delay = hint.delay;
    if (decision.replace) {
        if (!write_field_60(ctx, cancellation, 0x8800f064u, local, out)) {
            ki_cpu_ai_cycles_missing(cycles, 0x8800f064u);
            return;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800f05cu, 0x8800f070u, 0x8800f380u);
        *out = accept(decision.category, 250, local);
        return; /* D8 deliberately not published. */
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800f074u, 0x8800f080u,
                          had_cooldown ? 0x8800f080u : 0x8800f088u);
    if (had_cooldown) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f080u, 0x8800f088u, 0x8800f088u);
    }
    ctx->self_hint->cooldown = hint.cooldown;
    uint8_t cooldown = ctx->self_hint->cooldown; /* F088 is a distinct reread. */
    ki_cpu_ai_cycles_span(cycles, 0x8800f088u, 0x8800f094u, cooldown ? 0x8800f214u : 0x8800f094u);
    if (!cooldown &&
        interrupt_cooldown(ctx, cycles, slot, self, opponent, view, record, local, out)) {
        return;
    }
    local = record[5]; /* f214; T9 now timer, not the history cursor. */
    ki_cpu_ai_cycles_span(cycles, 0x8800f214u, 0x8800f220u, local ? 0x8800f3c8u : 0x8800f220u);
    if (local) {
        *out = stop(KI_CPU_AI_INTERRUPT_TIMED, 0x8800f3c8u, local);
        return;
    }
    local = word(record); /* f220 */
    if (local && cycles && cycles->extended_history) {
        ki_cpu_ai_cycles_span(cycles, 0x8800f220u, 0x8800f22cu, 0x8800f22cu);
    } else {
        profile_branch(cycles, 0x8800f220u, 0x8800f22cu, 0x8800f238u, 0x8800f224u, !local);
    }
    if (!local) {
        *out = stop(KI_CPU_AI_INTERRUPT_POLICY, 0x8800f238u, local);
        return;
    }
    uint8_t opcode;
    if (!read_byte(ctx, local, 0x8800f22cu, local, &opcode, out)) {
        return;
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800f22cu, 0x8800f238u, opcode ? 0x8800f390u : 0x8800f238u);
    *out = stop(opcode ? KI_CPU_AI_INTERRUPT_INITIAL : KI_CPU_AI_INTERRUPT_POLICY,
                opcode ? 0x8800f390u : 0x8800f238u, local);
    return;
}

KiCpuAiInterruptResult ki_cpu_ai_interrupt_evaluate_with_cycles(KiCpuAiInterruptContext *ctx,
                                                                KiCpuAiCycles *cycles) {
    KiCpuAiInterruptResult result;
    interrupt_evaluate(ctx, cycles, &result);
    return result;
}

KiCpuAiInterruptResult ki_cpu_ai_interrupt_evaluate(KiCpuAiInterruptContext *ctx) {
    KiCpuAiInterruptResult result;
    interrupt_evaluate(ctx, NULL, &result);
    return result;
}
