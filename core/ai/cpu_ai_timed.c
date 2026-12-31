/* The timed AI script opcodes declared in cpu_ai_timed.h. */

#include "core/ai/cpu_ai_timed.h"
#include "core/inline.h"
#include <assert.h>
#include <stddef.h>

/* The arcade's timed handler table, a word per opcode at 0x8800f6d0. Entry 0
 * is the same word as initial opcode 39's table entry; it is not a no-op.
 * Opcodes past the end stop as unsupported instead of being clamped. */
static const uint32_t timed_handlers[40] = {
    0x8800f7c0u, 0x8800fff8u, 0x8800fff8u, 0x8800fff8u, 0x8801028cu, 0x88010360u, 0x8800f92cu,
    0x8800faf0u, 0x8800ffc8u, 0x8800fe0cu, 0x8800ff98u, 0x88010270u, 0x8800f948u, 0x8800f3ecu,
    0x8800f3ecu, 0x88010394u, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu,
    0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x88010270u, 0x8800f3ecu,
    0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu, 0x8800f3ecu,
    0x8801033cu, 0x88010328u, 0x880103e8u, 0x880103b8u, 0x8801047cu};

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static KiCpuAiTimedResult result(KiCpuAiTimedEvent event, uint32_t handler, uint32_t source) {
    return (KiCpuAiTimedResult){event, handler, source, 0, 0, 0};
}

static KiCpuAiTimedResult emit(KiCpuAiTimedContext *ctx, uint32_t handler, uint32_t controls) {
    for (unsigned i = 0; i < 4; ++i) {
        ctx->output[i] = (uint8_t)(controls >> (i * 8));
    }
    ctx->output[8] = ctx->output[9] = 0;
    ctx->vm->record->bytes[5] = (uint8_t)((unsigned)ctx->vm->record->bytes[5] - 1u);
    return result(KI_CPU_AI_TIMED_RETURN, handler, 0x8800f3ecu);
}

static KiCpuAiTimedResult cached(KiCpuAiTimedContext *ctx, uint32_t handler) {
    if (ctx->cycles && ctx->cycles->extended_history) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010270u, 0x8801028cu, 0x8800f3ecu);
    }
    return emit(ctx, handler, word(ctx->vm->record->bytes + 8));
}

static KiCpuAiTimedResult low_cached(KiCpuAiTimedContext *ctx, uint32_t handler) {
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010448u, 0x88010450u, 0x88010274u);
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010274u, 0x8801028cu, 0x8800f3ecu);
    const uint8_t *b = ctx->vm->record->bytes;
    return emit(ctx, handler, (uint32_t)b[8] | ((uint32_t)b[9] << 8));
}

static KiCpuAiTimedResult generated(KiCpuAiTimedContext *ctx, uint32_t handler) {
    const KiCpuAiVmActor *self = &ctx->vm->actors[ctx->vm->self_slot];
    const KiCpuAiVmActor *opponent = &ctx->vm->actors[1u - ctx->vm->self_slot];
    uint32_t controls = 0x100u | ((opponent->flags & 1u) ? 0x80u : 0u);
    if (self->facing & 0x80u) {
        controls ^= 0x300u; /* 10464: signed byte load. */
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010450u,
                          opponent->flags & 1u ? 0x88010464u : 0x88010460u, 0x88010464u);
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010464u,
                          self->facing & 0x80u ? 0x8801047cu : 0x88010474u, 0x88010274u);
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010274u, 0x8801028cu, 0x8800f3ecu);
    return emit(ctx, handler, controls);
}

KI_ALWAYS_INLINE KiCpuAiTimedResult advance(KiCpuAiVmRecord *record, uint32_t handler) {
    record->bytes[5] = 0;
    KiCpuAiTimedResult value = result(KI_CPU_AI_TIMED_INITIAL_CONTINUE, handler, 0x8800f390u);
    value.local_pc = word(record->bytes);
    return value;
}

