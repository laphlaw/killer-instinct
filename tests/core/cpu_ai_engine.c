/* One composed eligible-slot call. Retained original RAM pairs are test-only
 * boundary adapters; production source bytes use the compiled data callback.
 * Actual Count values condition the native RNG callback, not a native clock.
 * Optional CLI: pre.bin post.bin counts.txt slot expectedLocalHex RETURN|WAIT|QUEUED
 * [expectedSourceHex].
 */
#include "core/ai/cpu_ai_engine.h"
#include "core/combat/combat.h"
#include "core/ai/cpu_ai_data.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_DRAWS = 32 };

static const uint32_t CODE = 0x88100000u;

typedef struct {
    uint32_t count, result, caller;
} Draw;

typedef struct {
    KiCpuAiState state;
    uint8_t raw[2][256], output[14], danger, latch[4], size;
    KiCpuAiVmActor actors[2];
    KiCpuAiHint hint;
    uint32_t field60, script20, rng;
    uint16_t opponent28, opponent92;
    uint8_t self_de;
    KiCpuAiEntryGlobals entry_globals;
    KiCpuAiInterruptGlobals interrupt_globals;
    KiCpuAiEntryContext entry;
    KiCpuAiInterruptContext interrupt;
    KiCpuAiVmDirectContext vm;
    KiCpuAiEngineContext engine;
    Draw draws[MAX_DRAWS];
    unsigned draw_count, draw_index, reads, actor_reads;
    uint8_t program[16];
    unsigned program_size;
    uint32_t failed_address;
    bool check_local_continuation;
    uint8_t pool[30][256];
    KiCpuAiObjectsContext objects;
    unsigned object_reads;
    uint32_t failed_object_address;
} Fixture;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint16_t half(const uint8_t *b) {
    return (uint16_t)((unsigned)b[0] | (unsigned)b[1] << 8);
}

static int32_t signed_word(uint32_t v) {
    return v & 0x80000000u ? -1 - (int32_t)~v : (int32_t)v;
}

static KiCpuAiVmActor project_actor(const uint8_t *b) {
    return (KiCpuAiVmActor){.screen_x = word(b + 0x68),
                            .motion_axis_x = word(b + 0x74),
                            .motion_axis_z = word(b + 0x78),
                            .velocity_y = signed_word(word(b + 0x10)),
                            .height = signed_word(word(b + 0x98)),
                            .life = half(b + 0x54),
                            .character = b[0],
                            .facing = b[0x24],
                            .flags = b[0x2c],
                            .received_metadata = b[0x47],
                            .action_mask = b[0x50],
                            .hits = b[0x8d],
                            .second_bar = b[0x8f],
                            .command_gate = b[0xa8],
                            .queued_action = b[0xbf],
                            .danger = b[0xe4],
                            .cooldown = b[0xd8]};
}

