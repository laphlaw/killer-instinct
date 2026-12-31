/* The initial script opcodes and their dispatch, declared in
 * cpu_ai_initial.h. */

#include "core/ai/cpu_ai_initial.h"
#include "core/inline.h"
#include "core/ai/cpu_ai_controls.h"
#include <assert.h>

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (i * 8u));
    }
}

static KiCpuAiInitialResult result(KiCpuAiInitialStatus status, uint32_t pc, uint32_t source,
                                   uint32_t address) {
    return (KiCpuAiInitialResult){status, pc, source, address};
}

static bool read_value(KiCpuAiInitialContext *context, uint32_t address, unsigned size, uint32_t pc,
                       uint32_t source, uint32_t *value, KiCpuAiInitialResult *failure) {
    uint32_t read = 0;
    KiCpuAiVmDirectContext *vm = context->vm;
    for (unsigned i = 0; i < size; ++i) {
        uint8_t byte;
        if (!vm->read_byte || !vm->read_byte(vm->read_context, address + i, &byte)) {
            ki_cpu_ai_cycles_missing(context->cycles, source);
            *failure = result(KI_CPU_AI_INITIAL_UNSUPPORTED_READ, pc, source, address + i);
            return false;
        }
        read |= (uint32_t)byte << (i * 8u);
    }
    *value = read;
    return true;
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static KiCpuAiInitialResult pointer_branch(KiCpuAiInitialContext *context, uint32_t pc, bool taken,
                                           uint32_t target_source) {
    uint32_t next = (pc + 8u) & ~UINT32_C(3);
    KiCpuAiInitialResult failure;
    if (taken && !read_value(context, next - 4u, 4, next, target_source, &next, &failure)) {
        return failure;
    }
    return result(KI_CPU_AI_INITIAL_CONTINUE, next, 0x8800f394u, 0);
}

static uint8_t recent_flags(const KiCpuAiVmRecord *record) {
    return (uint8_t)(record->bytes[0x10] | record->bytes[0x11] | record->bytes[0x12] |
                     record->bytes[0x13]);
}

/* 2/3, fb20: branch on a masked byte of either actor. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_actor_branch(KiCpuAiInitialContext *context,
                                                           KiCpuAiVmDirectContext *vm,
                                                           uint32_t local_pc, uint32_t opcode,
                                                           KiCpuAiInitialResult *failure) {
    unsigned slot = opcode == 2 ? 1u - vm->self_slot : vm->self_slot;
    if (opcode == 2) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb14u, 0x8800fb1cu, 0x8800fb20u);
    } else {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb1cu, 0x8800fb20u, 0x8800fb20u);
    }
    uint32_t offset, mask, expected;
    if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800fb20u, &offset, failure) ||
        !read_value(context, local_pc + 2u, 1, local_pc, 0x8800fb24u, &mask, failure) ||
        !read_value(context, local_pc + 3u, 1, local_pc, 0x8800fb28u, &expected, failure)) {
        return *failure;
    }
    uint8_t actor_byte;
    if (!context->read_actor_byte || !context->read_actor_byte(context->actor_read_context, slot,
                                                               (uint8_t)offset, &actor_byte)) {
        ki_cpu_ai_cycles_missing(context->cycles, 0x8800fb30u);
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_READ, local_pc, 0x8800fb30u,
                      0x8808bc00u + slot * 0x100u + offset);
    }
    uint32_t next = (local_pc + 10u) & ~UINT32_C(3);
    bool taken = ((uint32_t)actor_byte & mask) == expected;
    ki_cpu_ai_cycles_span(context->cycles, 0x8800fb20u, 0x8800fb48u,
                          taken ? 0x8800fb48u : 0x8800f394u);
    if (taken) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb48u, 0x8800fb50u, 0x8800f394u);
    }
    if (taken && !read_value(context, next - 4u, 4, next, 0x8800fb4cu, &next, failure)) {
        return *failure;
    }
    return result(KI_CPU_AI_INITIAL_CONTINUE, next, 0x8800f394u, 0);
}

/* 6/12: one direct VM leaf. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_direct(KiCpuAiVmDirectContext *vm,
                                                     KiCpuAiVmRecord *record,
                                                     KiCpuAiCycles *cycles) {
    ki_cpu_ai_cycles_span(cycles, 0x8800f3c4u, 0x8800f3c8u, 0x8800f3c8u);
    ki_cpu_ai_cycles_span(cycles, 0x8800f3c8u, 0x8800f3ecu,
                          record->bytes[4] == 6 ? 0x8800f92cu : 0x8800f948u);
    KiCpuAiVmResult direct = ki_cpu_ai_vm_direct_with_cycles(vm, cycles);
    KiCpuAiInitialStatus status;
    switch (direct.status) {
    case KI_CPU_AI_VM_WAIT:
        status = KI_CPU_AI_INITIAL_RETURN_WAIT;
        break;
    case KI_CPU_AI_VM_QUEUED:
        status = KI_CPU_AI_INITIAL_RETURN_QUEUED;
        break;
    case KI_CPU_AI_VM_UNSUPPORTED_READ:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_READ;
        break;
    case KI_CPU_AI_VM_UNSUPPORTED_RANDOM:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM;
        break;
    default:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_HANDLER;
        break;
    }
    return result(status, word(record->bytes), direct.source_address, direct.read_address);
}

/* Timed opcodes: set up the controls before the timed phase. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_timed_setup(KiCpuAiInitialContext *context,
                                                          KiCpuAiVmDirectContext *vm,
                                                          KiCpuAiVmRecord *record) {
    KiCpuAiControlsContext controls = {.record = record,
                                       .self = &vm->actors[vm->self_slot],
                                       .read_byte = vm->read_byte,
                                       .read_context = vm->read_context,
                                       .random = vm->random,
                                       .random_context = vm->random_context,
                                       .random_checked = vm->random_checked,
                                       .cycles = context->cycles};
    KiCpuAiControlsResult setup = ki_cpu_ai_controls_setup(&controls);
    KiCpuAiInitialStatus status;
    switch (setup.status) {
    case KI_CPU_AI_CONTROLS_READY:
        status = KI_CPU_AI_INITIAL_TIMED_READY;
        break;
    case KI_CPU_AI_CONTROLS_UNSUPPORTED_READ:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_READ;
        break;
    case KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM;
        break;
    default:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_HANDLER;
        break;
    }
    return result(status, word(record->bytes), setup.source_address, setup.read_address);
}

/* 7, faf0: store the window operands. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_window(KiCpuAiInitialContext *context,
                                                     KiCpuAiVmRecord *record, uint32_t local_pc,
                                                     KiCpuAiInitialResult *failure) {
    uint32_t first, second;
    if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800faf4u, &first, failure)) {
        return *failure;
    }
    record->bytes[0x0c] = (uint8_t)(first + context->opponent_size); /* fb04 */
    if (!read_value(context, local_pc + 2u, 1, local_pc + 4u, 0x8800fb08u, &second, failure)) {
        return *failure;
    }
    record->bytes[0x0d] = (uint8_t)second;
    ki_cpu_ai_cycles_span(context->cycles, 0x8800faf0u, 0x8800fb14u, 0x8800f394u);
    return result(KI_CPU_AI_INITIAL_CONTINUE, local_pc + 4u, 0x8800f394u, 0);
}

