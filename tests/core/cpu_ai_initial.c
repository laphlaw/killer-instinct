/* Initial source-boundary contracts, not whole AI/clock acceptance.
 * Optional argv[1]: CPU_AI_INITIAL_FIXTURES_V1/V2 flat original pre/post cases.
 * CASE label/localPC/slot/status/nextPC/source/read; PRE_ACTORS128 words;
 * PRE_RECORD8; GLOBALS7; SIZE byte; V2 adds explicit LEVEL byte after SIZE;
 * LATCH before/after; SHARED flag with optional
 * PRE_SHARED416; READER0 sparse-only/1 compiled-data fallback; MEMORY n addr/byte;
 * DRAWS n words; READS n addresses (ffffffff skips sequence comparison);
 * POST_ACTORS128; POST_RECORD8; optional POST_SHARED416; END_CASE. Numbers hex;
 * CASE label is one descriptive token, retaining natural/conditioned provenance.
 */
#include "core/ai/cpu_ai_initial.h"
#include "core/ai/cpu_ai_data.h"
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY = 8192 };

static const uint32_t CODE = 0x88082000u;
static const uint32_t ROOT = 0x88034000u;
static const uint32_t LIST = 0x88034500u;

typedef struct {
    uint32_t address[CAPACITY];
    uint8_t value[CAPACITY];
    unsigned count;
} Memory;

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiVmActor actors[2];
    KiCpuAiSelectorState shared;
    KiCpuAiVmDirectContext vm;
    KiCpuAiInitialContext initial;
    KiCpuAiHint hint;
    Memory memory;
    uint8_t latch;
    uint32_t draws[256], reads[CAPACITY];
    unsigned draw_count, draw_index, read_count;
    bool original_data, check_selector_order, check_branch_order;
    uint32_t mutate_operand_address;
    uint8_t operand_level;
    bool change_operand_level, change_operand_flags, change_operand_hint;
    bool check_random31, change_draw_height, change_draw_level;
    uint8_t draw_level;
    unsigned actor_read_count, actor_slot;
    uint8_t actor_offset;
    uint32_t actor_pc, change_actor_address;
    uint8_t actor_byte_after_operands;
    bool reject_actor_read;
    KiCpuAiObjectsContext objects;
    uint32_t object_pc, object_failed_address, repeated_address;
    uint8_t repeated_value;
    unsigned object_reads, object_types, repeated_reads;
    bool objects_finished;
} Fixture;

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static void memory_byte(Memory *m, uint32_t address, uint8_t value) {
    for (unsigned i = 0; i < m->count; ++i) {
        if (m->address[i] == address) {
            m->value[i] = value;
            return;
        }
    }
    assert(m->count < CAPACITY);
    m->address[m->count] = address;
    m->value[m->count++] = value;
}

static void memory_word(Memory *m, uint32_t address, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        memory_byte(m, address + i, (uint8_t)(value >> (i * 8u)));
    }
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *f = opaque;
    assert(f->read_count < CAPACITY);
    f->reads[f->read_count++] = address;
    if (f->initial.objects && address == f->object_pc + 1u) {
        assert(f->objects_finished);
    }
    if (address == f->mutate_operand_address) {
        if (f->change_operand_level) {
            f->initial.level = f->operand_level;
        }
        if (f->change_operand_flags) {
            f->actors[1u - f->vm.self_slot].flags = 0;
            memset(f->record.bytes + 0x10, 0, 4);
        }
        if (f->change_operand_hint) {
            f->hint.category = 99;
        }
        if (f->change_actor_address) {
            memory_byte(&f->memory, f->change_actor_address, f->actor_byte_after_operands);
        }
    }
    for (unsigned i = 0; i < f->memory.count; ++i) {
        if (f->memory.address[i] == address) {
            *value = f->memory.value[i];
            if (address == f->repeated_address && ++f->repeated_reads == 1) {
                memory_byte(&f->memory, address, f->repeated_value);
            }
            return true;
        }
    }
    return f->original_data && ki_cpu_ai_data_read_byte(NULL, address, value);
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    if (f->check_selector_order) {
        assert(f->latch == 1);
        assert(word(f->record.bytes) == CODE && f->record.bytes[4] == 13);
        assert(f->record.bytes[0x18] == 2 && !f->record.bytes[0x19]);
    }
    if (f->check_branch_order) {
        assert(word(f->record.bytes) == CODE && f->record.bytes[4] == 18);
    }
    if (f->check_random31) {
        assert(word(f->record.bytes) == CODE && f->record.bytes[4] == 31);
        assert(f->read_count == 1); /* RNG precedes arg1 and the lock gate. */
    }
    if (f->change_draw_height) {
        f->actors[1u - f->vm.self_slot].height = 1;
    }
    if (f->change_draw_level) {
        f->initial.level = f->draw_level;
    }
    assert(f->draw_index < f->draw_count);
    return f->draws[f->draw_index++];
}

static void initialize(Fixture *f, uint8_t opcode) {
    memset(f, 0, sizeof(*f));
    memset(f->record.bytes, 0xa5, sizeof(f->record.bytes));
    put_word(f->record.bytes, 0x12345678u);
    f->actors[0].character = 2;
    f->actors[0].action_mask = 63;
    f->actors[0].cooldown = 17;
    f->vm = (KiCpuAiVmDirectContext){.record = &f->record,
                                     .actors = f->actors,
                                     .read_byte = read_byte,
                                     .read_context = f,
                                     .random = draw,
                                     .random_context = f};
    f->initial = (KiCpuAiInitialContext){.vm = &f->vm,
                                         .shared = &f->shared,
                                         .opponent_size = 9,
                                         .selection_latch = &f->latch,
                                         .self_hint = &f->hint};
    memory_byte(&f->memory, CODE, opcode);
}

static void expect_prefix(const Fixture *f, uint32_t cursor, uint8_t opcode) {
    assert(word(f->record.bytes) == cursor && f->record.bytes[4] == opcode);
    if (f->initial.objects) {
        for (unsigned i = 5; i < sizeof(f->record.bytes); ++i) {
            assert(f->record.bytes[i] ==
                   0xa5); /* Object wrappers only store the dispatcher prefix. */
        }
    }
}

static bool read_actor_byte(void *opaque, unsigned slot, uint8_t offset, uint8_t *value) {
    Fixture *f = opaque;
    assert(f->read_count == 4); /* All three operand reads precede fb30. */
    for (unsigned i = 0; i < 4; ++i) {
        assert(f->reads[i] == f->actor_pc + i);
    }
    assert(word(f->record.bytes) == f->actor_pc);
    assert(f->record.bytes[4] == 2 || f->record.bytes[4] == 3);
    ++f->actor_read_count;
    f->actor_slot = slot;
    f->actor_offset = offset;
    return !f->reject_actor_read && read_byte(f, 0x8808bc00u + slot * 0x100u + offset, value);
}

