/* Strategy selection and score maintenance over the shared selector state,
 * declared in cpu_ai_selector.h. */

#include "core/ai/cpu_ai_selector.h"
#include <assert.h>
#include <stddef.h>

#define BASE UINT32_C(0x88089f18)
#define POINTER 0x668u
#define WINDOW 0x66cu
#define AGE 0x66eu

static KiCpuAiSelectorResult failure(KiCpuAiSelectorStatus status, uint32_t source,
                                     uint32_t address) {
    return (KiCpuAiSelectorResult){status, 0, source, address};
}

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

static int signed_byte(uint8_t value) {
    return value < 128 ? (int)value : (int)value - 256;
}

static bool read_value(KiCpuAiSelectorContext *ctx, uint32_t address, unsigned width,
                       uint32_t source, uint32_t *value, KiCpuAiSelectorResult *error) {
    uint32_t result = 0;
    for (unsigned i = 0; i < width; ++i) {
        uint8_t byte;
        if (!ctx->read_byte || !ctx->read_byte(ctx->read_context, address + i, &byte)) {
            ki_cpu_ai_cycles_missing(ctx->cycles, source);
            *error = failure(KI_CPU_AI_SELECTOR_UNSUPPORTED_READ, source, address + i);
            return false;
        }
        result |= (uint32_t)byte << (8u * i);
    }
    *value = result;
    return true;
}

static uint8_t *state_byte(KiCpuAiSelectorState *state, uint32_t address, uint32_t source,
                           KiCpuAiSelectorResult *error) {
    uint32_t offset = address - BASE;
    if (offset >= sizeof(state->bytes)) {
        *error = failure(KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE, source, address);
        return NULL;
    }
    return &state->bytes[offset];
}

static bool random_index(KiCpuAiSelectorContext *ctx, uint32_t count, uint32_t source,
                         uint32_t *index, KiCpuAiSelectorResult *error) {
    uint32_t draw;
    if (!ki_cpu_ai_random_request(ctx->random, ctx->random_checked, ctx->random_context, &draw)) {
        ki_cpu_ai_cycles_missing(ctx->cycles, source);
        *error = failure(KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM, source, 0);
        return false;
    }
    if (source == 0x8800f598u) {
        ki_cpu_ai_cycles_divu(ctx->cycles, 0x8800f5a0u);
    } else if (source == 0x8800f564u) {
        /* Adaptive DIVU at F56C, independently timed through the next controls draw. */
        ki_cpu_ai_cycles_charge(ctx->cycles, 0x8800f56cu, 0x8800f570u, 0x8800f570u, 35);
    } else if (source == 0x8800f4ecu) {
        ki_cpu_ai_cycles_charge(ctx->cycles, 0x8800f4f4u, 0x8800f4f8u, 0x8800f4f8u, 35);
    } else {
        ki_cpu_ai_cycles_missing(ctx->cycles, source + 8u);
    }
    *index = draw % count;
    if (source == 0x8800f598u) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f5a4u, 0x8800f5b0u, 0x8800f5b0u);
    }
    return true;
}