/* 13, ff7c: select a new script for a category. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_select(KiCpuAiInitialContext *context,
                                                     KiCpuAiVmDirectContext *vm,
                                                     KiCpuAiVmRecord *record, uint32_t local_pc,
                                                     KiCpuAiInitialResult *failure) {
    uint32_t category;
    if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800ff7cu, &category, failure)) {
        return *failure;
    }
    assert(context->shared && context->selection_latch);
    *context->selection_latch = 1; /* ff8c JAL delay slot, before selector. */
    ki_cpu_ai_cycles_span(context->cycles, 0x8800ff7cu, 0x8800ff90u, 0x8800f400u);
    KiCpuAiSelectorContext selector = {.record = record,
                                       .cycles = context->cycles,
                                       .shared = context->shared,
                                       .category = category,
                                       .original_character = vm->actors[vm->self_slot].character,
                                       .read_byte = vm->read_byte,
                                       .read_context = vm->read_context,
                                       .random = vm->random,
                                       .random_context = vm->random_context,
                                       .random_checked = vm->random_checked};
    KiCpuAiSelectorResult selected = ki_cpu_ai_select(&selector);
    KiCpuAiInitialStatus status;
    switch (selected.status) {
    case KI_CPU_AI_SELECTOR_OK:
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f620u, 0x8800f638u, 0x8800ff90u);
        ki_cpu_ai_cycles_span(context->cycles, 0x8800ff90u, 0x8800ff98u, 0x8800f394u);
        return result(KI_CPU_AI_INITIAL_CONTINUE, selected.script_address, 0x8800f394u, 0);
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_READ:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_READ;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_STATE;
        break;
    case KI_CPU_AI_SELECTOR_UNSUPPORTED_COUNT:
        status = KI_CPU_AI_INITIAL_UNSUPPORTED_COUNT;
        break;
    default:
        assert(false);
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_HANDLER, local_pc, 0, 0);
    }
    return result(status, local_pc, selected.source_address, selected.read_address);
}