static bool read_object_field(void *opaque, unsigned index, uint8_t offset, unsigned width,
                              uint32_t *value) {
    Fixture *f = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    assert(f->read_count == 1 && f->reads[0] == f->object_pc);
    expect_prefix(f, f->object_pc, f->record.bytes[4]);
    assert(f->record.bytes[4] >= 27 && f->record.bytes[4] <= 29);
    uint32_t address = 0x8808bc00u + index * 0x100u + offset;
    ++f->object_reads;
    if (address == f->object_failed_address) {
        return false;
    }
    if (index >= 2 && offset == 0) {
        ++f->object_types;
        if (index == 31) {
            f->objects_finished = true; /* Tests leave slot31 empty. */
        }
    }
    uint32_t raw = 0;
    for (unsigned j = 0; j < width; ++j) {
        bool found = false;
        for (unsigned i = 0; i < f->memory.count; ++i) {
            if (f->memory.address[i] == address + j) {
                raw |= (uint32_t)f->memory.value[i] << (8u * j);
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    *value = raw;
    return true;
}

static void object_pool(Fixture *f, uint8_t opcode, unsigned slot, uint32_t pc) {
    initialize(f, 0);
    f->vm.self_slot = slot;
    f->object_pc = pc;
    memory_byte(&f->memory, pc, opcode);
    f->objects = (KiCpuAiObjectsContext){.record = &f->record,
                                         .opponent_size = &f->initial.opponent_size,
                                         .self_slot = slot,
                                         .read_field = read_object_field,
                                         .read_context = f};
    f->initial.objects = &f->objects;
    for (unsigned i = 2; i < 32; ++i) {
        memory_byte(&f->memory, 0x8808bc00u + i * 0x100u, 0);
    }
    uint32_t self = 0x8808bc00u + slot * 0x100u;
    memory_word(&f->memory, self + 0x68u, 0);
    memory_word(&f->memory, self + 4u, 0);
    memory_word(&f->memory, self + 8u, 0);
}

static void qualifying_object(Fixture *f, unsigned index, uint32_t x, uint8_t marker) {
    uint32_t base = 0x8808bc00u + index * 0x100u;
    memory_byte(&f->memory, base, 0x12);
    memory_byte(&f->memory, base + 0x61u, 0x13);
    memory_byte(&f->memory, base + 0x54u, (uint8_t)(1u - f->vm.self_slot));
    memory_word(&f->memory, base + 0x68u, 0);
    memory_byte(&f->memory, base + 0x24u, 0);
    memory_byte(&f->memory, base + 0x8au, marker);
    memory_word(&f->memory, base + 4u, x * 256u);
    memory_word(&f->memory, base + 8u, 0);
}

static void object_wrapper_branches(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned a = 0; a < 2; ++a) {
            uint32_t pc = CODE + a * 2u, next = (pc + 8u) & ~UINT32_C(3);
            object_pool(&f, 27, slot, pc);
            KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == next);
            assert(f.read_count == 1 && f.object_reads == 30 && f.object_types == 30);
            expect_prefix(&f, pc, 27); /* Arg1 deliberately unavailable. */
            object_pool(&f, 27, slot, pc);
            qualifying_object(&f, 2, 20000, 0x0c); /* Marker with both metrics still sentinel. */
            memory_word(&f.memory, next - 4u, 3);
            r = ki_cpu_ai_initial_step(&f.initial, pc);
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == 3);
            assert(f.read_count == 5 && f.object_types == 30);
            expect_prefix(&f, pc, 27);

            object_pool(&f, 28, slot, pc);
            qualifying_object(&f, 2, 1, 0);
            qualifying_object(&f, 3, 2, 0);
            memory_byte(&f.memory, pc + 1u, 255);
            memory_word(&f.memory, next - 4u, 2);
            f.repeated_address = pc + 1u;
            f.repeated_value = 0;
            r = ki_cpu_ai_initial_step(&f.initial, pc);
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == 2);
            assert(f.repeated_reads == 1 && f.read_count == 6); /* Special255 path never rereads. */
            expect_prefix(&f, pc, 28);
            object_pool(&f, 28, slot, pc);
            qualifying_object(&f, 2, 1, 0);
            qualifying_object(&f, 3, 2, 0);
            memory_byte(&f.memory, pc + 1u, 0);
            memory_word(&f.memory, next - 4u, 1);
            f.repeated_address = pc + 1u;
            f.repeated_value = 1;
            r = ki_cpu_ai_initial_step(&f.initial, pc);
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == 1);
            assert(f.repeated_reads == 2 && f.read_count == 7); /* Second read gives threshold4. */
            expect_prefix(&f, pc, 28);
            object_pool(&f, 28, slot, pc);
            memory_byte(&f.memory, pc + 1u, 255);
            f.repeated_address = pc + 1u;
            f.repeated_value = 0;
            r = ki_cpu_ai_initial_step(&f.initial, pc);
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == next);
            assert(f.repeated_reads == 2 &&
                   f.read_count == 3); /* Sentinel still takes ordinary reread. */

            const uint32_t xs[] = {46341, 65536, 1, 2};
            for (unsigned i = 0; i < sizeof(xs) / sizeof(*xs); ++i) {
                object_pool(&f, 29, slot, pc);
                qualifying_object(&f, 2, xs[i], 0);
                memory_byte(&f.memory, pc + 1u, i == 3 ? 1 : 0);
                bool taken = i != 2;
                if (taken) {
                    memory_word(&f.memory, next - 4u, 3);
                }
                r = ki_cpu_ai_initial_step(&f.initial, pc);
                assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == (taken ? 3u : next));
                assert(f.read_count == (taken ? 6u : 2u));
                expect_prefix(&f, pc, 29);
                /* 46341^2 is signed negative;65536^2 wraps0;2^2 equals threshold4. */
            }
        }
    }
    for (unsigned op = 27; op <= 29; ++op) {
        object_pool(&f, (uint8_t)op, 0, CODE);
        qualifying_object(&f, 2, 1, 0x0c);
        qualifying_object(&f, 3, 2, 0);
        f.object_failed_address = 0x8808bf04u;
        KiCpuAiVmRecord expected = f.record;
        put_word(expected.bytes, CODE);
        expected.bytes[4] = (uint8_t)op;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.next_pc == CODE);
        assert(r.source_address == 0x8800ff04u && r.read_address == f.object_failed_address);
        assert(f.object_types == 2 && f.read_count == 1 && !f.objects_finished);
        assert(!memcmp(&expected, &f.record, sizeof(expected)) && !f.draw_index);
    }
    for (unsigned op = 28; op <= 29; ++op) {
        object_pool(&f, (uint8_t)op, 0, CODE); /* Operand failure occurs AFTER all30 type reads. */
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE + 1u);
        assert(r.source_address == (op == 28 ? 0x8800fd98u : 0x8800fdb8u));
        assert(f.object_types == 30);
        expect_prefix(&f, CODE, (uint8_t)op);
    }
    object_pool(&f, 28, 0, CODE);
    KiCpuAiVmRecord other = f.record;
    f.objects.record = &other;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fd90u);
    assert(!f.object_reads);
    expect_prefix(&f, CODE, 28);
    object_pool(&f, 29, 0, CODE);
    f.objects.self_slot = 1;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fdd0u &&
           !f.object_reads);
    object_pool(&f, 27, 0, CODE);
    f.objects.opponent_size = NULL;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fe70u);
    assert(r.read_address == 0x88088518u && !f.object_reads);
    object_pool(&f, 27, 0, CODE);
    f.objects.read_field = NULL;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fea0u);
    assert(r.read_address == 0x8808be00u && !f.object_reads);

    for (unsigned special = 0; special < 2; ++special) {
        object_pool(&f, 28, 0, CODE);
        qualifying_object(&f, 2, 1, 0);
        qualifying_object(&f, 3, 2, 0);
        memory_byte(&f.memory, CODE + 1u, special ? 255 : 1);
        memory_byte(&f.memory, CODE + 4u, 3); /* Partial target read retains B8 localPC. */
        r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.next_pc == CODE + 8u);
        assert(r.source_address == (special ? 0x8800fd24u : 0x8800fb84u));
        assert(r.read_address == CODE + 5u);
        expect_prefix(&f, CODE, 28);
    }
}