static int32_t signed_half(uint16_t value) {
    return value < 0x8000u ? (int32_t)value : (int32_t)value - 0x10000;
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static int32_t arithmetic_shift8(int32_t value) {
    /* The arcade uses SRA, which rounds down. Divide with floor rounding to avoid
     * C's implementation-defined signed shift and negating INT32_MIN. */
    return value >= 0 ? value / 256 : -1 - ((-1 - value) / 256);
}

static bool row_byte(KiCpuAiTimedContext *ctx, uint32_t handler, uint32_t address, uint32_t source,
                     uint8_t *value, KiCpuAiTimedResult *stop) {
    if (ctx->vm->read_byte && ctx->vm->read_byte(ctx->vm->read_context, address, value)) {
        return true;
    }
    ki_cpu_ai_cycles_missing(ctx->cycles, source);
    *stop = result(KI_CPU_AI_TIMED_UNSUPPORTED_READ, handler, source);
    stop->read_address = address;
    return false;
}

static bool d5_spacing(KiCpuAiTimedContext *ctx, uint32_t handler, uint32_t *category,
                       uint32_t *spacing, KiCpuAiTimedResult *stop) {
    KiCpuAiVmDirectContext *vm = ctx->vm;
    const KiCpuAiVmActor *self = &vm->actors[vm->self_slot];
    const KiCpuAiVmActor *opponent = &vm->actors[1u - vm->self_slot];
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8801000cu, 0x88010018u,
                          self->height ? 0x88010084u : 0x88010018u);
    if (!self->height) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010018u, 0x88010024u,
                              self->velocity_y > 0 ? 0x880101c8u : 0x88010024u);
        if (self->velocity_y > 0) {
            return true; /* 1001c skips the D7 and flag checks. */
        }
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010024u, 0x88010034u,
                              (opponent->flags & 1u) ? 0x88010034u : 0x88010084u);
        if (opponent->flags & 1u) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x88010034u, 0x8801003cu, 0x88010270u);
            *stop = cached(ctx, handler);
            return false;
        }
    }
    if (!ctx->self_hint) {
        ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010084u);
        *stop = result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x88010084u);
        return false;
    }
    uint8_t delay = ctx->self_hint->delay;
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010084u, 0x88010090u, delay ? 0x88010090u : 0x88010098u);
    if (delay) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010090u, 0x88010098u,
                              delay < 25 ? 0x88010270u : 0x88010098u);
    }
    if (delay && delay < 25) {
        if (!ctx->cycles || !ctx->cycles->extended_history) {
            ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010270u);
        }
        *stop = cached(ctx, handler);
        return false;
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010098u, 0x880100a4u,
                          self->height ? 0x880101c8u : 0x880100a4u);
    if (self->height) {
        return true;
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x880100a4u, 0x880100b0u,
                          !opponent->height ? 0x880101c8u : 0x880100b0u);
    if (!opponent->height) {
        return true;
    }
    KiCpuAiCycles *cycles = ctx->cycles;
    ki_cpu_ai_cycles_span(cycles, 0x880100b0u, 0x880100c0u,
                          opponent->flags & 0x10u ? 0x88010270u : 0x880100c0u);
    if (opponent->flags & 0x10u) {
        *stop = cached(ctx, handler);
        return false;
    }
    uint32_t row = 0x88010054u + ((uint32_t)self->character << 2);
    if (!ctx->opponent_field_28) {
        *stop = result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x880100d4u);
        return false;
    }
    int32_t q = signed_half(*ctx->opponent_field_28);
    ki_cpu_ai_cycles_span(cycles, 0x880100c0u, 0x880100e4u, q < 0 ? 0x880101a8u : 0x880100e4u);
    *category = 27;
    if (q >= 0) {
        int32_t velocity = opponent->velocity_y;
        /* 10104 replaces the temporary 21 with 12. The SUBU result is XORed
         * with the sign-extended opponent facing; only the sign is tested. */
        *category = 12;
        uint32_t delta = opponent->screen_x - self->screen_x;
        bool negative = ((delta & 0x80000000u) != 0) != ((opponent->facing & 0x80u) != 0);
        ki_cpu_ai_cycles_span(cycles, 0x880100e4u, 0x8801011cu,
                              negative ? 0x8801011cu : 0x88010198u);
        if (negative) {
            q = signed_half(*ctx->opponent_field_28); /* 1011c reloads it (LH). */
            ki_cpu_ai_cycles_span(cycles, 0x8801011cu, 0x88010128u, q ? 0x88010138u : 0x88010128u);
            if (!q) {
                ki_cpu_ai_cycles_span(cycles, 0x88010128u,
                                      velocity < 0x501 ? 0x88010138u : 0x88010130u, 0x88010198u);
                *category = velocity < 0x501 ? 21u : 26u;
            } else {
                int32_t distance = arithmetic_shift8(vm->globals.distance);
                bool near = distance < 89 && opponent->height < 0x3801;
                uint32_t end = distance >= 89 ? 0x88010150u : !near ? 0x88010158u : 0x88010160u;
                ki_cpu_ai_cycles_span(cycles, 0x88010138u, end,
                                      near && velocity >= 0 ? 0x88010198u : 0x88010160u);
                if (near && velocity >= 0) {
                    *category = 26;
                } else if (velocity < 0) {
                    *category = arithmetic_shift8(opponent->height) - 64 < distance ? 21u : 12u;
                    ki_cpu_ai_cycles_span(cycles, 0x88010160u,
                                          *category == 21 ? 0x8801017cu : 0x88010184u, 0x88010198u);
                } else {
                    *category = distance < 68 ? 12u : 21u;
                    ki_cpu_ai_cycles_span(cycles, 0x88010160u, 0x88010168u, 0x88010184u);
                    ki_cpu_ai_cycles_span(cycles, 0x88010184u,
                                          distance < 68 ? 0x88010190u : 0x88010198u, 0x88010198u);
                }
            }
        }
        ki_cpu_ai_cycles_span(cycles, 0x88010198u, 0x880101a8u, 0x880101a8u);
    }
    q = signed_half(*ctx->opponent_field_28); /* 101a8 reloads it (LH). */
    uint8_t selected;
    if (!row_byte(ctx, handler, row, 0x880101b0u, &selected, stop)) {
        return false;
    }
    if (q <= 0) {
        /* 101c0 is BNE's delay-slot load: even q==0 reads byte 2 before byte 1. */
        if (!row_byte(ctx, handler, row + 2u, 0x880101c0u, &selected, stop)) {
            return false;
        }
        if (!q && !row_byte(ctx, handler, row + 1u, 0x880101c4u, &selected, stop)) {
            return false;
        }
    }
    ki_cpu_ai_cycles_span(cycles, 0x880101a8u,
                          q > 0   ? 0x880101bcu
                          : q < 0 ? 0x880101c4u
                                  : 0x880101c8u,
                          0x880101c8u);
    *spacing = selected;
    return true;
}