static void publish(Fixture *f) {
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *b = f->raw[i];
        const KiCpuAiVmActor *a = &f->actors[i];
        b[0x24] = a->facing;
        b[0x47] = a->received_metadata;
        b[0xbf] = a->queued_action;
        b[0xd8] = a->cooldown;
        put_word(b + 0x74, a->motion_axis_x);
        put_word(b + 0x78, a->motion_axis_z);
    }
    uint8_t *self = f->raw[f->vm.self_slot];
    self[0xd6] = f->hint.category;
    self[0xd7] = f->hint.delay;
    self[0xd8] = f->hint.cooldown; /* Canonical owner, not a stale VM copy. */
    put_word(self + 0x60, f->field60);
    put_word(self + 0x20, f->script20);
    /* Entry D4 already borrows raw[self][d4] directly. */
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *f = opaque;
    /* Test harness termination assertion catches a broken composition loop;
     * production engine imposes no invented bytecode iteration cap. */
    assert(++f->reads < 4096);
    if (address == f->failed_address) {
        return false;
    }
    if (f->check_local_continuation && address == CODE + 4u) {
        assert(word(f->vm.record->bytes) == CODE && f->vm.record->bytes[4] == 7);
    }
    if (address >= CODE && address - CODE < f->program_size) {
        *value = f->program[address - CODE];
        return true;
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static bool read_actor_byte(void *opaque, unsigned slot, uint8_t offset, uint8_t *value) {
    Fixture *f = opaque;
    assert(slot < 2);
    ++f->actor_reads;
    publish(f); /* Latest typed/borrowed writes, never a frozen pre-call copy. */
    *value = f->raw[slot][offset];
    return true;
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    assert(f->draw_index < f->draw_count);
    const Draw *d = &f->draws[f->draw_index++];
    uint32_t result = ki_cpu_ai_random_advance(&f->rng, d->count);
    if (result != d->result || f->rng != d->result) {
        fprintf(stderr,
                "shared_rng first difference at 88087268: caller=%08" PRIx32 " Count=%08" PRIx32
                " actual=%08" PRIx32 " expected=%08" PRIx32 "\n",
                d->caller, d->count, result, d->result);
    }
    assert(result == d->result && f->rng == d->result);
    return result;
}

static void bind(Fixture *f, unsigned slot) {
    f->entry_globals.global_danger = &f->danger;
    f->entry_globals.selection_latch = f->latch;
    f->interrupt_globals.opponent_size = &f->size;
    f->vm = (KiCpuAiVmDirectContext){.record = &f->state.records[slot],
                                     .actors = f->actors,
                                     .self_slot = slot,
                                     .read_byte = read_byte,
                                     .read_context = f,
                                     .random = draw,
                                     .random_context = f};
    f->entry = (KiCpuAiEntryContext){.state = &f->state,
                                     .output = f->output,
                                     .actors = f->actors,
                                     .globals = &f->entry_globals,
                                     .self_slot = slot};
    f->interrupt = (KiCpuAiInterruptContext){.state = &f->state,
                                             .output = f->output,
                                             .actors = f->actors,
                                             .self_slot = slot,
                                             .self_hint = &f->hint,
                                             .self_field_60 = &f->field60,
                                             .self_script = &f->script20,
                                             .globals = &f->vm.globals,
                                             .interrupt_globals = &f->interrupt_globals,
                                             .read_byte = read_byte,
                                             .read_context = f,
                                             .random = draw,
                                             .random_context = f};
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t *b = f->raw[i];
        f->entry.history[i] = (KiCpuAiEntryHistoryView){.source = b[0x5c],
                                                        .kind = b[0x5d],
                                                        .ticks = b[0x5f],
                                                        .source_air = b[0x27],
                                                        .history_cursor = &f->raw[i][0xd4]};
        f->interrupt.views[i] = (KiCpuAiInterruptActor){.source_air = b[0x27],
                                                        .guard_interrupt = b[0x2e],
                                                        .group_34 = b[0x34],
                                                        .finish = b[0x91],
                                                        .threat_ticks = b[0x5f],
                                                        .history_cursor = b[0xd4]};
    }
    f->engine = (KiCpuAiEngineContext){.entry = &f->entry,
                                       .interrupt = &f->interrupt,
                                       .vm = &f->vm,
                                       .read_actor_byte = read_actor_byte,
                                       .actor_read_context = f,
                                       .opponent_field_28 = &f->opponent28,
                                       .opponent_danger_ticks = &f->opponent92,
                                       .self_boundary_hold = &f->self_de};
}

static void initialize(Fixture *f, unsigned slot) {
    memset(f, 0, sizeof(*f));
    bind(f, slot);
    f->actors[0] = f->actors[1] = (KiCpuAiVmActor){.life = 0x7000, .action_mask = 63};
    f->actors[0].character = 2;
    f->actors[1].character = 7;
    f->hint.cooldown = 7;
    f->actors[slot].cooldown = 0xee;
    f->vm.globals.distance = 0x11000;
    f->interrupt_globals.effective_level = 13;
    f->latch[0] = 99;
    f->latch[1] = 0x12;
    f->latch[2] = 0x34;
    f->latch[3] = 0x56;
    f->danger = 88;
    f->size = 77;
    memset(f->output, 0xa5, sizeof(f->output));
    put_word(f->vm.record->bytes, CODE);
}

static void once(const Fixture *f, unsigned slot) {
    assert(f->state.selector.bytes[0x66e] == 1 && !f->state.selector.bytes[0x66f]);
    assert(f->raw[slot][0xd4] == 1 && !f->raw[1u - slot][0xd4]);
    assert(f->interrupt.views[slot].history_cursor == 1);
}