static void actor_byte_branches(void) {
    static const struct {
        uint8_t byte, mask, expected;
        bool taken;
    } cases[] = {{0xa5, 0xf0, 0xa0, true}, {0xa5, 0xf0, 0xa5, false}, {0xff, 0, 0, true},
                 {0xff, 0, 0x80, false},   {0x80, 0x80, 0x80, true},  {0x7f, 0x80, 0, true},
                 {0, 0xff, 1, false}};

    Fixture f;
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned op = 2; op <= 3; ++op) {
            unsigned selected = op == 2 ? 1u - self : self;
            for (unsigned a = 0; a < 2; ++a) {
                uint32_t pc = CODE + a * 2u, next = (pc + 10u) & ~UINT32_C(3);
                for (unsigned edge = 0; edge < 2; ++edge) {
                    uint8_t offset = edge ? 255 : 0;
                    uint32_t actor_address = 0x8808bc00u + selected * 0x100u + offset;
                    for (unsigned c = 0; c < sizeof(cases) / sizeof(*cases); ++c) {
                        initialize(&f, 0);
                        f.vm.self_slot = self;
                        f.actor_pc = pc;
                        f.initial.read_actor_byte = read_actor_byte;
                        f.initial.actor_read_context = &f;
                        memory_byte(&f.memory, pc, (uint8_t)op);
                        memory_byte(&f.memory, pc + 1u, offset);
                        memory_byte(&f.memory, pc + 2u, cases[c].mask);
                        memory_byte(&f.memory, pc + 3u, cases[c].expected);
                        memory_byte(&f.memory, actor_address, cases[c].byte);
                        if (cases[c].taken) {
                            memory_word(&f.memory, next - 4u, 3);
                        }
                        KiCpuAiVmRecord expected_record = f.record;
                        put_word(expected_record.bytes, pc);
                        expected_record.bytes[4] = (uint8_t)op;
                        KiCpuAiVmActor before[2];
                        memcpy(before, f.actors, sizeof(before));
                        KiCpuAiCycles cycles = {0};
                        f.initial.cycles = &cycles;
                        ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
                        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
                        ki_cpu_ai_cycles_finish(&cycles, 0x8800f394u);
                        assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
                        assert(cycles.elapsed_cycles ==
                               (op == 2 ? 24u : 23u) + (cases[c].taken ? 2u : 0u));
                        assert(r.status == KI_CPU_AI_INITIAL_CONTINUE);
                        assert(r.next_pc == (cases[c].taken ? 3u : next));
                        assert(r.source_address == 0x8800f394u && !r.read_address);
                        assert(f.actor_read_count == 1 && f.actor_slot == selected &&
                               f.actor_offset == offset);
                        assert(f.read_count == (cases[c].taken ? 9u : 5u));
                        assert(f.reads[4] == actor_address);
                        if (cases[c].taken) {
                            for (unsigned i = 0; i < 4; ++i) {
                                assert(f.reads[5u + i] == next - 4u + i);
                            }
                        }
                        assert(!memcmp(&f.record, &expected_record, sizeof(expected_record)));
                        assert(!memcmp(f.actors, before, sizeof(before)) && !f.draw_index);
                    }
                }
            }
        }
    }
    const uint32_t operand_sources[] = {0x8800fb20u, 0x8800fb24u, 0x8800fb28u};
    for (unsigned missing = 1; missing <= 3; ++missing) {
        initialize(&f, 2);
        f.initial.read_actor_byte = read_actor_byte;
        f.initial.actor_read_context = &f;
        f.actor_pc = CODE;
        for (unsigned i = 1; i < missing; ++i) {
            memory_byte(&f.memory, CODE + i, 255);
        }
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.next_pc == CODE);
        assert(r.source_address == operand_sources[missing - 1u] &&
               r.read_address == CODE + missing);
        assert(!f.actor_read_count && f.read_count == missing + 1u);
        expect_prefix(&f, CODE, 2);
    }
    for (unsigned mode = 0; mode < 3; ++mode) {
        initialize(&f, 3);
        f.vm.self_slot = 1;
        memory_byte(&f.memory, CODE + 1u, 255);
        memory_byte(&f.memory, CODE + 2u, 0);
        memory_byte(&f.memory, CODE + 3u, 1); /* Even an impossible match reads actor. */
        if (mode) {
            f.initial.read_actor_byte = read_actor_byte;
            f.initial.actor_read_context = &f;
        }
        f.actor_pc = CODE;
        f.reject_actor_read = mode == 1;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.next_pc == CODE);
        assert(r.source_address == 0x8800fb30u && r.read_address == 0x8808bdffu);
        assert(f.actor_read_count == (mode ? 1u : 0u));
        expect_prefix(&f, CODE, 3);
        assert(f.read_count == (mode == 2 ? 5u : 4u));
    }
    /* The borrowed owner is consulted after arg3, not cached before operands. */
    initialize(&f, 3);
    f.actor_pc = CODE;
    f.initial.read_actor_byte = read_actor_byte;
    f.initial.actor_read_context = &f;
    memory_byte(&f.memory, CODE + 1u, 0);
    memory_byte(&f.memory, CODE + 2u, 255);
    memory_byte(&f.memory, CODE + 3u, 0x80);
    memory_byte(&f.memory, 0x8808bc00u, 0);
    f.mutate_operand_address = CODE + 3u;
    f.change_actor_address = 0x8808bc00u;
    f.actor_byte_after_operands = 0x80;
    memory_byte(&f.memory, CODE + 4u, 3);
    memory_byte(&f.memory, CODE + 5u, 0);
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.next_pc == CODE + 8u);
    assert(r.source_address == 0x8800fb4cu && r.read_address == CODE + 6u);
    assert(f.actor_read_count == 1 && f.read_count == 8);
    expect_prefix(&f, CODE, 3);
}