static KiCpuAiTimedResult timed39(KiCpuAiTimedContext *ctx, uint32_t handler) {
    KiCpuAiVmDirectContext *vm = ctx->vm;
    KiCpuAiVmActor *self = &vm->actors[vm->self_slot];
    const KiCpuAiVmActor *opponent = &vm->actors[1u - vm->self_slot];
    if (!ctx->opponent_finish) {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x8801047cu);
    }
    KiCpuAiCycles *cycles = ctx->cycles;
    ki_cpu_ai_cycles_span(cycles, 0x8801047cu, 0x88010488u,
                          *ctx->opponent_finish ? 0x88010488u : 0x88010384u);
    if (*ctx->opponent_finish) {
        ki_cpu_ai_cycles_span(cycles, 0x88010488u, 0x88010494u,
                              opponent->danger ? 0x88010494u : 0x88010384u);
    }
    if (!*ctx->opponent_finish || !opponent->danger) {
        ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        return advance(vm->record, handler);
    }
    if (!ctx->opponent_danger_ticks) {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x88010494u);
    }
    ki_cpu_ai_cycles_span(cycles, 0x88010494u, 0x880104a4u,
                          *ctx->opponent_danger_ticks < 80 ? 0x88010384u : 0x880104a4u);
    if (*ctx->opponent_danger_ticks < 80) {
        ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        return advance(vm->record, handler);
    }
    uint32_t pair = 0x8801059au + (uint32_t)self->character * 2u;
    uint8_t size, range, action;
    KiCpuAiTimedResult stop;
    if (!row_byte(ctx, handler, 0x88033e8bu + opponent->character, 0x880104c8u, &size, &stop) ||
        !row_byte(ctx, handler, pair + 1u, 0x880104ccu, &range, &stop)) {
        return stop;
    }
    int32_t delta = arithmetic_shift8(vm->globals.distance) - ((int32_t)range - size);
    ki_cpu_ai_cycles_span(cycles, 0x880104a4u, 0x880104ecu, delta >= 0 ? 0x88010270u : 0x880104ecu);
    if (delta >= 0) {
        return cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x880104ecu, 0x880104f8u, delta < -8 ? 0x880104f8u : 0x88010510u);
    if (delta < -8) {
        if (!ctx->self_boundary_hold) {
            return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x880104f8u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x880104f8u, 0x88010504u,
                              *ctx->self_boundary_hold ? 0x88010384u : 0x88010504u);
        if (*ctx->self_boundary_hold) {
            ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
            return advance(vm->record, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x88010504u, 0x88010510u, 0x88010274u);
        ki_cpu_ai_cycles_span(cycles, 0x88010274u, 0x8801028cu, 0x8800f3ecu);
        return emit(ctx, handler, word(vm->record->bytes + 8) ^ 0x300u);
    }
    /* 10510..10580: these returns keep the timer and output, unlike 6/12. */
    uint32_t end = self->height                   ? 0x8801051cu
                   : opponent->height             ? 0x88010528u
                   : self->velocity_y >= 257      ? 0x88010538u
                   : !(self->action_mask & 0x3fu) ? 0x88010548u
                   : vm->globals.danger_lock      ? 0x88010558u
                   : vm->globals.result_ticks     ? 0x88010568u
                   : vm->globals.ultra_mode       ? 0x88010578u
                   : vm->globals.finishing_type   ? 0x88010588u
                                                  : 0;
    if (end) {
        ki_cpu_ai_cycles_span(cycles, 0x88010510u, end, 0x8800f3ecu);
        return result(KI_CPU_AI_TIMED_RETURN, handler, 0x8800f3ecu);
    }
    if (!row_byte(ctx, handler, pair, 0x88010588u, &action, &stop)) {
        return stop;
    }
    ki_cpu_ai_cycles_span(cycles, 0x88010510u, 0x8801059cu, 0x8801038cu);
    ki_cpu_ai_cycles_span(cycles, 0x8801038cu, 0x88010394u, 0x8800f3ecu);
    self->queued_action = action;  /* 1058c */
    self->received_metadata = 150; /* 10598 delay slot, before the 10390 timer clear. */
    vm->record->bytes[5] = 0;
    return result(KI_CPU_AI_TIMED_RETURN_QUEUED, handler, 0x8800f3ecu);
}