/* 19..21 and 31..34: branch on the opponent flags and the level. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_flag_branch(KiCpuAiInitialContext *context,
                                                          KiCpuAiVmDirectContext *vm,
                                                          KiCpuAiVmRecord *record,
                                                          uint32_t local_pc, uint32_t opcode,
                                                          KiCpuAiInitialResult *failure) {
    KiCpuAiVmActor *opponent = &vm->actors[1u - vm->self_slot];
    KiCpuAiCycles *cycles = context->cycles;
    if (opcode == 31) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fbf0u, 0x8800fbfcu,
                              opponent->height ? 0x8800fc28u : 0x8800fbfcu);
        if (opponent->height) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc28u, 0x8800fc38u, 0x8800f394u);
            return pointer_branch(context, local_pc, false, 0);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800fbfcu, 0x8800fc04u, 0x88005bdcu);
        uint32_t draw;
        if (!ki_cpu_ai_random_request(vm->random, vm->random_checked, vm->random_context, &draw)) {
            return result(KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM, local_pc, 0x8800fbfcu, 0);
        }
        uint32_t low = draw & 255u;
        bool skip = low > (uint32_t)context->level * 5u;
        ki_cpu_ai_cycles_span(cycles, 0x8800fc04u, 0x8800fc14u, 0x8800fc14u);
        ki_cpu_ai_cycles_charge(cycles, 0x8800fc14u, 0x8800fc18u, 0x8800fc18u, 3); /* MULT */
        ki_cpu_ai_cycles_span(cycles, 0x8800fc18u, 0x8800fc28u, skip ? 0x8800fc28u : 0x8800fc58u);
        if (skip) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc28u, 0x8800fc38u, 0x8800f394u);
            return pointer_branch(context, local_pc, false, 0);
        }
    }
    if (opcode == 21 || opcode == 31) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fc58u, 0x8800fc68u,
                              vm->globals.danger_lock ? 0x8800fc28u : 0x8800fc68u);
        if (!vm->globals.danger_lock) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc68u, 0x8800fc74u,
                                  opponent->height ? 0x8800fc28u : 0x8800fc74u);
        }
        if (vm->globals.danger_lock || opponent->height) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc28u, 0x8800fc38u, 0x8800f394u);
        }
        /* fc58 rereads lock and height after the draw and level read. */
    }
    if (opcode == 34) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fc38u, 0x8800fc48u,
                              vm->globals.danger_lock ? 0x8800fc28u : 0x8800fc48u);
        if (vm->globals.danger_lock) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc28u, 0x8800fc38u, 0x8800f394u);
        } else {
            ki_cpu_ai_cycles_span(cycles, 0x8800fc48u, 0x8800fc58u, 0x8800fc98u);
        }
    }
    if (opcode == 21 || opcode == 31 || opcode == 34) {
        if (vm->globals.danger_lock) {
            return pointer_branch(context, local_pc, false, 0);
        }
        if (opcode != 34 && opponent->height) {
            return pointer_branch(context, local_pc, false, 0);
        }
    }
    bool current = opcode == 32 || opcode == 33 || opcode == 34;
    uint8_t flags = current ? opponent->flags : recent_flags(record);
    uint8_t mask = opcode == 21 || opcode == 31 || opcode == 34 ? 0x80 : 0xc0;
    uint8_t expected = opcode == 20 || opcode == 33 ? 0 : mask == 0x80 ? 0x80 : 0x40;
    uint8_t masked = (uint8_t)(flags & mask); /* fc98 precedes arg1. */
    uint32_t operand;
    if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800fc9cu, &operand, failure)) {
        return *failure;
    }
    bool taken = masked == expected && context->level >= operand;
    uint32_t start = 0x8800fc74u;
    if (opcode == 19 || opcode == 20) {
        start = 0x8800fc7cu;
        uint32_t pc = opcode == 19 ? 0x8800fbccu : 0x8800fbe4u;
        ki_cpu_ai_cycles_span(cycles, pc, pc + 12, start);
    } else if (current) {
        start = 0x8800fc98u;
        if (opcode != 34) {
            uint32_t pc = opcode == 32 ? 0x8800fbc0u : 0x8800fbd8u;
            ki_cpu_ai_cycles_span(cycles, pc, pc + 12, 0x8800fc50u);
            ki_cpu_ai_cycles_span(cycles, 0x8800fc50u, 0x8800fc58u, start);
        }
    }
    ki_cpu_ai_cycles_span(cycles, start, 0x8800fcb0u,
                          masked == expected ? 0x8800fcb0u : 0x8800f394u);
    if (masked == expected) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fcb0u, 0x8800fcc4u, taken ? 0x8800fcc4u : 0x8800f394u);
    }
    if (taken) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fcc4u, 0x8800fcccu, 0x8800f394u);
    }
    return pointer_branch(context, local_pc, taken, 0x8800fcc8u);
}

