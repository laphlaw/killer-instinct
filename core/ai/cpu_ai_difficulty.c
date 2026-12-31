/* CPU difficulty routines declared in cpu_ai_difficulty.h. */

#include "core/ai/cpu_ai_difficulty.h"
#include <assert.h>

static KiCpuAiDifficultyResult result(KiCpuAiDifficultyStatus status, uint32_t source,
                                      uint32_t address) {
    return (KiCpuAiDifficultyResult){status, source, address};
}

static int32_t signed_byte(uint8_t byte) {
    return byte < 128u ? (int32_t)byte : (int32_t)byte - 256;
}

static bool borrowed(const uint8_t *owner, uint32_t source, uint32_t address, uint8_t *value,
                     KiCpuAiDifficultyResult *error) {
    if (!owner) {
        *error = result(KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, source, address);
        return false;
    }
    *value = *owner;
    return true;
}

static bool table(KiCpuAiDifficultyContext *ctx, uint32_t source, uint32_t address, uint8_t *value,
                  KiCpuAiDifficultyResult *error) {
    if (!ctx->read_byte || !ctx->read_byte(ctx->read_context, address, value)) {
        *error = result(KI_CPU_AI_DIFFICULTY_UNSUPPORTED_READ, source, address);
        return false;
    }
    return true;
}

void ki_cpu_ai_difficulty_validate_operator(uint32_t *operator_word) {
    assert(operator_word);
    /* The arcade tests BLTZ and SLTI 5. Negative words are also above 4
     * unsigned, so one unsigned test covers both without a signed cast. */
    if (*operator_word >= KI_ARCADE_DIFFICULTY_COUNT) {
        *operator_word = KI_ARCADE_DIFFICULTY_MEDIUM;
    }
}

KiCpuAiDifficultyResult ki_cpu_ai_difficulty_advance_progression(const uint32_t *mode_word,
                                                                 uint32_t *progression_word,
                                                                 uint8_t *entry_byte) {
    if (!mode_word) {
        return result(KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0x88022e78u, 0x8808f3acu);
    }
    uint32_t mode = *mode_word;
    if (!entry_byte) {
        return result(KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0x88022e80u, 0x8808f3e2u);
    }
    *entry_byte = 0;
    if (mode != 1u) {
        return result(KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE, 0x88022eb8u, 0);
    }
    if (!progression_word) {
        return result(KI_CPU_AI_DIFFICULTY_UNSUPPORTED_CONTEXT, 0x88022e94u, 0x8808f3e4u);
    }
    uint32_t next = *progression_word + 1u;
    /* ADDIU wraps to 32 bits, then SLTI 11 compares signed, so negative
     * values also continue. Done unsigned to avoid signed overflow. */
    if (next >= 11u && next < 0x80000000u) {
        return result(KI_CPU_AI_DIFFICULTY_PROGRESSION_TERMINAL, 0x8802be1cu, 0);
    }
    *progression_word = next;
    return result(KI_CPU_AI_DIFFICULTY_PROGRESSION_CONTINUE, 0x88022eb8u, 0);
}