static void composition_boundaries(void) {
    Fixture f;
    const uint8_t immediate[] = {7, 3, 6, 99, 12, 25};
    const uint8_t direct[] = {12, 25};
    for (unsigned slot = 0; slot < 2; ++slot) {
        initialize(&f, slot);
        memcpy(f.program, immediate, sizeof(immediate));
        f.program_size = sizeof(immediate);
        f.check_local_continuation = true;
        KiCpuAiEngineResult r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
        assert(r.local_pc == CODE + 6u && r.source_address == 0x8800f3ecu && !r.read_address);
        once(&f, slot);
        assert(f.hint.cooldown == 6 && f.actors[slot].cooldown == 6);
        assert(f.actors[slot].queued_action == 25 && !f.draw_index && !f.latch[0]);

        initialize(&f, slot);
        memcpy(f.program, direct, sizeof(direct));
        f.program_size = sizeof(direct);
        f.vm.record->bytes[4] = 5;
        f.vm.record->bytes[5] = 2;
        r = ki_cpu_ai_engine_call(&f.engine); /* Timed5 -> f390 stored reload. */
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.local_pc == CODE + 2u);
        once(&f, slot);
        assert(!f.vm.record->bytes[5] && f.hint.cooldown == 6);

        initialize(&f, slot);
        memcpy(f.program, immediate, sizeof(immediate));
        f.program_size = sizeof(immediate);
        f.check_local_continuation = true;
        f.vm.record->bytes[4] = 7;
        f.vm.record->bytes[5] = 9;
        r = ki_cpu_ai_engine_call(&f.engine); /* Timed7 -> f394 local continuation. */
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.local_pc == CODE + 6u);
        once(&f, slot);
        assert(f.hint.cooldown == 6 && !f.vm.record->bytes[5]);

        initialize(&f, slot);
        const uint8_t setup[] = {11, 0, 3, 9};
        memcpy(f.program, setup, sizeof(setup));
        f.program_size = sizeof(setup);
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN && r.stage == KI_CPU_AI_ENGINE_TIMED);
        assert(f.hint.cooldown == 9 && f.actors[slot].cooldown == 9);
        assert(f.vm.record->bytes[5] == 2);
        once(&f, slot);

        initialize(&f, slot);
        put_word(f.vm.record->bytes, 0);
        f.vm.record->bytes[0x1a] = 33;
        f.failed_address = 0x88033efau + f.actors[slot].character;
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_POLICY);
        assert(r.stage_status == KI_CPU_AI_POLICY_UNSUPPORTED_READ &&
               r.source_address == 0x8800f268u);
        assert(r.read_address == f.failed_address && !f.hint.cooldown && !f.actors[slot].cooldown);
        assert(!f.vm.record->bytes[0x1a]);
        once(&f, slot);

        initialize(&f, slot);
        f.entry_globals.result_owner = 1;
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN && r.stage == KI_CPU_AI_ENGINE_ENTRY);
        assert(!f.state.selector.bytes[0x66e] && !f.raw[slot][0xd4] && !f.reads && !f.draw_index);
        assert(f.hint.cooldown == 7 && f.actors[slot].cooldown == 7);
    }
    /* Hint expiry -> acceptance250 -> selector failure: keep earlier owner
     * writes, but never publish an unavailable selected program to cursor0. */
    initialize(&f, 1);
    f.hint.category = 29;
    f.hint.delay = 1;
    f.field60 = 0x12340001u;
    f.failed_address = 0x88033d9cu + (uint32_t)f.actors[1].character * 4u;
    KiCpuAiEngineResult r = ki_cpu_ai_engine_call(&f.engine);
    assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_ACCEPT);
    assert(r.stage_status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f44cu);
    assert(r.read_address == f.failed_address && word(f.vm.record->bytes) == CODE);
    assert(!f.hint.category && !f.hint.delay && !f.field60);
    assert(f.hint.cooldown == 250 && f.actors[1].cooldown == 250);
    assert(f.vm.record->bytes[0x18] == 29 && f.vm.record->bytes[0x1a] == 29);
    assert(!f.draw_index);
    once(&f, 1);
}

