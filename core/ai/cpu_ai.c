/* The arcade RNG step and the hint producers declared in cpu_ai.h: table
 * setup, attack hints, opcode 60 hints, the reaction hint and the hint
 * countdowns. */

#include "core/ai/cpu_ai.h"
#include <assert.h>
#include <stddef.h>

uint32_t ki_cpu_ai_random_mix(uint32_t shared_state, uint32_t actual_count) {
    /* The arcade shifts and stores a 32-bit word, so only the low 32 bits count. */
    return shared_state ^ (shared_state >> 9) ^ (shared_state << 23) ^ actual_count;
}

uint32_t ki_cpu_ai_random_advance(uint32_t *shared_state, uint32_t actual_count) {
    assert(shared_state);
    *shared_state = ki_cpu_ai_random_mix(*shared_state, actual_count);
    return *shared_state;
}

void ki_cpu_ai_hints_initialize(KiCpuAiHints *hints, uint8_t effective_level) {
    assert(hints);
    unsigned chance = 5u * effective_level + 5u;
    if (chance > 255u) {
        chance = 255u;
    }
    for (unsigned i = 0; i < 64; ++i) {
        hints->chance[i] = (uint8_t)chance;
        hints->delay[i] = (uint8_t)(59u - effective_level);
    }
}

bool ki_cpu_ai_hint_action(KiCpuAiHints *hints, KiCpuAiHintActor actors[2], unsigned source_slot,
                           uint8_t descriptor_category, uint8_t result_owner, KiCpuAiRandom random,
                           void *context) {
    assert(hints && actors && source_slot < 2 && random);
    return ki_cpu_ai_hint_action_to(hints, &actors[1u - source_slot].hint,
                                    actors[source_slot].character, descriptor_category,
                                    result_owner, random, context);
}

static KiCpuAiHintResult hint_action_to(KiCpuAiHints *hints, KiCpuAiHint *opponent,
                                        uint8_t source_character, uint8_t descriptor_category,
                                        uint8_t result_owner, KiCpuAiRandom random,
                                        KiCpuAiRandomChecked random_checked, void *context) {
    assert(hints && opponent);
    if (!descriptor_category || descriptor_category >= 40 || source_character < 3 || result_owner) {
        return (KiCpuAiHintResult){KI_CPU_AI_HINT_GUARDED, false, 0};
    }

    uint32_t draw;
    if (!ki_cpu_ai_random_request(random, random_checked, context, &draw)) {
        return (KiCpuAiHintResult){KI_CPU_AI_HINT_UNSUPPORTED_RANDOM, false, 0x88006484u};
    }
    draw &= 255u;
    unsigned chance = hints->chance[descriptor_category];
    bool publish = draw <= chance;
    if (publish) {
        unsigned delay = hints->delay[descriptor_category];
        opponent->category = descriptor_category;
        opponent->delay = (uint8_t)delay;
        hints->delay[descriptor_category] = (uint8_t)(delay - (delay >> 3));
    }
    chance += ((256u - chance) >> 3) + 4u;
    hints->chance[descriptor_category] = (uint8_t)(chance < 256u ? chance : 255u);
    return (KiCpuAiHintResult){KI_CPU_AI_HINT_COMPLETE, publish, 0};
}

bool ki_cpu_ai_hint_action_to(KiCpuAiHints *hints, KiCpuAiHint *opponent, uint8_t source_character,
                              uint8_t category, uint8_t mode, KiCpuAiRandom random, void *context) {
    assert(hints && opponent && random);
    return hint_action_to(hints, opponent, source_character, category, mode, random, NULL, context)
        .published;
}

KiCpuAiHintResult ki_cpu_ai_hint_action_to_checked(KiCpuAiHints *hints, KiCpuAiHint *opponent,
                                                   uint8_t source_character, uint8_t category,
                                                   uint8_t mode, KiCpuAiRandomChecked random,
                                                   void *context) {
    return hint_action_to(hints, opponent, source_character, category, mode, NULL, random, context);
}

KiCpuAiHintResult ki_cpu_ai_hint_action_checked(KiCpuAiHints *hints, KiCpuAiHintActor actors[2],
                                                unsigned slot, uint8_t category, uint8_t mode,
                                                KiCpuAiRandomChecked random, void *context) {
    assert(hints && actors && slot < 2);
    return ki_cpu_ai_hint_action_to_checked(hints, &actors[1u - slot].hint, actors[slot].character,
                                            category, mode, random, context);
}