KiCpuAiSelectorResult ki_cpu_ai_select(KiCpuAiSelectorContext *ctx) {
    assert(ctx && ctx->record && ctx->shared);
    uint32_t category = ctx->category;
    ctx->record->bytes[0x18] = (uint8_t)category;
    ctx->record->bytes[0x19] = (uint8_t)(category >> 8);
    ctx->record->bytes[0x1a] = (uint8_t)category;
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f400u, 0x8800f42cu,
                          category == 40 ? 0x8800f42cu : 0x8800f438u);
    if (category == 40) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f42cu, 0x8800f438u, 0x8800f620u);
        return (KiCpuAiSelectorResult){KI_CPU_AI_SELECTOR_OK, 0x88034f34u, 0, 0};
    }

    KiCpuAiSelectorResult error;
    uint32_t root, list, count, index = 0, script;
    if (!read_value(ctx, 0x88033d9cu + (uint32_t)ctx->original_character * 4u, 4, 0x8800f44cu,
                    &root, &error) ||
        !read_value(ctx, root + (category << 2), 4, 0x8800f460u, &list, &error) ||
        !read_value(ctx, list, 2, 0x8800f468u, &count, &error)) {
        return error;
    }
    if (!count) {
        ki_cpu_ai_cycles_missing(ctx->cycles, 0x8800f468u);
        return failure(KI_CPU_AI_SELECTOR_UNSUPPORTED_COUNT, 0x8800f468u, list);
    }

    /* SLTI is signed32, whereas address shifts and RNG modulo use low32. */
    bool adaptive = category >= 3 && !(category & UINT32_C(0x80000000));
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f438u, 0x8800f46cu,
                          adaptive ? 0x8800f46cu : 0x8800f598u);
    uint32_t records = BASE + (category << 5);
    if (adaptive) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f46cu, 0x8800f488u, 0x8800f488u);
        bool unused = false, accepted = false;
        int best = -1000;
        for (uint32_t i = 0; i < count; ++i) {
            uint8_t *packed = state_byte(ctx->shared, records + i * 2u + 1u, 0x8800f488u, &error);
            if (!packed) {
                ki_cpu_ai_cycles_missing(ctx->cycles, 0x8800f488u);
                return error;
            }
            unsigned uses = *packed >> 4;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f488u, 0x8800f498u,
                                  !uses ? 0x8800f54cu : 0x8800f498u);
            if (!uses) {
                unused = true;
                break;
            }
            if (ctx->cycles && !ctx->cycles->extended_history) {
                ki_cpu_ai_cycles_missing(ctx->cycles, 0x8800f498u);
            }
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f498u, 0x8800f4a4u, 0x8800f4a4u);
            uint8_t *score = state_byte(ctx->shared, records + i * 2u, 0x8800f4a4u, &error);
            if (!score) {
                return error;
            }
            int average = signed_byte(*score) / (int)uses;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f4a4u, 0x8800f4a8u, 0x8800f4a8u);
            ki_cpu_ai_cycles_charge(ctx->cycles, 0x8800f4a8u, 0x8800f4acu, 0x8800f4acu, 35);
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f4acu, 0x8800f4c4u,
                                  average >= best ? 0x8800f4c4u : 0x8800f4c8u);
            if (average >= best) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f4c4u, 0x8800f4c8u, 0x8800f4c8u);
                best = average;
            }
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f4c8u, 0x8800f4d4u,
                                  i + 1 < count ? 0x8800f488u : 0x8800f4d4u);
        }
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            if (unused && !attempt) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f54cu, 0x8800f56cu, 0x88005bdcu);
            } else if (unused) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f564u, 0x8800f56cu, 0x88005bdcu);
            } else {
                ki_cpu_ai_cycles_span(ctx->cycles, attempt ? 0x8800f4ecu : 0x8800f4d4u, 0x8800f4f4u,
                                      0x88005bdcu);
            }
            if (!random_index(ctx, count, unused ? 0x8800f564u : 0x8800f4ecu, &index, &error)) {
                return error;
            }
            uint32_t address = records + index * 2u;
            uint8_t *packed =
                state_byte(ctx->shared, address + 1u, unused ? 0x8800f57cu : 0x8800f504u, &error);
            if (!packed) {
                return error;
            }
            unsigned uses = *packed >> 4;
            if (unused) {
                accepted = uses == 0;
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f570u, 0x8800f58cu,
                                      accepted ? 0x8800f5b0u : 0x8800f58cu);
                if (!accepted) {
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f58cu, 0x8800f598u,
                                          attempt == 99 ? 0x8800f598u : 0x8800f564u);
                    if (attempt == 99) {
                        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f598u, 0x8800f5a0u, 0x88005bdcu);
                    }
                }
            } else {
                int average = 0;
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f4f8u, 0x8800f514u,
                                      uses ? 0x8800f514u : 0x8800f528u);
                if (uses) {
                    uint8_t *score = state_byte(ctx->shared, address, 0x8800f514u, &error);
                    if (!score) {
                        return error;
                    }
                    average = signed_byte(*score) / (int)uses;
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f514u, 0x8800f518u, 0x8800f518u);
                    ki_cpu_ai_cycles_charge(ctx->cycles, 0x8800f518u, 0x8800f51cu, 0x8800f51cu, 35);
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f51cu, 0x8800f528u, 0x8800f528u);
                }
                accepted = average - best + 3 >= 0;
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f528u, 0x8800f538u,
                                      accepted ? 0x8800f5b0u : 0x8800f538u);
                if (!accepted) {
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f538u, 0x8800f544u,
                                          attempt == 99 ? 0x8800f544u : 0x8800f4ecu);
                    if (attempt == 99) {
                        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f544u, 0x8800f54cu, 0x8800f598u);
                        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f598u, 0x8800f5a0u, 0x88005bdcu);
                    }
                }
            }
            if (accepted) {
                break;
            }
        }
        if (!accepted && !random_index(ctx, count, 0x8800f598u, &index, &error)) {
            return error;
        }
    } else {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f598u, 0x8800f5a0u, 0x88005bdcu);
        if (!random_index(ctx, count, 0x8800f598u, &index, &error)) {
            return error;
        }
    }

    /* f5c4 delay-slot script load precedes every feedback/stat publication. */
    if (!read_value(ctx, list + 4u + index * 4u, 4, 0x8800f5c4u, &script, &error)) {
        return error;
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f5b0u, 0x8800f5c8u,
                          adaptive ? 0x8800f5c8u : 0x8800f620u);
    if (adaptive) {
        uint32_t address = records + index * 2u;
        put_word(ctx->shared->bytes + POINTER, address);
        ctx->shared->bytes[WINDOW] = 170;
        uint8_t *packed = state_byte(ctx->shared, address + 1u, 0x8800f5f0u, &error);
        if (!packed) {
            return error;
        }
        unsigned next = (unsigned)*packed + 16u;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f5c8u, 0x8800f604u,
                              next >= 256 ? 0x8800f604u : 0x8800f614u);
        if (next >= 256) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f604u, 0x8800f614u, 0x8800f614u);
            uint8_t *score = state_byte(ctx->shared, address, 0x8800f604u, &error);
            if (!score) {
                return error;
            }
            int value = signed_byte(*score);
            *score = (uint8_t)(value >= 0 ? value / 2 : -((-value + 1) / 2));
            next = 0x80;
        }
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f614u, 0x8800f620u, 0x8800f620u);
        *packed = (uint8_t)((next & 0xf0u) + 12u);
    }
    return (KiCpuAiSelectorResult){KI_CPU_AI_SELECTOR_OK, script, 0, 0};
}