typedef struct {
    Fixture *fixture;
    KiCancelState cancel;
    unsigned reads, writes;
    uint8_t entry_output[14];
} Engine60Access;

static void observe_engine60(const Engine60Access *access) {
    const Fixture *f = access->fixture;
    assert(f->vm.record->bytes[0x15] == 36 && f->vm.record->bytes[5] == 7);
    assert(!memcmp(f->output, access->entry_output, sizeof(f->output)));
}

static uint32_t read_engine60(void *opaque) {
    Engine60Access *access = opaque;
    observe_engine60(access);
    ++access->reads;
    return (uint32_t)(access->cancel.mask & 0xffffu) |
           ((uint32_t)(access->cancel.pressed & 0xffffu) << 16);
}

static void write_engine60(void *opaque, uint32_t value) {
    Engine60Access *access = opaque;
    observe_engine60(access);
    assert(access->reads == 1 && !value);
    ++access->writes;
    access->cancel.mask = value & 0xffffu;
    access->cancel.pressed = value >> 16;
}

static void timed60_composition(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned missing_writer = 0; missing_writer < 2; ++missing_writer) {
            initialize(&f, slot);
            f.hint.cooldown = 2;
            f.vm.record->bytes[4] = 4;
            f.vm.record->bytes[5] = 7;
            f.vm.record->bytes[0x0a] = 1;
            f.vm.record->bytes[0x15] = 35;
            f.field60 = 0x22228000u; /* Not the callback's canonical split owner. */
            Engine60Access access = {
                .fixture = &f,
                .cancel = {.mask = 0x7fff, .pressed = 0xffff, .script = 0xdeadbeefu}};
            memcpy(access.entry_output, f.output, sizeof(f.output));
            memset(access.entry_output + slot * 4u, 0, 4);
            access.entry_output[slot * 4u + 8u] = access.entry_output[slot * 4u + 9u] = 0;
            f.interrupt.self_field_60 = NULL;
            f.interrupt.read_field_60 = read_engine60;
            f.interrupt.write_field_60 = missing_writer ? NULL : write_engine60;
            f.interrupt.field_60_context = &access;
            KiCpuAiEngineResult r = ki_cpu_ai_engine_call(&f.engine);
            assert(r.stage == KI_CPU_AI_ENGINE_TIMED && !r.read_address && r.local_pc == CODE);
            assert(r.event ==
                   (missing_writer ? KI_CPU_AI_ENGINE_UNSUPPORTED : KI_CPU_AI_ENGINE_RETURN));
            assert(r.stage_status == (unsigned)(missing_writer ? KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT
                                                               : KI_CPU_AI_TIMED_RETURN));
            assert(r.source_address == (missing_writer ? 0x8801030cu : 0x8800f3ecu));
            assert(f.vm.record->bytes[0x15] == 36 &&
                   f.vm.record->bytes[5] == (missing_writer ? 7 : 0));
            assert(access.reads == 1 && access.writes == (missing_writer ? 0u : 1u));
            assert(access.cancel.mask == (missing_writer ? 0x7fffu : 0u));
            assert(access.cancel.pressed == (missing_writer ? 0xffffu : 0u));
            assert(access.cancel.script == 0xdeadbeefu && f.field60 == 0x22228000u);
            assert(!memcmp(f.output, access.entry_output, sizeof(f.output)));
            assert(f.hint.cooldown == 1 && f.actors[slot].cooldown == 1);
            /* efa8 size-table read precedes D8 countdown; no program/RNG reads. */
            assert(!f.draw_index && f.reads == 1);
            once(&f, slot);
        }
    }
}

static bool read_object(void *opaque, unsigned index, uint8_t offset, unsigned width,
                        uint32_t *value) {
    Fixture *f = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    assert(f->interrupt.objects == &f->objects);
    ++f->object_reads;
    if (0x8808bc00u + index * 256u + offset == f->failed_object_address) {
        return false;
    }
    publish(f);
    const uint8_t *raw = index < 2 ? f->raw[index] : f->pool[index - 2u];
    *value = width == 1 ? raw[offset] : word(raw + offset);
    return true;
}