static void prefix_and_local_cursor(void) {
    Fixture f;
    initialize(&f, 7);
    memory_byte(&f.memory, CODE + 1u, 250);
    memory_byte(&f.memory, CODE + 2u, 6);
    memory_byte(&f.memory, CODE + 4u, 0);
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 4u);
    expect_prefix(&f, CODE, 7);
    assert(f.record.bytes[0x0c] == 3 && f.record.bytes[0x0d] == 6);
    assert(f.read_count == 3); /* Opcode7 arg3 remains unread. */
    KiCpuAiVmRecord before = f.record;
    r = ki_cpu_ai_initial_step(&f.initial, r.next_pc);
    assert(r.status == KI_CPU_AI_INITIAL_CATEGORY_POLICY_REQUIRED);
    assert(r.source_address == 0x8800f238u && r.next_pc == CODE + 4u);
    assert(!memcmp(&before, &f.record, sizeof(before)));
    assert(f.actors[0].cooldown == 17 && f.record.bytes[0x1a] == 0xa5);
    initialize(&f, 27);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fd70u);
    expect_prefix(&f, CODE, 27);
    assert(f.read_count == 1);
    initialize(&f, 40);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_DISPATCH && r.source_address == 0x8800f3b4u);
    expect_prefix(&f, 0x12345678u, 40);
    assert(r.read_address == 0x8800f6d4u);
    initialize(&f, 7);
    f.vm.read_byte = NULL;
    before = f.record;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE);
    assert(!memcmp(&before, &f.record, sizeof(before)));
    initialize(&f, 7);
    memory_byte(&f.memory, CODE + 1u, 250);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE + 2u);
    assert(r.next_pc == CODE + 4u && f.record.bytes[0x0c] == 3 && f.record.bytes[0x0d] == 0xa5);
    expect_prefix(&f, CODE, 7);
}

static void pointer_branches(void) {
    Fixture f;
    for (unsigned alignment = 0; alignment < 2; ++alignment) {
        uint32_t pc = CODE + alignment * 2u, next = (pc + 8u) & ~UINT32_C(3);
        for (unsigned which = 0; which < 2; ++which) {
            initialize(&f, 0);
            memory_byte(&f.memory, pc, which ? 30 : 23);
            if (which) {
                memory_byte(&f.memory, pc + 1u, 255);
            }
            memory_word(&f.memory, next - 4u, 3);
            KiCpuAiCycles cycles = {0};
            f.initial.cycles = &cycles;
            ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
            KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
            ki_cpu_ai_cycles_finish(&cycles, 0x8800f394u);
            assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
            assert(cycles.elapsed_cycles == (which ? 20u : 17u));
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == 3);
            expect_prefix(&f, pc, which ? 30 : 23);
            assert(f.read_count == (which ? 6u : 5u));
            r = ki_cpu_ai_initial_step(&f.initial, r.next_pc);
            assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == 3);
            expect_prefix(&f, pc, which ? 30 : 23);
        }
        for (unsigned op = 14; op <= 17; op += 3) {
            for (int delta = -1; delta <= 1; ++delta) {
                initialize(&f, 0);
                memory_byte(&f.memory, pc, (uint8_t)op);
                memory_byte(&f.memory, pc + 1u, 2);
                int threshold = op == 14 ? 11 * 256 : 2 * 4096;
                f.vm.globals.distance = threshold + delta;
                bool taken = op == 14 ? delta <= 0 : delta >= 0;
                if (taken) {
                    memory_word(&f.memory, next - 4u, 0x88083456u);
                }
                KiCpuAiCycles cycles = {0};
                f.initial.cycles = &cycles;
                ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
                KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
                ki_cpu_ai_cycles_finish(&cycles, 0x8800f394u);
                assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
                assert(cycles.elapsed_cycles == (op == 14 ? 24u : 22u) + (taken ? 2u : 0u));
                assert(r.status == KI_CPU_AI_INITIAL_CONTINUE);
                assert(r.next_pc == (taken ? 0x88083456u : next));
                assert(f.read_count == (taken ? 6u : 2u)); /* No untaken target read. */
                expect_prefix(&f, pc, (uint8_t)op);
            }
        }
    }
    initialize(&f, 30); /* Even an unused arg1 is a required source read. */
    memory_word(&f.memory, CODE + 4u, CODE + 8u);
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE + 1u);
    initialize(&f, 23);
    memory_byte(&f.memory, CODE + 4u, 1);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE + 5u);
    assert(r.next_pc == CODE + 8u);
    expect_prefix(&f, CODE, 23);
    initialize(&f, 14);
    memory_byte(&f.memory, CODE + 1u, 255);
    f.vm.globals.distance = INT32_MIN;
    memory_word(&f.memory, CODE + 4u, CODE);
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE);
    f.vm.globals.distance = INT32_MAX;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE + 8u);
}

static void random_branch_order(void) {
    Fixture f;
    initialize(&f, 18);
    memory_byte(&f.memory, CODE + 1u, 255);
    memory_word(&f.memory, CODE + 4u, 2);
    f.vm.random = NULL;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == 2 && !f.draw_index);
    const uint32_t draws[] = {0, 127, 128, 0x100};
    for (unsigned i = 0; i < sizeof(draws) / sizeof(*draws); ++i) {
        initialize(&f, 18);
        memory_byte(&f.memory, CODE + 1u, 127);
        bool taken = (draws[i] & 255u) <= 127;
        if (taken) {
            memory_word(&f.memory, CODE + 4u, 1);
        }
        f.draws[0] = draws[i];
        f.draw_count = 1;
        f.check_branch_order = true;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == (taken ? 1u : CODE + 8u));
        assert(f.draw_index == 1);
        expect_prefix(&f, CODE, 18);
    }
    initialize(&f, 18);
    memory_byte(&f.memory, CODE + 1u, 0);
    f.vm.random = NULL;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM && r.source_address == 0x8800fbb0u);
    expect_prefix(&f, CODE, 18);
}

