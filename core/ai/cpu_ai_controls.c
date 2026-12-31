/* Initial setup of the timed control opcodes, declared in cpu_ai_controls.h. */

#include "core/ai/cpu_ai_controls.h"
#include <assert.h>

static uint32_t cursor_word(const KiCpuAiVmRecord *record) {
    const uint8_t *b = record->bytes;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void store_word(KiCpuAiVmRecord *record, unsigned offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        record->bytes[offset + i] = (uint8_t)(value >> (i * 8));
    }
}

static bool read_byte(KiCpuAiControlsContext *context, uint32_t address, uint8_t *value,
                      uint32_t source, KiCpuAiControlsResult *failure) {
    if (context->read_byte && context->read_byte(context->read_context, address, value)) {
        return true;
    }
    ki_cpu_ai_cycles_missing(context->cycles, source);
    *failure = (KiCpuAiControlsResult){KI_CPU_AI_CONTROLS_UNSUPPORTED_READ, source, address};
    return false;
}

static bool random_word(KiCpuAiControlsContext *context, uint32_t *value, uint32_t source,
                        KiCpuAiControlsResult *failure) {
    if (!ki_cpu_ai_random_request(context->random, context->random_checked, context->random_context,
                                  value)) {
        ki_cpu_ai_cycles_missing(context->cycles, source);
        *failure = (KiCpuAiControlsResult){KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM, source, 0};
        return false;
    }
    return true;
}

static KiCpuAiControlsResult finish(KiCpuAiVmRecord *record, uint32_t cursor, uint32_t controls,
                                    uint8_t timer, bool clear_counters, KiCpuAiCycles *cycles) {
    if (clear_counters) {
        store_word(record, 0x14, 0); /* f8fc;35 bypasses this whole word store. */
    }
    store_word(record, 8, controls); /* f900 */
    record->bytes[5] = timer;        /* f908 jump delay slot */
    store_word(record, 0, cursor);   /* f3c4; stop before timed dispatch. */
    ki_cpu_ai_cycles_span(cycles,
                          !clear_counters                                   ? 0x8800f900u
                          : record->bytes[4] == 5 || record->bytes[4] == 36 ? 0x8800f8fcu
                                                                            : 0x8800f8f8u,
                          0x8800f90cu, 0x8800f3c4u);
    ki_cpu_ai_cycles_span(cycles, 0x8800f3c4u, 0x8800f3c8u, 0x8800f3c8u);
    return (KiCpuAiControlsResult){KI_CPU_AI_CONTROLS_READY, 0x8800f3c8u, 0};
}