static void object_bind(Fixture *f, unsigned slot) {
    f->objects = (KiCpuAiObjectsContext){.record = f->vm.record,
                                         .opponent_size = &f->size,
                                         .self_slot = slot,
                                         .read_field = read_object,
                                         .read_context = f};
    f->engine.objects = &f->objects;
}

static void object_composition(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        initialize(&f, slot);
        object_bind(&f, slot);
        const uint8_t direct[] = {12, 25};
        memcpy(f.program, direct, 2);
        f.program_size = 2;
        f.vm.record->bytes[4] = 9;
        f.vm.record->bytes[5] = 2;
        f.vm.record->bytes[0x0e] = 0;
        f.pool[29][0] = 0x12;
        f.pool[29][0x54] = (uint8_t)(1u - slot);
        KiCpuAiEngineResult r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.stage == KI_CPU_AI_ENGINE_INITIAL);
        assert(f.object_reads > 30 && !f.vm.record->bytes[0x14] &&
               f.actors[slot].queued_action == 25);
        once(&f, slot);

        initialize(&f, slot);
        object_bind(&f, slot);
        const uint8_t branch[] = {27, 255, 0, 0, 0, 0, 0, 0, 12, 25};
        memcpy(f.program, branch, sizeof(branch));
        f.program_size = sizeof(branch);
        put_word(f.program + 4, CODE + 8u);
        f.pool[0][0] = 0x12;
        f.pool[0][0x54] = (uint8_t)(1u - slot);
        f.pool[0][0x8a] = 0x0c;
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_RETURN_QUEUED && r.local_pc == CODE + 10u &&
               f.object_reads > 30);
        assert(f.actors[slot].queued_action == 25);
        once(&f, slot);

        initialize(&f, slot);
        object_bind(&f, slot);
        f.hint.cooldown = 0;
        f.interrupt_globals.effective_level = 50;
        f.interrupt.views[slot].threat_ticks = 1;
        f.state.history[slot * 128u + 118u] = 0x1a;
        put_word(f.vm.record->bytes + 12, 0x12345678u);
        f.pool[0][0] = 0x12;
        f.pool[0][0x54] = (uint8_t)(1u - slot);
        f.failed_address = 0x88033d9cu + (uint32_t)f.actors[slot].character * 4u;
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_ACCEPT);
        assert(r.source_address == 0x8800f44cu && r.read_address == f.failed_address);
        assert(!f.field60 && !word(f.vm.record->bytes + 12) && f.vm.record->bytes[0x18] == 9);
        assert(f.hint.cooldown == 12 && f.actors[slot].cooldown == 12 && f.object_reads > 30);
        once(&f, slot);

        initialize(&f, slot);
        object_bind(&f, slot);
        f.hint.cooldown = 0;
        f.interrupt_globals.effective_level = 50;
        f.interrupt.views[slot].threat_ticks = 1;
        f.state.history[slot * 128u + 118u] = 0x1a;
        put_word(f.vm.record->bytes + 12, 0x12345678u);
        f.field60 = 1;
        f.failed_object_address = 0x8808db00u;
        r = ki_cpu_ai_engine_call(&f.engine);
        assert(r.event == KI_CPU_AI_ENGINE_UNSUPPORTED && r.stage == KI_CPU_AI_ENGINE_INTERRUPT);
        assert(r.stage_status == KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ &&
               r.source_address == 0x8800fea0u);
        assert(r.read_address == f.failed_object_address && !f.field60 &&
               word(f.vm.record->bytes + 12) == 0x12345678u);
        once(&f, slot);

        initialize(&f, slot);
        object_bind(&f, slot);
        f.entry_globals.result_owner = 1;
        f.objects.record = NULL;
        f.objects.opponent_size = NULL;
        f.objects.self_slot = 99;
        r = ki_cpu_ai_engine_call(&f.engine); /*Unused view is never validated.*/
        assert(r.event == KI_CPU_AI_ENGINE_RETURN && r.stage == KI_CPU_AI_ENGINE_ENTRY &&
               !f.object_reads);
    }
}

static void ram_bytes(FILE *file, uint32_t address, void *bytes, size_t count) {
    assert(address >= 0x88000000u && address - 0x88000000u + count <= 0x800000u);
    assert(!fseek(file, (long)(address - 0x88000000u), SEEK_SET));
    assert(fread(bytes, 1, count, file) == count);
}