/* 6/12: the direct-action routine. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_direct(KiCpuAiVmDirectContext *vm, uint32_t handler,
                                                 KiCpuAiCycles *cycles) {
    KiCpuAiVmResult direct = ki_cpu_ai_vm_direct_with_cycles(vm, cycles);
    KiCpuAiTimedEvent event;
    switch (direct.status) {
    case KI_CPU_AI_VM_WAIT:
        event = KI_CPU_AI_TIMED_RETURN_WAIT;
        break;
    case KI_CPU_AI_VM_QUEUED:
        event = KI_CPU_AI_TIMED_RETURN_QUEUED;
        break;
    case KI_CPU_AI_VM_UNSUPPORTED_READ:
        event = KI_CPU_AI_TIMED_UNSUPPORTED_READ;
        break;
    case KI_CPU_AI_VM_UNSUPPORTED_RANDOM:
        event = KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM;
        break;
    default:
        event = KI_CPU_AI_TIMED_UNSUPPORTED_OPCODE;
        break;
    }
    KiCpuAiTimedResult value = result(event, handler, direct.source_address);
    value.read_address = direct.read_address;
    return value;
}

/* 7, FAF0: load the window operands and continue locally. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_window(KiCpuAiTimedContext *ctx, KiCpuAiVmRecord *record,
                                                 uint32_t handler) {
    uint32_t pc = word(record->bytes);
    uint8_t operand;
    KiCpuAiTimedResult stop;
    if (!row_byte(ctx, handler, pc + 1u, 0x8800faf4u, &operand, &stop)) {
        return stop;
    }
    record->bytes[0x0c] = (uint8_t)((unsigned)operand + ctx->opponent_size);
    if (!row_byte(ctx, handler, pc + 2u, 0x8800fb08u, &operand, &stop)) {
        return stop;
    }
    record->bytes[0x0d] = operand; /* fb10 delay slot */
    KiCpuAiTimedResult value = result(KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE, handler, 0x8800f394u);
    value.local_pc = pc + 4u;
    return value;
}

/* 9, FE0C: the nearest object against the record radius. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_objects(KiCpuAiTimedContext *ctx,
                                                  KiCpuAiVmDirectContext *vm,
                                                  KiCpuAiVmRecord *record, uint32_t handler) {
    if (!ctx->objects) {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x8800fe0cu);
    }
    assert(ctx->objects->record == record && ctx->objects->self_slot == vm->self_slot);
    KiCpuAiCycles *cycles = ctx->cycles;
    ki_cpu_ai_cycles_span(cycles, 0x8800fe0cu, 0x8800fe14u, 0x8800fe68u);
    KiCpuAiObjectsResult scan =
        ki_cpu_ai_objects_scan_with_cycles(ctx->objects, cycles, 0x8800fe14u);
    if (scan.status != KI_CPU_AI_OBJECTS_OK) {
        KiCpuAiTimedResult failure = result(scan.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ
                                                ? KI_CPU_AI_TIMED_UNSUPPORTED_READ
                                                : KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT,
                                            handler, scan.source_address);
        failure.read_address = scan.read_address;
        return failure;
    }
    uint32_t metric = scan.nearest;
    bool empty = metric == KI_CPU_AI_OBJECT_SENTINEL;
    ki_cpu_ai_cycles_span(cycles, 0x8800fe14u, 0x8800fe20u, empty ? 0x8800fe20u : 0x8800fe28u);
    if (empty) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fe20u, 0x8800fe28u, 0x8800fe28u);
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800fe28u, 0x8800fe38u, empty ? 0x8800fe38u : 0x8800fe54u);
    if (empty) {
        ki_cpu_ai_cycles_charge(cycles, 0x8800fe38u, 0x8800fe54u, 0x8800fe54u, 7 + 2);
        record->bytes[0x14] = (uint8_t)((unsigned)record->bytes[0x14] + 1u); /* fe28 */
        uint32_t quantized = (uint32_t)arithmetic_shift8(vm->globals.distance);
        metric = quantized * quantized; /* Low 32 bits of a signed MULT. */
    } else {
        record->bytes[0x14] = 0; /* fe28 stores the low byte of S7 = 0x10000000. */
    }
    bool close = signed_word(metric) < signed_word(scan.radius_squared);
    ki_cpu_ai_cycles_span(cycles, 0x8800fe54u, 0x8800fe60u, close ? 0x88010384u : 0x8800fe60u);
    if (close) {
        ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        return advance(record, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800fe60u, 0x8800fe68u, 0x88010270u);
    return cached(ctx, handler);
}