static void flag_and_level_branches(void) {
    const uint8_t opcodes[] = {19, 20, 21, 32, 33, 34};
    Fixture f;
    for (unsigned a = 0; a < 2; ++a) {
        uint32_t pc = CODE + 2u * a, next = (pc + 8u) & ~UINT32_C(3);
        for (unsigned o = 0; o < sizeof(opcodes); ++o) {
            uint8_t op = opcodes[o];
            for (unsigned bits = 0; bits < 4; ++bits) {
                for (unsigned level = 5; level <= 7; ++level) {
                    initialize(&f, 0);
                    memory_byte(&f.memory, pc, op);
                    memset(f.record.bytes + 0x10, 0, 4);
                    /* Only byte13 carries tested bits; noise must survive OR. */
                    f.record.bytes[0x10] = 8;
                    f.record.bytes[0x13] = (uint8_t)(bits << 6);
                    f.actors[1].flags = (uint8_t)(bits << 6);
                    f.initial.level = (uint8_t)level;
                    memory_byte(&f.memory, pc + 1u, 6);
                    bool flags_match = op == 19 || op == 32   ? bits == 1
                                       : op == 20 || op == 33 ? bits == 0
                                                              : (bits & 2u) != 0;
                    bool taken = flags_match && level >= 6;
                    if (taken) {
                        memory_word(&f.memory, next - 4u, 0x88083542u);
                    }
                    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
                    assert(r.status == KI_CPU_AI_INITIAL_CONTINUE);
                    assert(r.next_pc == (taken ? 0x88083542u : next));
                    assert(f.read_count == (taken ? 6u : 2u));
                    expect_prefix(&f, pc, op);
                }
            }
        }
    }
    /* Operand is still mandatory when the flags mismatch. */
    for (unsigned o = 0; o < sizeof(opcodes); ++o) {
        uint8_t op = opcodes[o];
        initialize(&f, op);
        memset(f.record.bytes + 0x10, op == 20 ? 0xc0 : 0, 4);
        f.actors[1].flags = op == 33 ? 0xc0 : 0;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ);
        assert(r.source_address == 0x8800fc9cu && r.read_address == CODE + 1u);
    }
    const uint8_t early[] = {21, 34};
    for (unsigned o = 0; o < sizeof(early); ++o) {
        initialize(&f, early[o]);
        f.vm.globals.danger_lock = 1;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 8u);
        assert(f.read_count == 1);
    }
    initialize(&f, 21);
    f.actors[1].height = -1;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE + 8u);
    assert(f.read_count == 1);
    initialize(&f, 34);
    f.actors[1].height = 1;
    f.actors[1].flags = 0x80;
    f.initial.level = 255;
    memory_byte(&f.memory, CODE + 1u, 255);
    memory_word(&f.memory, CODE + 4u, 1);
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == 1); /* No height gate. */

    /* fc98 caches masked flags before the operand callback; level is later. */
    const uint8_t cached_flags[] = {19, 32};
    for (unsigned o = 0; o < sizeof(cached_flags); ++o) {
        initialize(&f, cached_flags[o]);
        memset(f.record.bytes + 0x10, 0, 4);
        f.record.bytes[0x12] = 0x40;
        f.actors[1].flags = 0x40;
        memory_byte(&f.memory, CODE + 1u, 6);
        memory_word(&f.memory, CODE + 4u, 2);
        f.initial.level = 0;
        f.mutate_operand_address = CODE + 1u;
        f.change_operand_flags = true;
        f.change_operand_level = true;
        f.operand_level = 6;
        assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == 2);
    }
    for (unsigned byte = 0x10; byte <= 0x13; ++byte) {
        initialize(&f, 19);
        memset(f.record.bytes + 0x10, 0, 4);
        f.record.bytes[byte] = 0x40;
        f.initial.level = 6;
        memory_byte(&f.memory, CODE + 1u, 6);
        memory_word(&f.memory, CODE + 4u, 3);
        assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == 3);
    }
}

static void level_load_order_and_random31(void) {
    Fixture f;
    for (unsigned a = 0; a < 2; ++a) {
        uint32_t pc = CODE + 2u * a, next = (pc + 8u) & ~UINT32_C(3);
        for (unsigned op = 22; op <= 24; op += 2) {
            for (unsigned level = 5; level <= 7; ++level) {
                initialize(&f, 0);
                memory_byte(&f.memory, pc, (uint8_t)op);
                memory_byte(&f.memory, pc + 1u, 6);
                f.initial.level = (uint8_t)level;
                f.actors[1].flags = 0x10;
                if (level >= 6) {
                    memory_word(&f.memory, next - 4u, 3);
                }
                KiCpuAiCycles cycles = {0};
                f.initial.cycles = &cycles;
                ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
                KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, pc);
                ki_cpu_ai_cycles_finish(&cycles, 0x8800f394u);
                assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
                unsigned cost = op == 22 ? (level < 6 ? 21 : 23) : (level < 6 ? 20 : 26);
                assert(cycles.elapsed_cycles == cost);
                assert(r.status == KI_CPU_AI_INITIAL_CONTINUE);
                assert(r.next_pc == (level >= 6 ? 3u : next));
                assert(f.read_count == (level >= 6 ? 6u : 2u));
                expect_prefix(&f, pc, (uint8_t)op);
            }
        }
    }
    for (unsigned op = 22; op <= 24; op += 2) {
        initialize(&f, (uint8_t)op);
        memory_byte(&f.memory, CODE + 1u, 6);
        memory_word(&f.memory, CODE + 4u, 2);
        f.actors[1].flags = 0x10;
        f.initial.level = 5;
        f.mutate_operand_address = CODE + 1u;
        f.change_operand_level = true;
        f.operand_level = 6;
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.next_pc == (op == 22 ? CODE + 8u : 2u));
    }
    initialize(&f, 24);
    memory_byte(&f.memory, CODE + 1u, 6);
    f.initial.level = 6;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE + 8u);
    assert(f.read_count == 2); /* Level passes, required flag does not. */
    initialize(&f, 31);
    f.actors[1].height = 1;
    f.vm.random = NULL;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE + 8u);
    assert(f.read_count == 1 && !f.draw_index);
    initialize(&f, 31);
    f.vm.random = NULL;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM && r.source_address == 0x8800fbfcu);
    expect_prefix(&f, CODE, 31);
    const uint32_t values[] = {29, 30, 31, 0x11e};
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        initialize(&f, 31);
        memset(f.record.bytes + 0x10, 0, 4);
        f.record.bytes[0x11] = 0x80;
        f.initial.level = 6;
        f.draw_count = 1;
        f.draws[0] = values[i];
        f.check_random31 = true;
        bool taken = (values[i] & 255u) <= 30;
        if (taken) {
            memory_byte(&f.memory, CODE + 1u, 6);
            memory_word(&f.memory, CODE + 4u, 1);
        }
        r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == (taken ? 1u : CODE + 8u));
        assert(f.draw_index == 1 && f.read_count == (taken ? 6u : 1u));
    }
    /* Draw occurs despite later lock/history rejection, and before level read. */
    initialize(&f, 31);
    f.vm.globals.danger_lock = 1;
    f.draw_count = 1;
    f.check_random31 = true;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.next_pc == CODE + 8u && f.draw_index == 1 && f.read_count == 1);
    initialize(&f, 31);
    memset(f.record.bytes + 0x10, 0, 4);
    f.draw_count = 1;
    f.check_random31 = true;
    memory_byte(&f.memory, CODE + 1u, 0);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.next_pc == CODE + 8u && f.draw_index == 1 && f.read_count == 2);
    initialize(&f, 31);
    f.draw_count = 1;
    f.draws[0] = 255;
    f.change_draw_level = true;
    f.draw_level = 51; /* 5*51 passes all low bytes. */
    memory_byte(&f.memory, CODE + 1u, 51);
    memory_word(&f.memory, CODE + 4u, 2);
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == 2 && f.draw_index == 1);
    initialize(&f, 31);
    f.draw_count = 1;
    f.change_draw_height = true;
    assert(ki_cpu_ai_initial_step(&f.initial, CODE).next_pc == CODE + 8u);
    assert(f.draw_index == 1 && f.read_count == 1); /* fc68 rereads height. */
}