/* 22/24: branch on the level. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_level_branch(KiCpuAiInitialContext *context,
                                                           KiCpuAiVmDirectContext *vm,
                                                           uint32_t local_pc, uint32_t opcode,
                                                           KiCpuAiInitialResult *failure) {
    uint32_t operand;
    uint8_t level = 0;
    if (opcode == 22) {
        level = context->level; /* fcd0 precedes arg1. */
    }
    uint32_t source = opcode == 22 ? 0x8800fcd8u : 0x8800fce0u;
    if (!read_value(context, local_pc + 1u, 1, local_pc, source, &operand, failure)) {
        return *failure;
    }
    if (opcode == 24) {
        level = context->level; /* fce4 follows24's read. */
    }
    bool taken = level >= operand;
    if (opcode == 22) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fcccu, 0x8800fcdcu, 0x8800fb6cu);
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb6cu, 0x8800fb80u,
                              taken ? 0x8800fb80u : 0x8800f394u);
        if (taken) {
            ki_cpu_ai_cycles_span(context->cycles, 0x8800fb80u, 0x8800fb88u, 0x8800f394u);
        }
    } else {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fcdcu, 0x8800fcfcu,
                              taken ? 0x8800fcfcu : 0x8800f394u);
        if (taken) {
            taken = (vm->actors[1u - vm->self_slot].flags & 0x10u) != 0;
            ki_cpu_ai_cycles_span(context->cycles, 0x8800fcfcu, 0x8800fd0cu,
                                  taken ? 0x8800fd0cu : 0x8800f394u);
            if (taken) {
                ki_cpu_ai_cycles_span(context->cycles, 0x8800fd0cu, 0x8800fd14u, 0x8800f394u);
            }
        }
    }
    return pointer_branch(context, local_pc, taken, opcode == 22 ? 0x8800fb84u : 0x8800fd10u);
}