/* 37/38, 103E8/103B8: wait on the opponent's jump. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_air(KiCpuAiTimedContext *ctx, KiCpuAiVmRecord *record,
                                              const KiCpuAiVmActor *self,
                                              const KiCpuAiVmActor *opponent, uint8_t opcode,
                                              uint32_t handler) {
    KiCpuAiCycles *cycles = ctx->cycles;
    bool mode = opcode == 37;
    if (opcode == 38) {
        ki_cpu_ai_cycles_span(cycles, 0x880103b8u, 0x880103d0u,
                              (opponent->flags & 0xc0u) == 0x40u ? 0x880103d0u : 0x880103ecu);
    }
    if (opcode == 38 && (opponent->flags & 0xc0u) == 0x40u) {
        ki_cpu_ai_cycles_span(cycles, 0x880103d0u, 0x880103e0u,
                              record->bytes[5] >= 3 ? 0x880103e0u : 0x880103e8u);
        if (record->bytes[5] >= 3) {
            ki_cpu_ai_cycles_span(cycles, 0x880103e0u, 0x880103e8u, 0x880103e8u);
            record->bytes[5] = 3;
        }
        mode = true;
    }
    if (mode) {
        ki_cpu_ai_cycles_span(cycles, 0x880103e8u, 0x880103ecu, 0x880103ecu);
    }
    if (!ctx->self_threat_ticks) {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x880103ecu);
    }
    ki_cpu_ai_cycles_span(cycles, 0x880103ecu, 0x880103f8u,
                          *ctx->self_threat_ticks ? 0x88010450u : 0x880103f8u);
    if (*ctx->self_threat_ticks) {
        return generated(ctx, handler);
    }
    bool high = ((int32_t)record->bytes[0x0e] << 8) < opponent->height;
    ki_cpu_ai_cycles_span(cycles, 0x880103f8u, 0x88010410u, high ? 0x88010448u : 0x88010410u);
    if (high) {
        return low_cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x88010410u, 0x88010418u,
                          opponent->height ? 0x88010418u : 0x88010384u);
    if (opponent->height) {
        ki_cpu_ai_cycles_span(cycles, 0x88010418u, 0x88010428u,
                              opponent->velocity_y >= -511 ? 0x88010448u : 0x88010428u);
        if (opponent->velocity_y >= -511) {
            return low_cached(ctx, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x88010428u, 0x88010430u, mode ? 0x88010384u : 0x88010430u);
    }
    if (!opponent->height || mode) {
        ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        return advance(record, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x88010430u, 0x8801043cu,
                          self->height ? 0x88010448u : 0x8801043cu);
    if (self->height) {
        return low_cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x8801043cu, 0x88010448u, 0x8800f3ecu);
    for (unsigned i = 4; i < 8; ++i) {
        record->bytes[i] = 0; /* 1043c SW */
    }
    for (unsigned i = 0; i < 4; ++i) {
        record->bytes[i] = 0; /* 10444 delay-slot SW */
    }
    return result(KI_CPU_AI_TIMED_RETURN, handler, 0x8800f3ecu);
}

/* 5, 10360, also reached by 35 and grounded 36. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_wait5(KiCpuAiTimedContext *ctx,
                                                KiCpuAiVmDirectContext *vm, KiCpuAiVmRecord *record,
                                                KiCpuAiVmActor *self, bool qualified5,
                                                const KiCpuAiMask50Borrow *mask50,
                                                const uint32_t *dispatch_cursor, uint32_t handler) {
    /* 10364 loads +50 with LHU and tests the low 6 bits, which action_mask
     * holds. The +A8 load before it is overwritten and decides nothing. */
    if (qualified5) {
        uint8_t dead_command_gate = self->command_gate; /* arcade +0xA8: read at 10360. */
        (void)dead_command_gate;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010360u, 0x88010364u, 0x88010364u);
        if (ctx->cycles && ctx->cycles->status == KI_CPU_AI_CYCLES_ACTIVE) {
            if (!mask50 || mask50->self_slot != vm->self_slot || !mask50->value) {
                ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010364u);
            } else {
                /* Load the whole halfword, byte +51 included, as the arcade
                 * does. volatile keeps the 16-bit load even though only the
                 * low 6 bits decide the branch. */
                const volatile uint16_t *owner50 = mask50->value;
                uint16_t raw50 = *owner50;
                if ((uint8_t)raw50 != self->action_mask) {
                    ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010364u);
                } else {
                    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010364u, 0x88010368u, 0x88010368u);
                }
            }
        }
        bool available = (self->action_mask & 0x3fu) != 0;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010368u, 0x88010374u,
                              available ? 0x88010384u : 0x88010374u);
        if (!available) {
            bool held = (self->flags & 4u) != 0;
            ki_cpu_ai_cycles_span(ctx->cycles, 0x88010374u, 0x88010384u,
                                  held ? 0x88010270u : 0x88010384u);
            if (held) {
                if (!ctx->cycles || !ctx->cycles->extended_history) {
                    ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010270u);
                }
                return cached(ctx, handler); /* Counting stopped; the opcode still runs. */
            }
        }
        record->bytes[5] = 0; /* 10388 J delay slot, whether or not counting completed. */
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        KiCpuAiTimedResult value = result(KI_CPU_AI_TIMED_INITIAL_CONTINUE, handler, 0x8800f390u);
        value.local_pc = *dispatch_cursor; /* Loaded at F3E0; not read again. */
        return value;
    }
    if (self->action_mask & 0x3fu) {
        return advance(record, handler);
    }
    if (self->flags & 4u) {
        return cached(ctx, handler);
    }
    return advance(record, handler);
}