KiCpuAiControlsResult ki_cpu_ai_controls_setup(KiCpuAiControlsContext *context) {
    assert(context && context->record && context->self);
    KiCpuAiVmRecord *record = context->record;
    uint32_t cursor = cursor_word(record);
    uint8_t opcode = record->bytes[4];
    KiCpuAiControlsResult failure;
    if (opcode == 35) {
        uint8_t first, timer, second;
        if (!read_byte(context, cursor + 2u, &first, 0x8800f780u, &failure) ||
            !read_byte(context, cursor + 1u, &timer, 0x8800f784u, &failure)) {
            return failure;
        }
        record->bytes[0x16] = first;
        if (!read_byte(context, cursor + 3u, &second, 0x8800f790u, &failure)) {
            return failure;
        }
        record->bytes[0x16] = second; /* Both source stores target the same byte. */
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f780u, 0x8800f7a0u, 0x8800f900u);
        return finish(record, cursor + 4u, 0, timer, false, context->cycles);
    }
    if (opcode == 5 || opcode == 36) {
        uint8_t timer;
        if (!read_byte(context, cursor + 1u, &timer, 0x8800f7a4u, &failure)) {
            return failure;
        }
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f7a0u, 0x8800f7b0u, 0x8800f8fcu);
        return finish(record, cursor + 2u, 0, timer, true, context->cycles);
    }

    unsigned mode;
    switch (opcode) {
    case 1:
    case 4:
    case 39:
        mode = 0;
        break;
    case 8:
    case 9:
    case 10:
        mode = 1;
        break;
    case 11:
    case 15:
        mode = 2;
        break;
    case 26:
        mode = 3;
        break;
    case 37:
    case 38:
        mode = 4;
        break;
    default:
        return (KiCpuAiControlsResult){KI_CPU_AI_CONTROLS_UNSUPPORTED_OPCODE, 0x8800f3bcu, 0};
    }
    uint8_t direction, last, duration;
    if (!read_byte(context, cursor + 1u, &direction, 0x8800f7c4u, &failure)) {
        return failure;
    }
    uint32_t controls = 0;
    if (mode) {
        uint32_t start = mode == 1   ? 0x8800f7b0u
                         : mode == 2 ? 0x8800f7b8u
                         : mode == 3 ? 0x8800f778u
                                     : 0x8800f770u;
        ki_cpu_ai_cycles_span(context->cycles, start, start + 8u, 0x8800f7c4u);
    }
    ki_cpu_ai_cycles_span(context->cycles, mode ? 0x8800f7c4u : 0x8800f7c0u, 0x8800f7d8u,
                          (direction & 3u) ? 0x8800f7d8u : 0x8800f800u);
    if (direction & 3u) {
        bool negative_selector = (direction & 2u) != 0;
        bool negative_facing = (context->self->facing & 0x80u) != 0;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f7d8u, 0x8800f7e4u,
                              negative_selector ? 0x8800f7e4u : 0x8800f7e8u);
        if (negative_selector) {
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f7e4u, 0x8800f7e8u, 0x8800f7e8u);
        }
        controls = 0x200;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f7e8u, 0x8800f7fcu,
                              negative_selector != negative_facing ? 0x8800f7fcu : 0x8800f800u);
        if (negative_selector != negative_facing) {
            controls ^= 0x300u;
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f7fcu, 0x8800f800u, 0x8800f800u);
        }
    }
    ki_cpu_ai_cycles_span(context->cycles, 0x8800f800u, 0x8800f80cu,
                          (direction & 4u) ? 0x8800f80cu : 0x8800f810u);
    if (direction & 4u) {
        controls |= 0x40u;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f80cu, 0x8800f810u, 0x8800f810u);
    }
    ki_cpu_ai_cycles_span(context->cycles, 0x8800f810u, 0x8800f81cu,
                          (direction & 8u) ? 0x8800f81cu : 0x8800f820u);
    if (direction & 8u) {
        controls |= 0x80u;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f81cu, 0x8800f820u, 0x8800f820u);
    }
    if (!read_byte(context, cursor + 3u, &last, 0x8800f820u, &failure) ||
        !read_byte(context, cursor + 2u, &duration, 0x8800f828u, &failure)) {
        return failure;
    }

    ki_cpu_ai_cycles_span(context->cycles, 0x8800f820u, 0x8800f82cu, 0x8800f878u);
    ki_cpu_ai_cycles_span(context->cycles, 0x8800f878u, 0x8800f884u,
                          mode == 3 ? 0x8800f884u : 0x8800f894u);
    uint32_t timer = duration;
    if (mode == 3) {
        uint32_t draw;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f884u, 0x8800f88cu, 0x88005bdcu);
        if (!random_word(context, &draw, 0x8800f884u, &failure)) {
            return failure;
        }
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f88cu, 0x8800f894u, 0x8800f894u);
        timer = ((uint32_t)duration & draw) + 2u;
    }
    record->bytes[0x0e] = last; /* f89c delay slot, before mode0's RNG. */
    if (mode == 2) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f894u, 0x8800f8a0u, 0x8800f90cu);
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f90cu, 0x8800f914u, 0x8800f8f8u);
    } else {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f894u, 0x8800f8a8u,
                              mode ? 0x8800f8f8u : 0x8800f8a8u);
    }
    if (mode == 2) {
        context->self->cooldown = last; /* f910 */
    } else if (mode == 0) {
        uint8_t mask = last;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f8a8u, 0x8800f8b0u,
                              mask == 0xff ? 0x8800f8b0u : 0x8800f8b8u);
        if (mask == 0xff) {
            mask = 1;
            controls += 1u;
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f8b0u, 0x8800f8b8u, 0x8800f8b8u);
        }
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f8b8u, 0x8800f8c0u,
                              mask ? 0x8800f8c0u : 0x8800f8f8u);
        if (mask) {
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f8c0u, 0x8800f8c8u, 0x88005bdcu);
            uint32_t draw;
            if (!random_word(context, &draw, 0x8800f8c0u, &failure)) {
                return failure;
            }
            uint32_t address = 0x8800f914u + (draw & 15u);
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f8c8u, 0x8800f8d8u, 0x8800f8d8u);
            uint8_t selected;
            do {
                if (!read_byte(context, address, &selected, 0x8800f8d8u, &failure)) {
                    return failure;
                }
                ++address;
                selected &= mask;
                ki_cpu_ai_cycles_span(context->cycles, 0x8800f8d8u, 0x8800f8ecu,
                                      selected ? 0x8800f8ecu : 0x8800f8d8u);
            } while (!selected);
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f8ecu, 0x8800f8f8u, 0x8800f8f8u);
            controls += (uint32_t)selected << 16;
        }
    }
    return finish(record, cursor + 4u, controls, (uint8_t)timer, true, context->cycles);
}