static uint8_t ram_byte(FILE *file, uint32_t address) {
    uint8_t value;
    ram_bytes(file, address, &value, 1);
    return value;
}

static uint32_t ram_word(FILE *file, uint32_t address) {
    uint8_t bytes[4];
    ram_bytes(file, address, bytes, 4);
    return word(bytes);
}

static uint16_t ram_half(FILE *file, uint32_t address) {
    uint8_t bytes[2];
    ram_bytes(file, address, bytes, 2);
    return half(bytes);
}

static const char *compared_contract(uint32_t address) {
    if (address >= 0x88089cc8u && address < 0x88089d08u) {
        unsigned offset = (address - 0x88089cc8u) & 31u;
        if (offset < 4) {
            return "selected_program_stored_cursor";
        }
        if (offset == 0x18 || offset == 0x19) {
            return "selected_category_retry_alias";
        }
        if (offset == 0x1a) {
            return "selected_category_low_byte";
        }
        return "slot_ai_record";
    }
    if (address >= 0x88089d08u && address < 0x88089f08u) {
        return "shared_history";
    }
    if (address >= 0x8808a580u && address < 0x8808a584u) {
        return "shared_feedback_pointer";
    }
    if (address == 0x8808a584u) {
        return "shared_feedback_window";
    }
    if (address >= 0x8808a586u && address < 0x8808a588u) {
        return "shared_age";
    }
    if (address >= 0x88089f18u && address < 0x8808a578u) {
        return "shared_score_packed_bytes";
    }
    if (address >= 0x8808a588u && address < 0x8808a608u) {
        return "shared_hint_tables";
    }
    if (address >= 0x88087280u && address < 0x88087288u) {
        return "raw_controller_word";
    }
    if ((address >= 0x88087288u && address < 0x8808728au) ||
        (address >= 0x8808728cu && address < 0x8808728eu)) {
        return "raw_release_halfword";
    }
    if (address == 0x8808bcbfu || address == 0x8808bdbfu) {
        return "queued_action";
    }
    if (address == 0x8808bc2cu || address == 0x8808bd2cu) {
        return "actor_feedback_flags_2c";
    }
    if (address >= 0x88087b78u && address < 0x88087b7cu) {
        return "selection_latch_alias";
    }
    if (address == 0x88086228u || address == 0x88088522u || address == 0x8808f5f3u ||
        address == 0x8808f5f7u || address == 0x8808dc2cu || address == 0x8808dc2eu ||
        (address >= 0x88088578u && address < 0x8808857cu) ||
        (address >= 0x880861f4u && address < 0x880861f8u) ||
        (address >= 0x88087b4cu && address < 0x88087b54u) ||
        (address >= 0x88089f10u && address < 0x88089f14u) || address == 0x88088521u ||
        address == 0x88088523u) {
        return "readonly_source_context";
    }
    return "retained_compared_bytes";
}

static void compare(const char *label, const void *actual, const void *expected, size_t count,
                    uint32_t address) {
    const uint8_t *a = actual, *e = expected;
    for (size_t i = 0; i < count; ++i) {
        if (a[i] != e[i]) {
            fprintf(stderr, "%s first difference at %08" PRIx32 ": actual=%02x expected=%02x\n",
                    label, address + (uint32_t)i, a[i], e[i]);
            fprintf(stderr, "contract=%s\n", compared_contract(address + (uint32_t)i));
            assert(false);
        }
    }
}

/* Compare source-width borrowed values after the call; no struct padding,
 * eager POST substitution or native RAM image enters the engine. */