/* 4, 1028C: wait for the opponent to finish, then clear field60. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_cancel(KiCpuAiTimedContext *ctx, KiCpuAiVmRecord *record,
                                                 const KiCpuAiVmActor *self,
                                                 const KiCpuAiVmActor *opponent, uint32_t handler) {
    KiCpuAiCycles *cycles = ctx->cycles && ctx->cycles->extended_history ? ctx->cycles : NULL;
    bool complete = !opponent->life && !opponent->danger;
    ki_cpu_ai_cycles_span(cycles, 0x8801028cu, 0x88010298u,
                          opponent->life ? 0x880102a4u : 0x88010298u);
    if (!opponent->life) {
        ki_cpu_ai_cycles_span(cycles, 0x88010298u, 0x880102a4u,
                              complete ? 0x880102fcu : 0x880102a4u);
    }
    if (!complete) {
        bool attack = (record->bytes[0x0a] & 0x3fu) != 0;
        ki_cpu_ai_cycles_span(cycles, 0x880102a4u, 0x880102b4u, attack ? 0x880102b4u : 0x88010270u);
        if (attack) {
            ki_cpu_ai_cycles_span(cycles, 0x880102b4u, 0x880102c0u,
                                  self->height ? 0x880102f4u : 0x880102c0u);
            if (!self->height) {
                ki_cpu_ai_cycles_span(cycles, 0x880102c0u, 0x880102ccu,
                                      opponent->height ? 0x880102f4u : 0x880102ccu);
            }
            if (self->height || opponent->height) {
                ki_cpu_ai_cycles_span(cycles, 0x880102f4u, 0x880102fcu, 0x88010270u);
            }
        }
        if (!attack || self->height || opponent->height) {
            return cached(ctx, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x880102ccu, 0x880102dcu,
                              self->flags & 0xc0u ? 0x880102dcu : 0x880102e0u);
        if (self->flags & 0xc0u) {
            ki_cpu_ai_cycles_span(cycles, 0x880102dcu, 0x880102e0u, 0x880102e0u);
            record->bytes[0x15] = 0;
        }
        unsigned counter = (unsigned)record->bytes[0x15] + 1u;
        record->bytes[0x15] = (uint8_t)counter; /* 102f0 branch delay slot. */
        ki_cpu_ai_cycles_span(cycles, 0x880102e0u, 0x880102f4u,
                              counter < 36 ? 0x880102f4u : 0x880102fcu);
        if (counter < 36) {
            ki_cpu_ai_cycles_span(cycles, 0x880102f4u, 0x880102fcu, 0x88010270u);
            return cached(ctx, handler);
        }
    }
    uint32_t cancel;
    if (ctx->read_field_60) {
        cancel = ctx->read_field_60(ctx->field_60_context);
    } else if (ctx->self_field_60) {
        cancel = *ctx->self_field_60;
    } else {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x880102fcu);
    }
    /* LH tests bit 15, but 1030c clears the whole word. */
    ki_cpu_ai_cycles_span(cycles, 0x880102fcu, 0x88010308u,
                          cancel & 0x8000u ? 0x88010270u : 0x88010308u);
    if (cancel & 0x8000u) {
        return cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(cycles, 0x88010308u, 0x88010310u, 0x8801038cu);
    ki_cpu_ai_cycles_span(cycles, 0x8801038cu, 0x88010394u, 0x8800f3ecu);
    if (ctx->write_field_60) {
        ctx->write_field_60(ctx->field_60_context, 0);
    } else if (ctx->self_field_60) {
        *ctx->self_field_60 = 0;
    } else {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x8801030cu);
    }
    record->bytes[5] = 0;
    return result(KI_CPU_AI_TIMED_RETURN, handler, 0x8800f3ecu);
}