/* 25, fd28: wait while a delayed hint names one of three categories. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_hint_wait(KiCpuAiInitialContext *context,
                                                        uint32_t local_pc,
                                                        KiCpuAiInitialResult *failure) {
    KiCpuAiCycles *cycles = context->cycles;
    if (!context->self_hint) {
        ki_cpu_ai_cycles_missing(cycles, 0x8800fd28u);
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_STATE, local_pc, 0x8800fd28u, 0);
    }
    bool waiting = context->self_hint->delay == 1;
    ki_cpu_ai_cycles_span(cycles, 0x8800fd28u, 0x8800fd38u, waiting ? 0x8800fd38u : 0x8800fd68u);
    if (waiting) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fd38u, 0x8800fd3cu, 0x8800fd3cu);
        uint8_t category = context->self_hint->category; /* fd38, once. */
        static const uint32_t sources[] = {0x8800fd3cu, 0x8800fd48u, 0x8800fd54u};
        for (unsigned i = 0; i < 3; ++i) {
            uint32_t operand;
            if (!read_value(context, local_pc + i + 1u, 1, local_pc, sources[i], &operand,
                            failure)) {
                return *failure;
            }
            uint32_t end = sources[i] + 12;
            ki_cpu_ai_cycles_span(cycles, sources[i], end,
                                  operand == category ? 0x8800fd60u
                                  : i == 2            ? 0x8800fd68u
                                                      : end);
            if (operand == category) {
                ki_cpu_ai_cycles_span(cycles, 0x8800fd60u, 0x8800fd68u, 0x8800f3ecu);
                return result(KI_CPU_AI_INITIAL_RETURN_WAIT, local_pc, 0x8800f3ecu, 0);
            }
        }
    }
    ki_cpu_ai_cycles_span(cycles, 0x8800fd68u, 0x8800fd70u, 0x8800f394u);
    return result(KI_CPU_AI_INITIAL_CONTINUE, local_pc + 4u, 0x8800f394u, 0);
}