static void hint_short_circuit_and_facing(void) {
    Fixture f;
    initialize(&f, 25);
    f.initial.self_hint = NULL;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_STATE && r.source_address == 0x8800fd28u);
    expect_prefix(&f, CODE, 25);
    const uint8_t delays[] = {0, 2, 255};
    for (unsigned i = 0; i < sizeof(delays); ++i) {
        initialize(&f, 25);
        f.hint.delay = delays[i];
        KiCpuAiHint before = f.hint;
        r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 4u);
        assert(f.read_count == 1 && !memcmp(&f.hint, &before, sizeof(before)));
    }
    for (unsigned match = 1; match <= 3; ++match) {
        initialize(&f, 25);
        f.hint = (KiCpuAiHint){40, 1, 77};
        for (unsigned i = 1; i <= match; ++i) {
            memory_byte(&f.memory, CODE + i, i == match ? 40 : 2);
        }
        f.mutate_operand_address = CODE + 1u;
        f.change_operand_hint = true;
        r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_RETURN_WAIT && r.next_pc == CODE);
        assert(r.source_address == 0x8800f3ecu && f.read_count == match + 1u);
        expect_prefix(&f, CODE, 25);
        for (unsigned i = 5; i < sizeof(f.record.bytes); ++i) {
            assert(f.record.bytes[i] == 0xa5);
        }
        assert(f.hint.category == 99 && f.hint.delay == 1 && f.hint.cooldown == 77);
    }
    initialize(&f, 25);
    f.hint = (KiCpuAiHint){40, 1, 77};
    for (unsigned i = 1; i <= 3; ++i) {
        memory_byte(&f.memory, CODE + i, 2);
    }
    KiCpuAiHint before_hint = f.hint;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 4u && f.read_count == 4);
    assert(!memcmp(&f.hint, &before_hint, sizeof(before_hint)));
    initialize(&f, 25);
    f.hint = (KiCpuAiHint){40, 1, 77};
    memory_byte(&f.memory, CODE + 1u, 2);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.read_address == CODE + 2u);
    assert(r.source_address == 0x8800fd48u && r.next_pc == CODE);

    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned guard = 0; guard < 3; ++guard) {
            initialize(&f, 16);
            f.vm.self_slot = slot;
            KiCpuAiVmActor *self = &f.actors[slot], *other = &f.actors[1u - slot];
            self->screen_x = slot ? 0x07000000u : 0;
            other->screen_x = slot ? 0 : 0x07000000u;
            self->facing = 99;
            self->motion_axis_x = 11;
            self->motion_axis_z = 12;
            other->height = guard == 2 ? 0xfff : 0x1000;
            f.vm.globals.distance = guard == 1 ? 0xb00 : 0xaff;
            f.vm.globals.world_axis_x = 0x01234567u;
            f.vm.globals.world_axis_z = 0xfedcba98u;
            KiCpuAiVmActor before_other = *other;
            KiCpuAiVmActor expected_self = *self;
            if (guard != 0) {
                expected_self.facing = slot ? 2 : 254;
                expected_self.motion_axis_x = 0x01234567u;
                expected_self.motion_axis_z = 0xfedcba98u;
            }
            r = ki_cpu_ai_initial_step(&f.initial, CODE); /* Missing byte1 is permitted. */
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 2u);
            assert(f.read_count == 1 && !f.draw_index);
            expect_prefix(&f, CODE, 16);
            assert(!memcmp(other, &before_other, sizeof(*other)));
            assert(!memcmp(self, &expected_self, sizeof(*self)));
            assert(self->facing == (guard == 0 ? 99 : slot ? 2 : 254));
            assert(self->motion_axis_x == (guard == 0 ? 11u : 0x01234567u));
            assert(self->motion_axis_z == (guard == 0 ? 12u : 0xfedcba98u));
            assert(f.record.bytes[5] == 0xa5 && f.record.bytes[0x19] == 0xa5);
        }
    }
}

static void existing_helper_routes(void) {
    Fixture f;
    const uint8_t controls[] = {1, 4, 5, 8, 9, 10, 11, 15, 26, 35, 36, 37, 38, 39};
    for (unsigned i = 0; i < sizeof(controls); ++i) {
        initialize(&f, controls[i]);
        memory_byte(&f.memory, CODE + 1u, 0);
        memory_byte(&f.memory, CODE + 2u, 8);
        memory_byte(&f.memory, CODE + 3u, 0);
        if (controls[i] == 26) {
            f.draw_count = 1;
            f.draws[0] = 1;
        }
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        assert(r.status == KI_CPU_AI_INITIAL_TIMED_READY && r.source_address == 0x8800f3c8u);
        assert(r.next_pc == CODE + (controls[i] == 5 || controls[i] == 36 ? 2u : 4u));
        assert(word(f.record.bytes) == r.next_pc && f.record.bytes[4] == controls[i]);
        assert(f.draw_index == f.draw_count);
    }
    initialize(&f, 6);
    f.actors[0].height = 1;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_RETURN_WAIT && r.source_address == 0x8800f930u);
    expect_prefix(&f, CODE, 6);
    assert(f.read_count == 1);
    initialize(&f, 12);
    f.actors[0].height = 1;
    memory_byte(&f.memory, CODE + 1u, 35);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_RETURN_QUEUED && r.next_pc == CODE + 2u);
    assert(f.actors[0].queued_action == 35 && !f.record.bytes[5] && !f.record.bytes[0x19]);
}