/* 1..3, FFF8: request reselection when the opponent is within spacing. */
KI_ALWAYS_INLINE KiCpuAiTimedResult timed_reselect(KiCpuAiTimedContext *ctx,
                                                   KiCpuAiVmDirectContext *vm,
                                                   KiCpuAiVmRecord *record,
                                                   const KiCpuAiVmActor *self, uint32_t handler) {
    uint32_t category = record->bytes[0x0d];
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800fff8u, 0x88010004u,
                          category ? 0x88010004u : 0x88010270u);
    if (!category) {
        if (!ctx->cycles || !ctx->cycles->extended_history) {
            ki_cpu_ai_cycles_missing(ctx->cycles, 0x88010270u);
        }
        return cached(ctx, handler);
    }
    uint32_t spacing = record->bytes[0x0c]; /*10008 branch delay slot.*/
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010004u, 0x8801000cu,
                          category == 5 ? 0x8801000cu : 0x880101c8u);
    if (category == 5) {
        KiCpuAiTimedResult stop;
        if (!d5_spacing(ctx, handler, &category, &spacing, &stop)) {
            return stop;
        }
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x880101c8u, 0x880101dcu,
                          ctx->effective_level < 31 ? 0x880101dcu : 0x8801022cu);
    if (ctx->effective_level < 31) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x880101dcu, 0x880101f4u, 0x88005bdcu);
        uint32_t draw;
        if (!ki_cpu_ai_random_request(vm->random, vm->random_checked, vm->random_context, &draw)) {
            ki_cpu_ai_cycles_missing(ctx->cycles, 0x880101ecu);
            return result(KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM, handler, 0x880101ecu);
        }
        ki_cpu_ai_cycles_span(ctx->cycles, 0x880101f4u, 0x88010200u,
                              ctx->effective_level < 18 ? 0x88010210u : 0x88010200u);
        if (ctx->effective_level >= 18) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x88010200u, 0x8801020cu,
                                  ctx->effective_level < 24 ? 0x88010210u : 0x8801020cu);
            if (ctx->effective_level >= 24) {
                ki_cpu_ai_cycles_span(ctx->cycles, 0x8801020cu, 0x88010210u, 0x88010210u);
            }
        }
        uint32_t mask = ctx->effective_level < 18 ? 15u : ctx->effective_level < 24 ? 7u : 3u;
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010210u, 0x8801022cu,
                              (draw & mask) ? 0x88010270u : 0x8801022cu);
        if (draw & mask) {
            return cached(ctx, handler);
        }
    }

    if (!ctx->selection_latch) {
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x88010230u);
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8801022cu, 0x8801023cu,
                          *ctx->selection_latch ? 0x88010270u : 0x8801023cu);
    if (*ctx->selection_latch) {
        return cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8801023cu, 0x88010250u,
                          self->height ? 0x88010250u : 0x88010254u);
    if (self->height) {
        ki_cpu_ai_cycles_span(ctx->cycles, 0x88010250u, 0x88010254u, 0x88010254u);
    }
    spacing += ctx->opponent_size;
    if (self->height) {
        spacing += 32u;
    }
    bool near = vm->globals.distance < (int32_t)(spacing << 8);
    ki_cpu_ai_cycles_span(ctx->cycles, 0x88010254u, 0x88010270u, near ? 0x8800ff80u : 0x88010270u);
    if (!near) {
        return cached(ctx, handler);
    }
    ki_cpu_ai_cycles_span(ctx->cycles, 0x8800ff80u, 0x8800ff90u, 0x8800f400u);
    *ctx->selection_latch = 1; /*ff8c delay slot, before selector.*/
    KiCpuAiTimedResult value = result(KI_CPU_AI_TIMED_RESELECT, handler, 0x8800f400u);
    value.category = category;
    return value;
}

/* F3C8..F3EC: dispatch through the f6d0 table. When opcode 5 is counted,
 * this also loads the record cursor at F3E0. */
KI_ALWAYS_INLINE uint32_t timed_handler(KiCpuAiTimedContext *ctx, const KiCpuAiVmRecord *record,
                                        uint8_t opcode, bool observe5, bool qualified5,
                                        uint32_t *dispatch_cursor) {
    uint32_t handler;
    if (qualified5) {
        assert(dispatch_cursor); /* The caller's local, not shared state. */
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f3c8u, 0x8800f3dcu, 0x8800f3dcu);
        /* F3DC reads the wait handler before loading its cursor. */
        handler = timed_handlers[opcode];
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f3dcu, 0x8800f3e0u, 0x8800f3e0u);
        *dispatch_cursor = word(record->bytes); /* F3E0, where the arcade loads it. */
        ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f3e0u, 0x8800f3ecu, handler);
    } else {
        if (observe5) {
            assert(dispatch_cursor);
            *dispatch_cursor = word(record->bytes); /* Other opcodes retain eager local behavior. */
        }
        handler = opcode < 40 ? timed_handlers[opcode] : 0;
        if ((ctx->cycles && ctx->cycles->extended_history && handler) ||
            (opcode >= 1 && opcode <= 3) || opcode == 6 || opcode == 12 ||
            (opcode >= 8 && opcode <= 10) || opcode == 15 || (opcode >= 37 && opcode <= 39)) {
            ki_cpu_ai_cycles_span(ctx->cycles, 0x8800f3c8u, 0x8800f3ecu, handler);
        } else {
            ki_cpu_ai_cycles_missing(ctx->cycles, 0x8800f3dcu);
        }
    }
    return handler;
}