/* 27..29: branch on the nearest objects. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_object_branch(KiCpuAiInitialContext *context,
                                                            KiCpuAiVmDirectContext *vm,
                                                            KiCpuAiVmRecord *record,
                                                            uint32_t local_pc, uint32_t opcode,
                                                            KiCpuAiInitialResult *failure) {
    uint32_t source = opcode == 27 ? 0x8800fd70u : opcode == 28 ? 0x8800fd90u : 0x8800fdd0u;
    const KiCpuAiObjectsContext *objects = context->objects;
    if (!objects || objects->record != record || objects->self_slot != vm->self_slot) {
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_STATE, local_pc, source, 0);
    }
    KiCpuAiCycles *cycles = context->cycles;
    ki_cpu_ai_cycles_span(cycles, source, source + 8u, 0x8800fe68u);
    KiCpuAiObjectsResult scan = ki_cpu_ai_objects_scan_with_cycles(objects, cycles, source + 8u);
    if (scan.status != KI_CPU_AI_OBJECTS_OK) {
        return result(scan.status == KI_CPU_AI_OBJECTS_UNSUPPORTED_READ
                          ? KI_CPU_AI_INITIAL_UNSUPPORTED_READ
                          : KI_CPU_AI_INITIAL_UNSUPPORTED_STATE,
                      local_pc, scan.source_address, scan.read_address);
    }
    if (opcode == 27) { /* fd70..fd8c never loads arg1. */
        bool marked = scan.marker == 0x0c;
        ki_cpu_ai_cycles_span(cycles, 0x8800fd78u, 0x8800fd84u, marked ? 0x8800fd14u : 0x8800fd84u);
        if (marked) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fd14u, 0x8800fd28u, 0x8800f394u);
        } else {
            ki_cpu_ai_cycles_span(cycles, 0x8800fd84u, 0x8800fd90u, 0x8800fb6cu);
            ki_cpu_ai_cycles_span(cycles, 0x8800fb6cu, 0x8800fb80u, 0x8800f394u);
        }
        return pointer_branch(context, local_pc, marked, 0x8800fd24u);
    }
    uint32_t operand;
    if (opcode == 28) {
        if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800fd98u, &operand, failure)) {
            return *failure;
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800fd98u, 0x8800fda8u,
                              operand == 255 ? 0x8800fda8u : 0x8800fdb4u);
        if (operand == 255) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fda8u, 0x8800fdb4u,
                                  scan.second != KI_CPU_AI_OBJECT_SENTINEL ? 0x8800fd14u
                                                                           : 0x8800fdb4u);
        }
        if (operand == 255 && scan.second != KI_CPU_AI_OBJECT_SENTINEL) {
            ki_cpu_ai_cycles_span(cycles, 0x8800fd14u, 0x8800fd28u, 0x8800f394u);
            return pointer_branch(context, local_pc, true, 0x8800fd24u);
        }
        ki_cpu_ai_cycles_span(cycles, 0x8800fdb4u, 0x8800fdb8u, 0x8800fdb8u);
    } else {
        ki_cpu_ai_cycles_span(cycles, 0x8800fdd8u, 0x8800fde0u, 0x8800fdb8u);
    }
    /* fd98 and fdb8 load separately; the byte may change between them. */
    if (!read_value(context, local_pc + 1u, 1, local_pc, 0x8800fdb8u, &operand, failure)) {
        return *failure;
    }
    uint32_t doubled = operand * 2u, threshold = doubled * doubled;
    uint32_t metric = opcode == 28 ? scan.second : scan.nearest;
    bool taken = (int32_t)threshold >= signed_word(metric);
    ki_cpu_ai_cycles_charge(cycles, 0x8800fdb8u, 0x8800fdd0u, 0x8800fb6cu, 6 + 2);
    ki_cpu_ai_cycles_span(cycles, 0x8800fb6cu, 0x8800fb80u, taken ? 0x8800fb80u : 0x8800f394u);
    if (taken) {
        ki_cpu_ai_cycles_span(cycles, 0x8800fb80u, 0x8800fb88u, 0x8800f394u);
    }
    return pointer_branch(context, local_pc, taken, 0x8800fb84u);
}