KiCpuAiDifficultyResult ki_cpu_ai_difficulty_derive(KiCpuAiDifficultyContext *ctx) {
    assert(ctx && ctx->state);
    KiCpuAiDifficultyResult error;
    uint8_t progression, setting, byte;
    if (!borrowed(ctx->progression_low, 0x8800053cu, 0x8808f3e4u, &progression, &error)) {
        return error;
    }
    if (progression >= 15u) {
        progression = 15; /* 00548/00558; local only. */
    }
    if (!borrowed(ctx->operator_low, 0x880005b0u, 0x8803a168u, &setting, &error)) {
        return error;
    }
    if (setting >= KI_ARCADE_DIFFICULTY_COUNT) {
        setting = KI_ARCADE_DIFFICULTY_COUNT - 1;
    }
    uint32_t row = 0x8800055cu + (uint32_t)setting * 16u;
    if (!table(ctx, 0x880005d8u, row + 14u, &byte, &error)) {
        return error;
    }
    int32_t lower = signed_byte(byte);
    int32_t adjustment = signed_byte(ctx->state->adjustment); /* 005dc */
    if (adjustment < lower) {
        adjustment = lower;
    }
    if (!table(ctx, 0x880005f0u, row + 15u, &byte, &error)) {
        return error;
    }
    int32_t upper = signed_byte(byte);
    if (adjustment > upper) {
        adjustment = upper;
    }
    ctx->state->adjustment = (uint8_t)adjustment; /* 00608 */
    if (!table(ctx, 0x88000614u, row + progression, &byte, &error)) {
        return error;
    }
    if (!progression) {
        ctx->state->adjustment = 0; /* 0061c, after base read. */
    }
    int32_t level = (int32_t)byte + signed_byte(ctx->state->adjustment); /* 00624 */
    if (level <= 0) {
        level = 1;
    }
    if (level >= 60) {
        if (!borrowed(ctx->cpu_p2, 0x88000650u, 0x8808f5f7u, &byte, &error)) {
            return error;
        }
        if (byte) {
            ctx->state->special_actor = 0x8808bc00u; /* 00680; P2 priority. */
        } else {
            if (!borrowed(ctx->cpu_p1, 0x88000668u, 0x8808f5f3u, &byte, &error)) {
                return error;
            }
            if (byte) {
                ctx->state->special_actor = 0x8808bd00u;
            }
        }
    }
    if (level >= 51) {
        level = 50;
    }
    ctx->state->effective_level = (uint8_t)level; /* 00690, JAL delay. */
    return result(KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED, 0x8800e188u, 0);
}

KiCpuAiDifficultyResult ki_cpu_ai_difficulty_adjust_result(KiCpuAiDifficultyContext *ctx,
                                                           uint32_t result_a1) {
    assert(ctx && ctx->state);
    KiCpuAiDifficultyResult error;
    uint8_t winner, loser, progression;
    if (!borrowed(ctx->cpu_p1, 0x880070bcu, 0x8808f5f3u, &winner, &error)) {
        return error;
    }
    if (!borrowed(ctx->cpu_p2, 0x880070c0u, 0x8808f5f7u, &loser, &error)) {
        return error;
    }
    int32_t adjustment = signed_byte(ctx->state->adjustment); /* 070c8 delay. */
    if (result_a1 != 1u) {
        uint8_t swap = winner;
        winner = loser;
        loser = swap;
    }
    if (loser) {
        adjustment += 5; /* 07108; no progression read. */
        if (adjustment < 0) {
            adjustment = 0;
        }
    } else if (winner) {
        if (!borrowed(ctx->progression_low, 0x880070ecu, 0x8808f3e4u, &progression, &error)) {
            return error;
        }
        --adjustment;
        if (progression < 9u) {
            adjustment -= 3; /* 07104 jump delay. */
        }
    } else {
        return result(KI_CPU_AI_DIFFICULTY_RESET_REQUIRED, 0x88000294u, 0);
    }
    ctx->state->adjustment = (uint8_t)adjustment; /* 0711c, modulo 256. */
    return result(KI_CPU_AI_DIFFICULTY_RESET_REQUIRED, 0x88000294u, 0);
}

KiCpuAiDifficultyResult ki_cpu_ai_difficulty_adjust_slots(KiCpuAiDifficultyState *state,
                                                          uint8_t progression, unsigned cpu_mask,
                                                          uint32_t result_a1) {
    uint8_t p1 = (cpu_mask & 1u) ? 16 : 0;
    uint8_t p2 = (cpu_mask & 2u) ? 16 : 0;
    KiCpuAiDifficultyContext ctx = {
        .state = state, .progression_low = &progression, .cpu_p1 = &p1, .cpu_p2 = &p2};
    return ki_cpu_ai_difficulty_adjust_result(&ctx, result_a1);
}