static KiCpuAiTimedResult timed(KiCpuAiTimedContext *ctx, bool observe5,
                                const KiCpuAiMask50Borrow *mask50, uint32_t *dispatch_cursor) {
    assert(ctx && ctx->vm && ctx->vm->record && ctx->vm->actors && ctx->vm->self_slot < 2 &&
           ctx->output);
    KiCpuAiVmDirectContext *vm = ctx->vm;
    KiCpuAiVmRecord *record = vm->record;
    KiCpuAiVmActor *self = &vm->actors[vm->self_slot];
    KiCpuAiVmActor *opponent = &vm->actors[1u - vm->self_slot];
    uint8_t opcode = record->bytes[4];
    bool qualified5 = observe5 && (opcode == 5 || (ctx->cycles && ctx->cycles->extended_history &&
                                                   (opcode == 35 || opcode == 36)));
    KiCpuAiCycles *cycles = ctx->cycles;
    uint32_t handler = timed_handler(ctx, record, opcode, observe5, qualified5, dispatch_cursor);
    switch (opcode) {
    case 13:
    case 14:
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 27:
    case 28:
    case 29:
    case 30:
    case 31:
    case 32:
    case 33:
    case 34:
        return result(KI_CPU_AI_TIMED_RETURN, handler, 0x8800f3ecu);
    case 6:
    case 12:
        return timed_direct(vm, handler, cycles);
    case 7:
        return timed_window(ctx, record, handler);
    case 8: {
        bool near = vm->globals.distance <
                    (int32_t)(((unsigned)record->bytes[0x0e] + ctx->opponent_size) << 8);
        ki_cpu_ai_cycles_span(cycles, 0x8800ffc8u, 0x8800fff0u, near ? 0x88010384u : 0x8800fff0u);
        if (near) {
            ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
            return advance(record, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800fff0u, 0x8800fff8u, 0x88010270u);
        return cached(ctx, handler);
    }
    case 9:
        return timed_objects(ctx, vm, record, handler);
    case 10: {
        bool high = ((int32_t)record->bytes[0x0e] << 8) < opponent->height;
        ki_cpu_ai_cycles_span(cycles, 0x8800ff98u, 0x8800ffb0u, high ? 0x88010270u : 0x8800ffb0u);
        if (!high) {
            ki_cpu_ai_cycles_span(cycles, 0x8800ffb0u, 0x8800ffc0u,
                                  opponent->velocity_y >= -511 ? 0x88010270u : 0x8800ffc0u);
        }
        if (high || opponent->velocity_y >= -511) {
            return cached(ctx, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800ffc0u, 0x8800ffc8u, 0x88010384u);
        ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
        return advance(record, handler);
    }
    case 15:
        ki_cpu_ai_cycles_span(cycles, 0x88010394u, 0x880103a4u,
                              opponent->flags & 0x40u ? 0x88010384u : 0x880103a4u);
        if (opponent->flags & 0x40u) {
            ki_cpu_ai_cycles_span(cycles, 0x88010384u, 0x8801038cu, 0x8800f390u);
            return advance(record, handler);
        }
        if (!ctx->self_threat_ticks) {
            return result(KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, handler, 0x880103a4u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x880103a4u,
                              *ctx->self_threat_ticks ? 0x880103b0u : 0x880103b8u,
                              *ctx->self_threat_ticks ? 0x88010450u : 0x88010270u);
        return *ctx->self_threat_ticks ? generated(ctx, handler) : cached(ctx, handler);
    case 37:
    case 38:
        return timed_air(ctx, record, self, opponent, opcode, handler);
    case 39:
        return timed39(ctx, handler);
    case 11:
    case 26:
        return cached(ctx, handler);
    case 35:
        ki_cpu_ai_cycles_span(cycles, 0x8801033cu, 0x88010348u,
                              self->command_gate ? 0x88010348u : 0x88010360u);
        if (self->command_gate) {
            for (unsigned i = 0; i < 2; i++) {
                uint32_t pc = 0x88010348u + 12 * i;
                bool match = self->command_gate == record->bytes[0x16 + i];
                ki_cpu_ai_cycles_span(cycles, pc, pc + 12, match ? 0x88010270u : pc + 12);
                if (match) {
                    return cached(ctx, handler);
                }
            }
        }
        return timed_wait5(ctx, vm, record, self, qualified5, mask50, dispatch_cursor, handler);
    case 36:
        ki_cpu_ai_cycles_span(cycles, 0x88010328u, 0x88010334u,
                              self->height ? 0x88010270u : 0x88010334u);
        if (self->height) {
            return cached(ctx, handler);
        }
        ki_cpu_ai_cycles_span(cycles, 0x88010334u, 0x8801033cu, 0x88010360u);
        return timed_wait5(ctx, vm, record, self, qualified5, mask50, dispatch_cursor, handler);
    case 5:
        return timed_wait5(ctx, vm, record, self, qualified5, mask50, dispatch_cursor, handler);
    case 4:
        return timed_cancel(ctx, record, self, opponent, handler);
    case 1:
    case 2:
    case 3:
        return timed_reselect(ctx, vm, record, self, handler);
    default:
        return result(KI_CPU_AI_TIMED_UNSUPPORTED_OPCODE, handler, handler ? handler : 0x8800f3dcu);
    }
}

KiCpuAiTimedResult ki_cpu_ai_vm_timed(KiCpuAiTimedContext *ctx) {
    return timed(ctx, false, NULL, NULL);
}

KiCpuAiTimedResult ki_cpu_ai_vm_timed_with_mask50_cycles(KiCpuAiTimedContext *ctx,
                                                         const KiCpuAiMask50Borrow *mask50,
                                                         uint32_t *dispatch_cursor) {
    assert(dispatch_cursor);
    return timed(ctx, true, mask50, dispatch_cursor);
}