/* 14, 17, 18, 23 and 30: distance, random and plain branches. */
KI_ALWAYS_INLINE KiCpuAiInitialResult initial_distance_branch(KiCpuAiInitialContext *context,
                                                              KiCpuAiVmDirectContext *vm,
                                                              uint32_t local_pc, uint32_t opcode,
                                                              KiCpuAiInitialResult *failure) {
    uint32_t operand = 0, source = opcode == 14   ? 0x8800fb54u
                                   : opcode == 17 ? 0x8800fb88u
                                   : opcode == 18 ? 0x8800fb9cu
                                                  : 0x8800fde0u;
    if (opcode != 23 &&
        !read_value(context, local_pc + 1u, 1, local_pc, source, &operand, failure)) {
        return *failure;
    }
    bool taken = true;
    if (opcode == 14) {
        taken = vm->globals.distance <= (int32_t)((operand + context->opponent_size) << 8);
    } else if (opcode == 17) {
        taken = vm->globals.distance >= (int32_t)(operand << 12);
    } else if (opcode == 18 && operand != 255) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb9cu, 0x8800fbb0u, 0x8800fbb0u);
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fbb0u, 0x8800fbb8u, 0x88005bdcu);
        uint32_t draw;
        if (!ki_cpu_ai_random_request(vm->random, vm->random_checked, vm->random_context, &draw)) {
            return result(KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM, local_pc, 0x8800fbb0u, 0);
        }
        taken = (draw & 255u) <= operand;
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fbb8u, 0x8800fbc0u, 0x8800fb6cu);
    } else if (opcode == 18) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb9cu, 0x8800fbb0u, 0x8800fb6cu);
    }
    if (opcode == 14) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb50u, 0x8800fb6cu, 0x8800fb6cu);
    }
    if (opcode == 17) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb88u, 0x8800fb9cu, 0x8800fb6cu);
    }
    if (opcode == 14 || opcode == 17 || opcode == 18) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fb6cu, 0x8800fb80u,
                              taken ? 0x8800fb80u : 0x8800f394u);
        if (taken) {
            ki_cpu_ai_cycles_span(context->cycles, 0x8800fb80u, 0x8800fb88u, 0x8800f394u);
        }
    } else if (opcode == 23) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fd14u, 0x8800fd28u, 0x8800f394u);
    }
    if (opcode == 30) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800fde0u, 0x8800fe00u, 0x8800f394u);
    }
    uint32_t next = (local_pc + 8u) & ~UINT32_C(3);
    if (taken) {
        source = opcode == 23 ? 0x8800fd24u : opcode == 30 ? 0x8800fdf4u : 0x8800fb84u;
        if (!read_value(context, next - 4u, 4, next, source, &next, failure)) {
            return *failure;
        }
    }
    return result(KI_CPU_AI_INITIAL_CONTINUE, next, 0x8800f394u, 0);
}

