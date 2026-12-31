/* Direct-action opcodes 6 and 12 and the face-the-opponent helper declared in
 * cpu_ai_vm.h. */

#include "core/ai/cpu_ai_vm.h"
#include <assert.h>
#include <stddef.h>

static uint32_t record_cursor(const KiCpuAiVmRecord *record) {
    const uint8_t *b = record->bytes;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void store_cursor(KiCpuAiVmRecord *record, uint32_t cursor) {
    for (unsigned i = 0; i < 4; ++i) {
        record->bytes[i] = (uint8_t)(cursor >> (i * 8));
    }
}

static KiCpuAiVmResult result(KiCpuAiVmStatus status, uint32_t source) {
    return (KiCpuAiVmResult){status, source, 0};
}

static bool read_byte(KiCpuAiVmDirectContext *context, uint32_t address, uint8_t *value,
                      uint32_t source, KiCpuAiVmResult *failure) {
    if (context->read_byte && context->read_byte(context->read_context, address, value)) {
        return true;
    }
    *failure = (KiCpuAiVmResult){KI_CPU_AI_VM_UNSUPPORTED_READ, source, address};
    return false;
}

static bool read_word(KiCpuAiVmDirectContext *context, uint32_t address, uint32_t *value,
                      uint32_t source, KiCpuAiVmResult *failure) {
    uint32_t word = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t byte;
        if (!read_byte(context, address + i, &byte, source, failure)) {
            return false;
        }
        word |= (uint32_t)byte << (i * 8);
    }
    *value = word;
    return true;
}

void ki_cpu_ai_vm_facing_cycles(const KiCpuAiVmDirectContext *vm, KiCpuAiCycles *cycles,
                                uint32_t resume) {
    bool high = vm->actors[1 - vm->self_slot].height >= 0x1000;
    bool skip = high && vm->globals.distance < 0xb00;
    ki_cpu_ai_cycles_span(cycles, 0x880058a0u, 0x880058b0u,
                          vm->self_slot ? 0x880058b4u : 0x880058b0u);
    if (!vm->self_slot) {
        ki_cpu_ai_cycles_span(cycles, 0x880058b0u, 0x880058b4u, 0x880058b4u);
    }
    ki_cpu_ai_cycles_span(cycles, 0x880058b4u, 0x880058c4u, high ? 0x880058c4u : 0x880058d8u);
    if (high) {
        ki_cpu_ai_cycles_span(cycles, 0x880058c4u, 0x880058d8u, skip ? 0x8800590cu : 0x880058d8u);
    }
    if (!skip) {
        ki_cpu_ai_cycles_span(cycles, 0x880058d8u, 0x8800590cu, 0x8800590cu);
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800590cu, 0x88005914u, resume);
}

void ki_cpu_ai_vm_facing_point(KiCpuAiVmDirectContext *context) {
    assert(context && context->actors && context->self_slot < 2);
    KiCpuAiVmActor *self = &context->actors[context->self_slot];
    const KiCpuAiVmActor *opponent = &context->actors[1u - context->self_slot];
    /* 058b8..58d0: both comparisons are signed original words. */
    if (opponent->height >= 0x1000 && context->globals.distance < 0xb00) {
        return;
    }
    /* 058e0..58f0: SUBU wraps, then tests bit26, not a host signed subtract. */
    uint32_t difference = self->screen_x - opponent->screen_x;
    self->facing = (uint8_t)((int)((difference >> 24) & 4u) - 2);
    self->motion_axis_x = context->globals.world_axis_x;
    self->motion_axis_z = context->globals.world_axis_z;
}

KiCpuAiVmResult ki_cpu_ai_vm_direct(KiCpuAiVmDirectContext *context) {
    return ki_cpu_ai_vm_direct_with_cycles(context, NULL);
}