KiCpuAiSelectorResult ki_cpu_ai_selector_maintain_with_cycles(KiCpuAiSelectorState *shared,
                                                              uint8_t self_flags,
                                                              uint8_t opponent_flags,
                                                              KiCpuAiCycles *cycles) {
    assert(shared);
    uint8_t *bytes = shared->bytes;
    unsigned age = ((unsigned)bytes[AGE] | ((unsigned)bytes[AGE + 1] << 8)) + 1u;
    bytes[AGE] = (uint8_t)age;
    bytes[AGE + 1] = (uint8_t)(age >> 8);
    bool aging = !(age & 63u);
    ki_cpu_ai_cycles_span(cycles, 0x8800ec84u, 0x8800eca4u, aging ? 0x8800eca4u : 0x8800ecf8u);
    if (aging) {
        ki_cpu_ai_cycles_span(cycles, 0x8800eca4u, 0x8800ecb0u, 0x8800ecb0u);
        for (unsigned offset = 0x20; offset < 0x660; offset += 2) {
            unsigned packed = bytes[offset + 1];
            ki_cpu_ai_cycles_span(cycles, 0x8800ecb0u, 0x8800ecc0u,
                                  (packed & 15u) ? 0x8800ecc0u : 0x8800ecccu);
            if (packed & 15u) {
                bytes[offset + 1] = (uint8_t)(packed - 1u); /* ECC8 jump delay. */
                ki_cpu_ai_cycles_span(cycles, 0x8800ecc0u, 0x8800ecccu, 0x8800ececu);
            } else {
                int value = signed_byte(bytes[offset]);
                ki_cpu_ai_cycles_span(cycles, 0x8800ecccu, 0x8800ecd8u,
                                      value ? 0x8800ecd8u : 0x8800ececu);
                if (value) {
                    bool positive = value > 0;
                    ki_cpu_ai_cycles_span(cycles, 0x8800ecd8u, 0x8800ece4u,
                                          positive ? 0x8800ece8u : 0x8800ece4u);
                    if (!positive) {
                        ki_cpu_ai_cycles_span(cycles, 0x8800ece4u, 0x8800ece8u, 0x8800ece8u);
                    }
                    bytes[offset] = (uint8_t)(positive ? value - 1 : value + 1);
                    ki_cpu_ai_cycles_span(cycles, 0x8800ece8u, 0x8800ececu, 0x8800ececu);
                }
            }
            ki_cpu_ai_cycles_span(cycles, 0x8800ececu, 0x8800ecf8u,
                                  offset + 2u < 0x660u ? 0x8800ecb0u : 0x8800ecf8u);
        }
    }
    uint32_t pointer = word(bytes + POINTER);
    ki_cpu_ai_cycles_span(cycles, 0x8800ecf8u, 0x8800ed08u, pointer ? 0x8800ed08u : 0x8800ed64u);
    if (pointer) {
        int remaining = (int)bytes[WINDOW] - 1;
        ki_cpu_ai_cycles_span(cycles, 0x8800ed08u, 0x8800ed1cu,
                              remaining < 0 ? 0x8800ed1cu : 0x8800ed24u);
        if (remaining < 0) {
            put_word(bytes + POINTER, 0); /* ED20 jump delay. */
            ki_cpu_ai_cycles_span(cycles, 0x8800ed1cu, 0x8800ed24u, 0x8800ed64u);
        } else {
            bytes[WINDOW] = (uint8_t)remaining;
            /* The window store and the opponent flag read come before the
             * target read. A target outside the state is not charged ED30. */
            ki_cpu_ai_cycles_span(cycles, 0x8800ed24u, 0x8800ed30u, 0x8800ed30u);
            KiCpuAiSelectorResult error;
            uint8_t *score = state_byte(shared, pointer, 0x8800ed30u, &error);
            if (!score) {
                ki_cpu_ai_cycles_missing(cycles, 0x8800ed30u);
                return error;
            }
            unsigned value = *score; /* Source LBU, then byte-store wrapping. */
            bool opponent_hit = (opponent_flags & 0x20u) != 0;
            ki_cpu_ai_cycles_span(cycles, 0x8800ed30u, 0x8800ed40u,
                                  opponent_hit ? 0x8800ed40u : 0x8800ed48u);
            if (opponent_hit) {
                put_word(bytes + POINTER, 0);
                value += 8u;
                ki_cpu_ai_cycles_span(cycles, 0x8800ed40u, 0x8800ed48u, 0x8800ed48u);
            }
            bool self_hit = (self_flags & 0x20u) != 0;
            ki_cpu_ai_cycles_span(cycles, 0x8800ed48u, 0x8800ed58u,
                                  self_hit ? 0x8800ed58u : 0x8800ed60u);
            if (self_hit) {
                put_word(bytes + POINTER, 0);
                value -= 8u;
                ki_cpu_ai_cycles_span(cycles, 0x8800ed58u, 0x8800ed60u, 0x8800ed60u);
            }
            *score = (uint8_t)value;
            ki_cpu_ai_cycles_span(cycles, 0x8800ed60u, 0x8800ed64u, 0x8800ed64u);
        }
    }
    return (KiCpuAiSelectorResult){KI_CPU_AI_SELECTOR_OK, 0, 0, 0};
}

KiCpuAiSelectorResult ki_cpu_ai_selector_maintain(KiCpuAiSelectorState *shared, uint8_t self_flags,
                                                  uint8_t opponent_flags) {
    return ki_cpu_ai_selector_maintain_with_cycles(shared, self_flags, opponent_flags, NULL);
}