static KiCpuAiInitialResult initial_step(KiCpuAiInitialContext *context, uint32_t local_pc,
                                         bool observe_zero) {
    assert(context && context->vm && context->vm->record && context->vm->actors &&
           context->vm->self_slot < 2);
    KiCpuAiVmDirectContext *vm = context->vm;
    KiCpuAiVmRecord *record = vm->record;
    KiCpuAiInitialResult failure;
    uint32_t opcode;
    if (!read_value(context, local_pc, 1, local_pc, 0x8800f394u, &opcode, &failure)) {
        return failure;
    }
    if (!opcode) {
        if (observe_zero) {
            ki_cpu_ai_cycles_span(context->cycles, 0x8800f394u, 0x8800f3a0u, 0x8800f238u);
        } else {
            ki_cpu_ai_cycles_missing(context->cycles, 0x8800f398u);
        }
        return result(KI_CPU_AI_INITIAL_CATEGORY_POLICY_REQUIRED, local_pc, 0x8800f238u, 0);
    }
    record->bytes[4] = (uint8_t)opcode; /* f3ac precedes dispatch-table load. */
    if (opcode > 39) {
        ki_cpu_ai_cycles_missing(context->cycles, 0x8800f3b4u);
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_DISPATCH, local_pc, 0x8800f3b4u,
                      0x8800f634u + opcode * 4u);
    }
    put_word(record->bytes, local_pc); /* f3b8, only for nonzero known dispatch. */
    /* Initial targets for paths with cycle accounting. Keep the original
     * dispatch load boundary for unsupported timing. */
    static const uint32_t targets[40] = {
        [1] = 0x8800f7c0u,  [2] = 0x8800fb14u,  [3] = 0x8800fb1cu,  [4] = 0x8800f7c0u,
        [5] = 0x8800f7a0u,  [6] = 0x8800f3c4u,  [7] = 0x8800faf0u,  [8] = 0x8800f7b0u,
        [9] = 0x8800f7b0u,  [10] = 0x8800f7b0u, [11] = 0x8800f7b8u, [12] = 0x8800f3c4u,
        [13] = 0x8800ff7cu, [14] = 0x8800fb50u, [15] = 0x8800f7b8u, [16] = 0x8800fae0u,
        [17] = 0x8800fb88u, [18] = 0x8800fb9cu, [19] = 0x8800fbccu, [20] = 0x8800fbe4u,
        [21] = 0x8800fc58u, [22] = 0x8800fcccu, [23] = 0x8800fd14u, [24] = 0x8800fcdcu,
        [25] = 0x8800fd28u, [26] = 0x8800f778u, [27] = 0x8800fd70u, [28] = 0x8800fd90u,
        [29] = 0x8800fdd0u, [30] = 0x8800fde0u, [31] = 0x8800fbf0u, [32] = 0x8800fbc0u,
        [33] = 0x8800fbd8u, [34] = 0x8800fc38u, [35] = 0x8800f780u, [36] = 0x8800f7a0u,
        [37] = 0x8800f770u, [38] = 0x8800f770u, [39] = 0x8800f7c0u};
    if (targets[opcode]) {
        ki_cpu_ai_cycles_span(context->cycles, 0x8800f394u, 0x8800f3c4u, targets[opcode]);
    } else {
        ki_cpu_ai_cycles_missing(context->cycles, 0x8800f3b4u);
    }
    switch (opcode) {
    case 2:
    case 3:
        return initial_actor_branch(context, vm, local_pc, opcode, &failure);
    case 6:
    case 12:
        return initial_direct(vm, record, context->cycles);
    case 1:
    case 4:
    case 5:
    case 8:
    case 9:
    case 10:
    case 11:
    case 15:
    case 26:
    case 35:
    case 36:
    case 37:
    case 38:
    case 39:
        return initial_timed_setup(context, vm, record);
    case 7:
        return initial_window(context, record, local_pc, &failure);
    case 13:
        return initial_select(context, vm, record, local_pc, &failure);
    case 16: {
        KiCpuAiCycles *cycles = context->cycles;
        ki_cpu_ai_cycles_span(cycles, 0x8800fae0u, 0x8800fae8u, 0x880058a0u);
        ki_cpu_ai_vm_facing_cycles(vm, cycles, 0x8800fae8u);
        ki_cpu_ai_cycles_span(cycles, 0x8800fae8u, 0x8800faf0u, 0x8800f394u);
        ki_cpu_ai_vm_facing_point(vm); /* fae0; byte1 is not an operand read. */
        return result(KI_CPU_AI_INITIAL_CONTINUE, local_pc + 2u, 0x8800f394u, 0);
    }
    case 19:
    case 20:
    case 21:
    case 31:
    case 32:
    case 33:
    case 34:
        return initial_flag_branch(context, vm, record, local_pc, opcode, &failure);
    case 22:
    case 24:
        return initial_level_branch(context, vm, local_pc, opcode, &failure);
    case 25:
        return initial_hint_wait(context, local_pc, &failure);
    case 27:
    case 28:
    case 29:
        return initial_object_branch(context, vm, record, local_pc, opcode, &failure);
    case 14:
    case 17:
    case 18:
    case 23:
    case 30:
        return initial_distance_branch(context, vm, local_pc, opcode, &failure);
    default:
        assert(false); /* 1..39 are handled; unknown opcodes stopped above. */
        return result(KI_CPU_AI_INITIAL_UNSUPPORTED_HANDLER, local_pc, 0, 0);
    }
}

KiCpuAiInitialResult ki_cpu_ai_initial_step(KiCpuAiInitialContext *context, uint32_t local_pc) {
    return initial_step(context, local_pc, false);
}

KiCpuAiInitialResult ki_cpu_ai_initial_step_with_zero_cycles(KiCpuAiInitialContext *context,
                                                             uint32_t local_pc) {
    return initial_step(context, local_pc, true);
}