KiCpuAiVmResult ki_cpu_ai_vm_direct_with_cycles(KiCpuAiVmDirectContext *context,
                                                KiCpuAiCycles *cycles) {
    assert(context && context->record && context->actors && context->self_slot < 2);
    KiCpuAiVmRecord *record = context->record;
    KiCpuAiVmActor *self = &context->actors[context->self_slot];
    KiCpuAiVmActor *opponent = &context->actors[1u - context->self_slot];
    uint32_t cursor = record_cursor(record);
    uint8_t opcode = record->bytes[4];
    if (opcode != 6 && opcode != 12) {
        return result(KI_CPU_AI_VM_UNSUPPORTED_OPCODE, 0x8800f3c8u);
    }
    if (opcode == 6) {
        if (self->height) {
            ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f938u,
                                  0x8800f3ecu);
            return result(KI_CPU_AI_VM_WAIT, 0x8800f930u);
        }
        if (self->velocity_y >= 0x101) {
            ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f948u,
                                  0x8800f3ecu);
            return result(KI_CPU_AI_VM_WAIT, 0x8800f940u);
        }
    }
    if (!(self->action_mask & 0x3fu)) {
        ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f958u,
                              0x8800f3ecu);
        return result(KI_CPU_AI_VM_WAIT, 0x8800f950u);
    }
    if (context->globals.danger_lock) {
        ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f968u,
                              0x8800f3ecu);
        return result(KI_CPU_AI_VM_WAIT, 0x8800f960u);
    }
    if (context->globals.result_ticks) {
        ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f978u,
                              0x8800f3ecu);
        return result(KI_CPU_AI_VM_WAIT, 0x8800f970u);
    }
    if (context->globals.ultra_mode) {
        ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f988u,
                              0x8800f3ecu);
        return result(KI_CPU_AI_VM_WAIT, 0x8800f980u);
    }
    if (context->globals.finishing_type) {
        ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f998u,
                              0x8800f3ecu);
        return result(KI_CPU_AI_VM_WAIT, 0x8800f990u);
    }

    /* Every early wait above precedes the only possible draw. Count the
     * admitted path through the guards and the F9A0 gate branch. */
    ki_cpu_ai_cycles_span(cycles, opcode == 6 ? 0x8800f92cu : 0x8800f948u, 0x8800f9a8u,
                          self->command_gate ? 0x8800f9a8u : 0x8800fa0cu);
    KiCpuAiVmResult failure;
    uint8_t action;
    if (!read_byte(context, cursor + 1u, &action, 0x8800f99cu, &failure)) {
        return failure;
    }
    if (self->command_gate) {
        uint32_t root, list;
        uint32_t root_address = 0x88033d44u + (uint32_t)self->character * 4u;
        if (!read_word(context, root_address, &root, 0x8800f9bcu, &failure) ||
            !read_word(context, root + (uint32_t)(self->command_gate & 0x3fu) * 4u, &list,
                       0x8800f9d8u, &failure)) {
            return failure;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800f9a8u, 0x8800f9dcu,
                              self->command_gate < 0x80 ? 0x8800f9dcu : 0x8800f9f8u);
        bool allowed;
        for (;;) {
            uint8_t candidate;
            uint32_t source = self->command_gate < 0x80 ? 0x8800f9dcu : 0x8800f9f8u;
            if (!read_byte(context, list, &candidate, source, &failure)) {
                return failure;
            }
            ++list;
            if (self->command_gate < 0x80) {
                ki_cpu_ai_cycles_span(cycles, 0x8800f9dcu, 0x8800f9e8u,
                                      candidate ? 0x8800f9e8u : 0x8800fac4u);
                /* Include mode checks the zero sentinel before equality. */
                if (!candidate) {
                    allowed = false;
                    break;
                }
                ki_cpu_ai_cycles_span(cycles, 0x8800f9e8u, 0x8800f9f0u,
                                      candidate == action ? 0x8800f9f0u : 0x8800f9dcu);
                if (candidate == action) {
                    ki_cpu_ai_cycles_span(cycles, 0x8800f9f0u, 0x8800f9f8u, 0x8800fa0cu);
                    allowed = true;
                    break;
                }
            } else {
                ki_cpu_ai_cycles_span(cycles, 0x8800f9f8u, 0x8800fa04u,
                                      candidate == action ? 0x8800fac4u : 0x8800fa04u);
                /* Exclude mode checks equality first, including action0. */
                if (candidate == action) {
                    allowed = false;
                    break;
                }
                ki_cpu_ai_cycles_span(cycles, 0x8800fa04u, 0x8800fa0cu,
                                      candidate ? 0x8800f9f8u : 0x8800fa0cu);
                if (!candidate) {
                    allowed = true;
                    break;
                }
            }
        }
        if (!allowed) {
            /* 0xff increments to256 for the comparison, before the byte store. */
            unsigned retry = (unsigned)record->bytes[0x19] + 1u;
            record->bytes[0x19] = (uint8_t)retry;
            ki_cpu_ai_cycles_span(cycles, 0x8800fac4u, 0x8800fad8u,
                                  retry < 0xabu ? 0x8800fad8u : 0x8800fa0cu);
            if (retry < 0xabu) {
                ki_cpu_ai_cycles_span(cycles, 0x8800fad8u, 0x8800fae0u, 0x8800f3ecu);
                return result(KI_CPU_AI_VM_WAIT, 0x8800fad8u);
            }
        }
    }

    self->queued_action = action; /* fa0c precedes override guards and RNG. */
    if (self->hits < 3 || !(opponent->flags & 0x10u)) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fa0cu, self->hits < 3 ? 0x8800fa20u : 0x8800fa30u,
                              0x8800faa8u);
    } else {
        uint8_t opponent_state = 0x0c;
        if (!opponent->danger && !opponent->height && opponent->second_bar &&
            opponent->life < 0x2000) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fa0cu, 0x8800fa70u, 0x88005bdcu);
            uint32_t draw;
            if (!ki_cpu_ai_random_request(context->random, context->random_checked,
                                          context->random_context, &draw)) {
                return result(KI_CPU_AI_VM_UNSUPPORTED_RANDOM, 0x8800fa68u);
            }
            uint32_t end = draw & 7u               ? 0x8800fa7cu
                           : self->character == 11 ? 0x8800fa8cu
                                                   : 0x8800faa4u;
            ki_cpu_ai_cycles_span(cycles, 0x8800fa70u, end, 0x8800faa4u);
            if (!(draw & 7u) && self->character != 11) {
                uint8_t override_action;
                if (!read_byte(context, 0x88033f06u + self->character, &override_action,
                               0x8800fa98u, &failure)) {
                    return failure;
                }
                self->queued_action = override_action;
                opponent_state = 0x28;
            }
        } else {
            uint32_t end = opponent->danger        ? 0x8800fa40u
                           : opponent->height      ? 0x8800fa4cu
                           : !opponent->second_bar ? 0x8800fa58u
                                                   : 0x8800fa68u;
            ki_cpu_ai_cycles_span(cycles, 0x8800fa0cu, end, 0x8800faa4u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800faa4u, 0x8800faa8u, 0x8800faa8u);
        /* faa4 is the first opponent+47 store, even on a drawn override path. */
        opponent->received_metadata = opponent_state;
    }
    record->bytes[5] = 0;
    record->bytes[0x19] = 0;
    store_cursor(record, cursor + 2u); /* fab8, delay slot before facing helper. */
    ki_cpu_ai_cycles_span(cycles, 0x8800faa8u, 0x8800fabcu, 0x880058a0u);
    ki_cpu_ai_vm_facing_cycles(context, cycles, 0x8800fabcu);
    ki_cpu_ai_vm_facing_point(context);
    ki_cpu_ai_cycles_span(cycles, 0x8800fabcu, 0x8800fac4u, 0x8800f3ecu);
    return result(KI_CPU_AI_VM_QUEUED, 0x8800f3ecu);
}