static void category_edges_and_compiled_original_chain(void) {
    Fixture f;
    initialize(&f, 13);
    memory_byte(&f.memory, CODE + 1u, 2);
    memory_word(&f.memory, 0x88033d9cu + 8u, ROOT);
    memory_word(&f.memory, ROOT + 8u, LIST);
    memory_word(&f.memory, LIST, 1);
    memory_word(&f.memory, LIST + 4u, CODE + 8u);
    f.draw_count = 1;
    f.check_selector_order = true;
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == CODE + 8u);
    expect_prefix(&f, CODE, 13);
    assert(f.latch == 1 && f.draw_index == 1);
    initialize(&f, 13);
    memory_byte(&f.memory, CODE + 1u, 2);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_READ && r.source_address == 0x8800f44cu);
    assert(f.latch == 1 && f.record.bytes[0x18] == 2 && f.record.bytes[0x19] == 0);
    expect_prefix(&f, CODE, 13);
    initialize(&f, 13);
    memory_byte(&f.memory, CODE + 1u, 2);
    memory_word(&f.memory, 0x88033d9cu + 8u, ROOT);
    memory_word(&f.memory, ROOT + 8u, LIST);
    memory_word(&f.memory, LIST, 0);
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_UNSUPPORTED_COUNT && f.latch == 1);
    /* Supplied category edge followed by actual compiled shared40 bytes.
     * This is an independent data/helper composition, not a natural CPU trace. */
    initialize(&f, 13);
    memory_byte(&f.memory, CODE + 1u, 40);
    f.original_data = true;
    f.vm.random = NULL;
    r = ki_cpu_ai_initial_step(&f.initial, CODE);
    assert(r.status == KI_CPU_AI_INITIAL_CONTINUE && r.next_pc == 0x88034f34u);
    expect_prefix(&f, CODE, 13);
    r = ki_cpu_ai_initial_step(&f.initial, r.next_pc);
    assert(r.status == KI_CPU_AI_INITIAL_TIMED_READY && r.next_pc == 0x88034f38u);
    expect_prefix(&f, 0x88034f38u, 39);
    assert(f.record.bytes[5] == 230 && word(f.record.bytes + 8) == 0x200);
    assert(!f.draw_index && f.latch == 1);
}

static KiCpuAiVmActor project_actor(const uint8_t *raw) {
    return (KiCpuAiVmActor){.screen_x = word(raw + 0x68),
                            .motion_axis_x = word(raw + 0x74),
                            .motion_axis_z = word(raw + 0x78),
                            .velocity_y = signed_word(word(raw + 0x10)),
                            .height = signed_word(word(raw + 0x98)),
                            .life = (uint16_t)(raw[0x54] | (unsigned)raw[0x55] << 8),
                            .character = raw[0],
                            .facing = raw[0x24],
                            .flags = raw[0x2c],
                            .received_metadata = raw[0x47],
                            .action_mask = raw[0x50],
                            .hits = raw[0x8d],
                            .second_bar = raw[0x8f],
                            .command_gate = raw[0xa8],
                            .queued_action = raw[0xbf],
                            .danger = raw[0xe4],
                            .cooldown = raw[0xd8]};
}

static void publish_actor(uint8_t *raw, const KiCpuAiVmActor *actor) {
    raw[0xbf] = actor->queued_action;
    raw[0x47] = actor->received_metadata;
    raw[0x24] = actor->facing;
    raw[0xd8] = actor->cooldown;
    put_word(raw + 0x74, actor->motion_axis_x);
    put_word(raw + 0x78, actor->motion_axis_z);
}

static void token(FILE *file, const char *expected) {
    char actual[40];
    assert(fscanf(file, "%39s", actual) == 1 && !strcmp(actual, expected));
}

static uint32_t read_hex(FILE *file) {
    uint32_t value;
    assert(fscanf(file, "%" SCNx32, &value) == 1);
    return value;
}

static void raw_words(FILE *file, uint8_t *raw, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        put_word(raw + i * 4u, read_hex(file));
    }
}