static KiCpuAiHintOpcode60Result hint_opcode60(KiCpuAiHints *hints, KiCpuAiHint *opponent_hint,
                                               uint32_t fighter_pc, KiCpuAiHintReadByte read_byte,
                                               void *read_context, KiCpuAiRandom random,
                                               KiCpuAiRandomChecked random_checked,
                                               void *random_context) {
    assert(hints && opponent_hint);
    KiCpuAiHintOpcode60Result result = {KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_RANDOM, false, 0,
                                        0x880079bcu, 0};
    uint32_t draw; /* The draw at 79bc comes before the operand read at 79c4. */
    if (!ki_cpu_ai_random_request(random, random_checked, random_context, &draw)) {
        return result;
    }
    uint8_t category;
    result.status = KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_READ;
    result.source_address = 0x880079c4u;
    result.read_address = fighter_pc + 2u;
    if (!read_byte || !read_byte(read_context, result.read_address, &category)) {
        return result;
    }
    if (category < 11) {
        result.source_address = 0x880079e8u;
        result.read_address = 0x880353d3u + category;
        if (!read_byte(read_context, result.read_address, &category)) {
            return result;
        }
    }
    result.category = category;
    if (category >= 64) {
        result.status = KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_CATEGORY;
        result.source_address = 0x880079f8u;
        result.read_address = 0x8808a588u + category;
        return result; /* The arcade does not check; it would read past the table. */
    }

    unsigned chance = hints->chance[category]; /* 79f8: unsigned byte. */
    result.published = (draw & 255u) <= chance;
    if (result.published) {
        opponent_hint->category = category; /* 7a1c, before the delay load at 7a20. */
        unsigned delay = hints->delay[category];
        opponent_hint->delay = (uint8_t)delay;
        hints->delay[category] = (uint8_t)(delay - (delay >> 3));
    }
    chance = hints->chance[category]; /* 7a34 reloads it on either outcome. */
    chance += ((256u - chance) >> 3) + 4u;
    hints->chance[category] = (uint8_t)(chance < 256u ? chance : 255u); /* 7a60. */
    result.status = KI_CPU_AI_HINT_OPCODE60_COMPLETE;
    result.source_address = 0x880067a4u;
    result.read_address = 0;
    return result;
}

KiCpuAiHintOpcode60Result ki_cpu_ai_hint_opcode60(KiCpuAiHints *hints, KiCpuAiHint *opponent,
                                                  uint32_t pc, KiCpuAiHintReadByte read,
                                                  void *read_context, KiCpuAiRandom random,
                                                  void *context) {
    return hint_opcode60(hints, opponent, pc, read, read_context, random, NULL, context);
}

KiCpuAiHintOpcode60Result
ki_cpu_ai_hint_opcode60_checked(KiCpuAiHints *hints, KiCpuAiHint *opponent, uint32_t pc,
                                KiCpuAiHintReadByte read, void *read_context,
                                KiCpuAiRandomChecked random, void *context) {
    return hint_opcode60(hints, opponent, pc, read, read_context, NULL, random, context);
}

static KiCpuAiHintResult hint_reaction(KiCpuAiHintActor actors[2], unsigned source_slot,
                                       uint8_t effective_level,
                                       uint8_t mode_625e /* meaning unknown */,
                                       KiCpuAiRandom random, KiCpuAiRandomChecked random_checked,
                                       void *context) {
    assert(actors && source_slot < 2);
    KiCpuAiHintActor *source = &actors[source_slot];
    KiCpuAiHintActor *opponent = &actors[1u - source_slot];
    uint8_t category = 0x27;
    uint32_t draw;
    if (!ki_cpu_ai_random_request(random, random_checked, context, &draw)) {
        return (KiCpuAiHintResult){KI_CPU_AI_HINT_UNSUPPORTED_RANDOM, false, 0x880072a4u};
    }
    draw &= 7u;
    if (!draw && !mode_625e && source->character != 11 && opponent->character != 11 &&
        source->danger) {
        category = 0x28;
    }
    opponent->hint.category = category;
    opponent->hint.delay = (uint8_t)((effective_level ^ 0x3fu) + 0x14u);
    source->flags &= 0xefu;
    source->finish = 1;
    source->reaction = 1;
    source->stun_cooldown = 0xb4;
    return (KiCpuAiHintResult){KI_CPU_AI_HINT_COMPLETE, true, 0};
}

void ki_cpu_ai_hint_reaction(KiCpuAiHintActor actors[2], unsigned slot, uint8_t level, uint8_t mode,
                             KiCpuAiRandom random, void *context) {
    assert(actors && slot < 2 && random);
    (void)hint_reaction(actors, slot, level, mode, random, NULL, context);
}

KiCpuAiHintResult ki_cpu_ai_hint_reaction_checked(KiCpuAiHintActor actors[2], unsigned slot,
                                                  uint8_t level, uint8_t mode,
                                                  KiCpuAiRandomChecked random, void *context) {
    return hint_reaction(actors, slot, level, mode, NULL, random, context);
}

KiCpuAiHintDecision ki_cpu_ai_hint_tick(KiCpuAiHint *hint, uint32_t *cancel, uint32_t height) {
    assert(hint && cancel);
    KiCpuAiHintDecision decision = {false, 0};
    if (hint->delay) {
        uint8_t remaining = (uint8_t)(hint->delay - 1u);
        if (remaining || (*cancel & 0x8000u)) {
            hint->delay = remaining;
        } else if (!height) {
            decision.replace = true;
            decision.category = hint->category;
            hint->category = hint->delay = 0;
            *cancel = 0;
            hint->cooldown = 0xfa;
            return decision;
        }
        /* While +0x98 is nonzero (airborne), D7 stays 1 until a later call. */
    }
    if (hint->cooldown) {
        --hint->cooldown;
    }
    return decision;
}

void ki_cpu_ai_hint_reaction_tick(KiCpuAiHint *hint, uint8_t flags) {
    assert(hint);
    if (flags & 0x20u) {
        hint->category = hint->delay = 0;
    } else if (hint->delay > 1) {
        --hint->delay;
    }
}