static void compare_readonly(const Fixture *f, FILE *post) {
    const struct {
        uint32_t address, value;
        unsigned width;
    } fields[] = {{0x88086228u, f->entry_globals.round_ticks, 1},
                  {0x88088522u, f->entry_globals.result_owner, 1},
                  {0x8808f5f3u, f->entry_globals.cpu_p1, 1},
                  {0x8808f5f7u, f->entry_globals.cpu_p2, 1},
                  {0x8808dc2cu, f->interrupt_globals.effective_level, 1},
                  {0x8808dc2eu, (uint8_t)f->interrupt_globals.adjustment, 1},
                  {0x88088578u, f->interrupt_globals.special_actor, 4},
                  {0x880861f4u, (uint32_t)f->vm.globals.distance, 4},
                  {0x88087b4cu, f->vm.globals.world_axis_x, 4},
                  {0x88087b50u, f->vm.globals.world_axis_z, 4},
                  {0x88089f10u, f->vm.globals.finishing_type, 2},
                  {0x88089f12u, f->vm.globals.ultra_mode, 2},
                  {0x88088521u, f->vm.globals.danger_lock, 1},
                  {0x88088523u, f->vm.globals.result_ticks, 1}};

    for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
        uint8_t actual[4], expected[4];
        put_word(actual, fields[i].value);
        ram_bytes(post, fields[i].address, expected, fields[i].width);
        compare("readonly_globals", actual, expected, fields[i].width, fields[i].address);
    }
}

static void load_counts(Fixture *f, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    char tag[40];
    assert(fscanf(file, "%39s %x", tag, &f->draw_count) == 2);
    assert(!strcmp(tag, "CPU_AI_ENGINE_COUNTS_V1") && f->draw_count <= MAX_DRAWS);
    for (unsigned i = 0; i < f->draw_count; ++i) {
        Draw *d = &f->draws[i];
        assert(fscanf(file, "%" SCNx32 " %" SCNx32 " %" SCNx32, &d->count, &d->result,
                      &d->caller) == 3);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file) && !fclose(file));
}