static void recorded_reference(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    char version[40];
    assert(fscanf(file, "%39s", version) == 1);
    bool v2 = !strcmp(version, "CPU_AI_INITIAL_FIXTURES_V2");
    assert(v2 || !strcmp(version, "CPU_AI_INITIAL_FIXTURES_V1"));
    unsigned cases = read_hex(file);
    for (unsigned c = 0; c < cases; ++c) {
        Fixture f;
        initialize(&f, 0);
        memset(&f.memory, 0, sizeof(f.memory));
        uint8_t raw[2][256], expected[2][256], expected_record[32];
        KiCpuAiSelectorState expected_shared;
        token(file, "CASE");
        char label[128];
        assert(fscanf(file, "%127s", label) == 1);
        uint32_t pc = read_hex(file);
        f.vm.self_slot = read_hex(file);
        assert(f.vm.self_slot < 2);
        KiCpuAiInitialStatus expected_status = (KiCpuAiInitialStatus)read_hex(file);
        uint32_t expected_pc = read_hex(file), expected_source = read_hex(file),
                 expected_read = read_hex(file);
        token(file, "PRE_ACTORS");
        raw_words(file, raw[0], 64);
        raw_words(file, raw[1], 64);
        for (unsigned i = 0; i < 2; ++i) {
            f.actors[i] = project_actor(raw[i]);
        }
        const uint8_t *self_raw = raw[f.vm.self_slot];
        f.hint = (KiCpuAiHint){self_raw[0xd6], self_raw[0xd7], self_raw[0xd8]};
        token(file, "PRE_RECORD");
        raw_words(file, f.record.bytes, 8);
        token(file, "GLOBALS");
        uint32_t globals[7];
        for (unsigned i = 0; i < 7; ++i) {
            globals[i] = read_hex(file);
        }
        assert(globals[0] <= UINT8_MAX && globals[1] <= UINT8_MAX);
        assert(globals[2] <= UINT16_MAX && globals[3] <= UINT16_MAX);
        f.vm.globals = (KiCpuAiVmGlobals){.danger_lock = (uint8_t)globals[0],
                                          .result_ticks = (uint8_t)globals[1],
                                          .ultra_mode = (uint16_t)globals[2],
                                          .finishing_type = (uint16_t)globals[3],
                                          .distance = signed_word(globals[4]),
                                          .world_axis_x = globals[5],
                                          .world_axis_z = globals[6]};
        token(file, "SIZE");
        uint32_t size = read_hex(file);
        assert(size <= UINT8_MAX);
        f.initial.opponent_size = (uint8_t)size;
        if (v2) {
            token(file, "LEVEL");
            uint32_t level = read_hex(file);
            assert(level <= UINT8_MAX);
            f.initial.level = (uint8_t)level;
        }
        token(file, "LATCH");
        uint32_t latch = read_hex(file), expected_latch = read_hex(file);
        assert(latch <= UINT8_MAX && expected_latch <= UINT8_MAX);
        f.latch = (uint8_t)latch;
        token(file, "SHARED");
        unsigned shared = read_hex(file);
        assert(shared <= 1);
        if (shared) {
            token(file, "PRE_SHARED");
            raw_words(file, f.shared.bytes, 0x670u / 4u);
        } else {
            f.initial.shared = NULL;
        }
        token(file, "READER");
        unsigned reader = read_hex(file);
        assert(reader <= 1);
        f.original_data = reader != 0;
        token(file, "MEMORY");
        unsigned count = read_hex(file);
        assert(count <= CAPACITY);
        for (unsigned i = 0; i < count; ++i) {
            uint32_t address = read_hex(file), value = read_hex(file);
            assert(value <= UINT8_MAX);
            memory_byte(&f.memory, address, (uint8_t)value);
        }
        token(file, "DRAWS");
        f.draw_count = read_hex(file);
        assert(f.draw_count <= 256);
        for (unsigned i = 0; i < f.draw_count; ++i) {
            f.draws[i] = read_hex(file);
        }
        token(file, "READS");
        unsigned reads = read_hex(file);
        uint32_t expected_reads[CAPACITY];
        assert(reads == UINT32_MAX || reads <= CAPACITY);
        if (reads != UINT32_MAX) {
            for (unsigned i = 0; i < reads; ++i) {
                expected_reads[i] = read_hex(file);
            }
        }
        token(file, "POST_ACTORS");
        raw_words(file, expected[0], 64);
        raw_words(file, expected[1], 64);
        token(file, "POST_RECORD");
        raw_words(file, expected_record, 8);
        if (shared) {
            token(file, "POST_SHARED");
            raw_words(file, expected_shared.bytes, 0x670u / 4u);
        }
        token(file, "END_CASE");
        if (!v2) {
            uint8_t opcode = 0;
            assert(read_byte(&f, pc, &opcode));
            f.read_count = 0;
            assert(opcode < 19 || opcode == 23 || opcode == 25 || (opcode >= 26 && opcode <= 30) ||
                   opcode >= 35);
        }
        KiCpuAiInitialResult result = ki_cpu_ai_initial_step(&f.initial, pc);
        assert(result.status == expected_status && result.next_pc == expected_pc);
        assert(result.source_address == expected_source && result.read_address == expected_read);
        assert(!memcmp(f.record.bytes, expected_record, sizeof(expected_record)));
        for (unsigned i = 0; i < 2; ++i) {
            publish_actor(raw[i], &f.actors[i]);
            assert(!memcmp(raw[i], expected[i], 256));
        }
        if (shared) {
            assert(!memcmp(f.shared.bytes, expected_shared.bytes, sizeof(expected_shared.bytes)));
        }
        assert(f.latch == expected_latch && f.draw_index == f.draw_count);
        if (reads != UINT32_MAX) {
            assert(f.read_count == reads &&
                   !memcmp(f.reads, expected_reads, reads * sizeof(*expected_reads)));
        }
        printf("original initial case %s passed\n", label);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF);
    fclose(file);
}

static void flag_and_wait_cycles(void) {
    Fixture f;
    const unsigned ops[] = {19, 20, 33, 34};
    for (unsigned j = 0; j < 4; ++j) {
        unsigned op = ops[j];
        for (unsigned branch = 0; branch < (op == 34 ? 4u : 3u); ++branch) {
            initialize(&f, op);
            uint8_t expected = op == 19 ? 64 : op == 34 ? 128 : 0;
            uint8_t value = branch ? expected : expected ^ 128;
            put_word(f.record.bytes + 16, op < 21 ? value : 255);
            f.actors[1].flags = op < 21 ? 255 : value;
            f.vm.globals.danger_lock = branch == 3;
            f.initial.level = branch == 2 ? 13 : 12;
            memory_byte(&f.memory, CODE + 1, 13);
            memory_word(&f.memory, CODE + 4, ROOT);
            KiCpuAiCycles cycles = {0};
            f.initial.cycles = &cycles;
            ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
            KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
            ki_cpu_ai_cycles_finish(&cycles, 0x8800f394u);
            assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
            unsigned base = op < 21 ? 28 : op == 33 ? 23 : 26;
            assert(cycles.elapsed_cycles == (branch == 3 ? 20
                                                         : base + (branch == 2 ? 7
                                                                   : branch    ? 5
                                                                               : 0)));
            assert(r.status == KI_CPU_AI_INITIAL_CONTINUE &&
                   r.next_pc == (branch == 2 ? ROOT : CODE + 8));
            assert(f.read_count == (branch == 3 ? 1u : branch == 2 ? 6u : 2u));
        }
    }
    for (unsigned match = 0; match <= 4; ++match) {
        initialize(&f, 25);
        f.hint.delay = match ? 1 : 0;
        f.hint.category = match;
        for (unsigned i = 1; i <= 3; i++) {
            memory_byte(&f.memory, CODE + i, i);
        }
        KiCpuAiCycles cycles = {0};
        f.initial.cycles = &cycles;
        ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
        KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&f.initial, CODE);
        bool wait = match && match <= 3;
        ki_cpu_ai_cycles_finish(&cycles, wait ? 0x8800f3ecu : 0x8800f394u);
        assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
        unsigned reads = match == 4 ? 3 : match;
        assert(cycles.elapsed_cycles == 18 + (match != 0) + 3 * reads);
        assert(f.read_count == 1 + reads);
        assert(r.status == (wait ? KI_CPU_AI_INITIAL_RETURN_WAIT : KI_CPU_AI_INITIAL_CONTINUE));
        assert(r.next_pc == (wait ? CODE : CODE + 4));
    }
}

int main(int argc, char **argv) {
    flag_and_wait_cycles();
    prefix_and_local_cursor();
    pointer_branches();
    random_branch_order();
    actor_byte_branches();
    object_wrapper_branches();
    flag_and_level_branches();
    level_load_order_and_random31();
    hint_short_circuit_and_facing();
    existing_helper_routes();
    category_edges_and_compiled_original_chain();
    if (argc > 1) {
        recorded_reference(argv[1]);
    }
    puts("bounded initial source contracts passed");
    return 0;
}