static void original(const char *prepath, const char *postpath, const char *counts, unsigned slot,
                     uint32_t local, KiCpuAiEngineEvent event, uint32_t source) {
    FILE *pre = fopen(prepath, "rb"), *post = fopen(postpath, "rb");
    assert(pre && post);
    Fixture f;
    initialize(&f, slot);
    KiCpuAiState expected_state;
    uint8_t expected_output[14], expected_raw[2][256];
    ram_bytes(pre, 0x88089cc8u, &f.state, sizeof(f.state));
    ram_bytes(post, 0x88089cc8u, &expected_state, sizeof(expected_state));
    ram_bytes(pre, 0x88087280u, f.output, sizeof(f.output));
    ram_bytes(post, 0x88087280u, expected_output, sizeof(expected_output));
    ram_bytes(pre, 0x8808bc00u, f.raw, sizeof(f.raw));
    ram_bytes(post, 0x8808bc00u, expected_raw, sizeof(expected_raw));
    for (unsigned i = 0; i < 2; ++i) {
        f.actors[i] = project_actor(f.raw[i]);
    }
    const uint8_t *self = f.raw[slot], *opponent = f.raw[1u - slot];
    f.hint = (KiCpuAiHint){self[0xd6], self[0xd7], self[0xd8]};
    f.field60 = word(self + 0x60);
    f.script20 = word(self + 0x20);
    f.opponent28 = half(opponent + 0x28);
    f.opponent92 = half(opponent + 0x92);
    f.self_de = self[0xde];
    f.entry_globals.round_ticks = ram_byte(pre, 0x88086228u);
    f.entry_globals.result_owner = ram_byte(pre, 0x88088522u);
    f.entry_globals.cpu_p1 = ram_byte(pre, 0x8808f5f3u);
    f.entry_globals.cpu_p2 = ram_byte(pre, 0x8808f5f7u);
    f.interrupt_globals.effective_level = ram_byte(pre, 0x8808dc2cu);
    uint8_t adjustment = ram_byte(pre, 0x8808dc2eu);
    f.interrupt_globals.adjustment =
        (int8_t)(adjustment < 128 ? (int)adjustment : (int)adjustment - 256);
    f.interrupt_globals.special_actor = ram_word(pre, 0x88088578u);
    f.size = ram_byte(pre, 0x88088518u);
    ram_bytes(pre, 0x88087b78u, f.latch, sizeof(f.latch));
    f.danger = ram_byte(pre, 0x8808623cu);
    f.rng = ram_word(pre, 0x88087268u);
    /* Rebind after raw load for entry/history and interrupt actor projections. */
    bind(&f, slot);
    f.vm.globals = (KiCpuAiVmGlobals){.distance = signed_word(ram_word(pre, 0x880861f4u)),
                                      .world_axis_x = ram_word(pre, 0x88087b4cu),
                                      .world_axis_z = ram_word(pre, 0x88087b50u),
                                      .ultra_mode = ram_half(pre, 0x88089f12u),
                                      .finishing_type = ram_half(pre, 0x88089f10u),
                                      .danger_lock = ram_byte(pre, 0x88088521u),
                                      .result_ticks = ram_byte(pre, 0x88088523u)};
    load_counts(&f, counts);
    KiCpuAiEngineResult r = ki_cpu_ai_engine_call(&f.engine);
    if (r.event != event || r.local_pc != local) {
        fprintf(stderr,
                "engine event=%u stage=%u status=%u source=%08" PRIx32 " read=%08" PRIx32
                " local=%08" PRIx32 " draws=%u/%u\n",
                (unsigned)r.event, (unsigned)r.stage, r.stage_status, r.source_address,
                r.read_address, r.local_pc, f.draw_index, f.draw_count);
    }
    assert(r.event == event && r.local_pc == local && r.source_address == source &&
           !r.read_address);
    assert(f.draw_index == f.draw_count);
    publish(&f);
    compare("state2368", &f.state, &expected_state, sizeof(f.state), 0x88089cc8u);
    compare("output14", f.output, expected_output, sizeof(f.output), 0x88087280u);
    compare("rawactors512", f.raw, expected_raw, sizeof(f.raw), 0x8808bc00u);
    uint8_t expected_latch[4], expected_danger = ram_byte(post, 0x8808623cu);
    ram_bytes(post, 0x88087b78u, expected_latch, sizeof(expected_latch));
    uint8_t expected_size = ram_byte(post, 0x88088518u), expected_rng[4], actual_rng[4];
    ram_bytes(post, 0x88087268u, expected_rng, sizeof expected_rng);
    put_word(actual_rng, f.rng);
    compare("selection_latch", f.latch, expected_latch, sizeof(f.latch), 0x88087b78u);
    compare("danger", &f.danger, &expected_danger, 1, 0x8808623cu);
    compare("size", &f.size, &expected_size, 1, 0x88088518u);
    compare("shared_rng", actual_rng, expected_rng, 4, 0x88087268u);
    compare_readonly(&f, post);
    assert(!ferror(pre) && !ferror(post) && !fclose(pre) && !fclose(post));
    printf("CPU_AI_ENGINE_REFERENCE slot=%u event=%u stage=%u local=%08" PRIx32
           " state2368_output14_rawactors512_globals_rng_exact actualCount_draws=%u "
           "conditioned_clock passed\n",
           slot, (unsigned)r.event, (unsigned)r.stage, r.local_pc, f.draw_index);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 7 || argc == 8);
    composition_boundaries();
    timed60_composition();
    object_composition();
    if (argc >= 7) {
        assert(strlen(argv[4]) == 1 && (argv[4][0] == '0' || argv[4][0] == '1'));
        char *end;
        unsigned long local = strtoul(argv[5], &end, 16);
        assert(*argv[5] && !*end && local <= UINT32_MAX);
        KiCpuAiEngineEvent event;
        if (!strcmp(argv[6], "QUEUED")) {
            event = KI_CPU_AI_ENGINE_RETURN_QUEUED;
        } else if (!strcmp(argv[6], "WAIT")) {
            event = KI_CPU_AI_ENGINE_RETURN_WAIT;
        } else {
            assert(!strcmp(argv[6], "RETURN"));
            event = KI_CPU_AI_ENGINE_RETURN;
        }
        uint32_t source = 0x8800f3ecu; /* Existing natural fixtures keep their exact exit. */
        if (argc == 8) {
            unsigned long parsed = strtoul(argv[7], &end, 16);
            assert(*argv[7] && !*end && (parsed == 0x8800eb98u || parsed == 0x8800f3ecu));
            source = (uint32_t)parsed;
        }
        original(argv[1], argv[2], argv[3], (unsigned)(argv[4][0] - '0'), (uint32_t)local, event,
                 source);
    }
    puts("CPU_AI_ENGINE_RESULT composition_boundaries=passed supplied_Count_context_only "
         "live_bridge_clock_reset=not_accepted");
    return 0;
}
