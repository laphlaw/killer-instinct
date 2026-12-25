/* Source-boundary checks plus optional retained original RAM pair. The fixed
 * offsets below are test-only adapters, not a live combat bridge/RAM loader. */
#include "core/ai/cpu_ai_interrupt.h"
#include "core/ai/cpu_ai_difficulty.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    KiCpuAiState state;
    uint8_t output[14], size, opcode;
    KiCpuAiVmActor actors[2];
    KiCpuAiHint hint;
    uint32_t field60, script20, draw, reads, draws;
    uint32_t script_address, failed_address;
    KiCpuAiVmGlobals globals;
    KiCpuAiInterruptGlobals extra;
    KiCpuAiInterruptContext ctx;
    FILE *ram;
    bool mutate_level;
    uint8_t object_raw[32][256];
    KiCpuAiObjectsContext objects;
    uint32_t failed_object_address;
    unsigned object_reads;
} Fixture;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void put_word(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (8u * i));
    }
}

static void ram_bytes(FILE *file, uint32_t address, void *bytes, size_t count) {
    assert(address >= 0x88000000u && address - 0x88000000u + count <= 0x800000u);
    assert(!fseek(file, (long)(address - 0x88000000u), SEEK_SET));
    assert(fread(bytes, 1, count, file) == count);
}

static uint8_t ram_byte(FILE *file, uint32_t address) {
    uint8_t v;
    ram_bytes(file, address, &v, 1);
    return v;
}

static uint32_t ram_word(FILE *file, uint32_t address) {
    uint8_t v[4];
    ram_bytes(file, address, v, 4);
    return word(v);
}

static int32_t signed_word(uint32_t v) {
    return v & 0x80000000u ? -1 - (int32_t)~v : (int32_t)v;
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    ++f->draws;
    if (f->mutate_level) {
        f->extra.effective_level = 50;
    }
    return f->draw;
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *f = opaque;
    ++f->reads;
    if (address == f->failed_address) {
        return false;
    }
    if (f->ram) {
        if (address < 0x88000000u || address >= 0x88800000u) {
            return false;
        }
        *value = ram_byte(f->ram, address);
        return true;
    }
    if (address >= 0x88033eacu && address < 0x88033eacu + 256u) {
        *value = 5;
        return true;
    }
    if (address == f->script_address) {
        *value = f->opcode;
        return true;
    }
    return false;
}

static void initialize(Fixture *f, unsigned slot) {
    memset(f, 0, sizeof(*f));
    memset(f->output, 0xa5, sizeof(f->output));
    f->actors[0].life = f->actors[1].life = 0x7000;
    f->actors[0].character = 2;
    f->actors[1].character = 7;
    f->actors[slot].cooldown = 0x91; /* VM view is not the hint owner. */
    f->hint = (KiCpuAiHint){.category = 29, .cooldown = 5};
    f->field60 = 0x12340001;
    f->script20 = 0x88012345;
    f->globals.distance = 0x11000;
    f->extra = (KiCpuAiInterruptGlobals){.effective_level = 50, .opponent_size = &f->size};
    f->state.records[slot].bytes[5] = 7;
    f->ctx = (KiCpuAiInterruptContext){.state = &f->state,
                                       .output = f->output,
                                       .actors = f->actors,
                                       .self_slot = slot,
                                       .self_hint = &f->hint,
                                       .self_field_60 = &f->field60,
                                       .self_script = &f->script20,
                                       .globals = &f->globals,
                                       .interrupt_globals = &f->extra,
                                       .read_byte = read_byte,
                                       .read_context = f,
                                       .random = draw,
                                       .random_context = f};
    f->ctx.views[slot].history_cursor = 100;
}

static KiCpuAiInterruptResult run(Fixture *f, KiCpuAiInterruptEvent event) {
    KiCpuAiVmActor actors[2];
    memcpy(actors, f->actors, sizeof(actors));
    KiCpuAiInterruptResult r = ki_cpu_ai_interrupt_evaluate(&f->ctx);
    assert(r.event == event && !memcmp(actors, f->actors, sizeof(actors)));
    return r;
}

static void acceptance(KiCpuAiInterruptResult r, uint32_t category, uint32_t cooldown) {
    assert(r.source_address == 0x8800f380u && r.category == category && r.cooldown == cooldown);
}

static void reaction(void) {
    Fixture f;
    const unsigned levels[] = {20, 21, 32, 33, 45, 46, 50};
    const unsigned thresholds[] = {0, 1, 1, 2, 2, 4, 4};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < sizeof(levels) / sizeof(levels[0]); ++i) {
            initialize(&f, slot);
            f.actors[slot].flags = 0x10;
            f.actors[slot].command_gate = 0x8e;
            f.extra.effective_level = (uint8_t)levels[i];
            f.draw = thresholds[i];
            KiCpuAiState before = f.state;
            KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_RETURN);
            assert(r.local_pc == 100 && f.draws == 1 && !f.reads &&
                   !memcmp(&before, &f.state, sizeof(before)));
            if (thresholds[i]) {
                f.draw = 0xabcdef00u + thresholds[i] - 1u;
                acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 34, 20);
                assert(f.hint.cooldown == 5 && f.actors[slot].cooldown == 0x91);
            }
        }
        initialize(&f, slot);
        f.actors[slot].flags = 0x10;
        f.actors[slot].command_gate = 8;
        f.actors[slot].character = 11;
        f.extra.special_actor = 0x8808bd00u - slot * 0x100u;
        f.extra.adjustment = 11;
        f.draw = 39;
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 34, 20);
        f.draw = 40;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        f.extra.adjustment = -1;
        f.draw = 10;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        f.draw = 9;
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 34, 20);

        f.extra.breaker_frequency = KI_CPU_BREAKERS_REDUCED;
        uint8_t delay = 0;
        f.extra.breaker_delay = &delay;
        f.draw = 0;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(delay == 13); /* Earliest roll waits 12 reaction ticks. */
        f.draw = 18u << 10;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(delay == 13); /* Subsequent checks keep the same timer. */
        delay = 0;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(delay == 31); /* Latest roll waits 30 reaction ticks. */
        delay = 2;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        delay = 1;
        f.draw = 0x100; /* Arcade would accept the zero low byte. */
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        f.draw = 0x400;
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 34, 20);

        f.extra.breaker_frequency = KI_CPU_BREAKERS_OFF;
        f.draw = 0;
        const uint32_t previous_draws = f.draws;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(f.draws == previous_draws + 1);
    }
    initialize(&f, 0);
    f.actors[0].flags = 0x10;
    f.actors[0].command_gate = 14;
    f.extra.effective_level = 0;
    f.mutate_level = true;
    f.draw = 3;
    acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 34, 20); /* Level read AFTER RNG. */
    f.ctx.random = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM).source_address == 0x8800ee3cu);
    initialize(&f, 0);
    f.actors[0].flags = 0x10;
    f.actors[0].command_gate = 9;
    f.ctx.interrupt_globals = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800ee48u &&
           f.draws == 1);
    initialize(&f, 0);
    f.actors[0].flags = 0x10;
    f.hint.delay = 1;
    memset(f.state.records[0].bytes, 0xff, 32);
    f.state.records[0].bytes[0x18] = 5;
    run(&f, KI_CPU_AI_INTERRUPT_RETURN);
    assert(!word(f.state.records[0].bytes) && !word(f.state.records[0].bytes + 4));
    assert(f.state.records[0].bytes[8] == 255 && f.hint.delay == 1 && !f.draws && !f.reads);
    for (unsigned category = 6; category <= 7; ++category) {
        initialize(&f, 0);
        f.actors[0].flags = 0x30;
        f.hint.delay = 9;
        f.state.records[0].bytes[0x18] = (uint8_t)category;
        put_word(f.state.records[0].bytes, 123);
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(word(f.state.records[0].bytes) == 123 && !f.hint.category && !f.hint.delay);
    }
    for (unsigned guard = 0; guard < 2; ++guard) {
        initialize(&f, 0);
        f.actors[0].flags = 0x10;
        if (guard) {
            f.ctx.views[0].guard_interrupt = 2;
        } else {
            f.actors[0].action_mask = 0x81;
        }
        run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        assert(f.size == 5 && !f.draws);
    }
    initialize(&f, 0);
    f.actors[0].flags = 0x10;
    f.ctx.self_hint = NULL;
    put_word(f.state.records[0].bytes, 100);
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800ef24u);
    assert(!word(f.state.records[0].bytes)); /* Earlier cancellation preserved. */
}

static void finish_and_size(void) {
    Fixture f;
    for (unsigned e4 = 0; e4 < 2; ++e4) {
        initialize(&f, 1);
        f.ctx.views[1].finish = 1;
        f.actors[1].danger = (uint8_t)e4;
        f.extra.effective_level = 21;
        f.draw = 42;
        f.mutate_level = true;
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(f.draws == 1 && !f.reads && f.output[6] == 1 && !f.output[7] && f.output[5] == 0xa5);
        initialize(&f, 1);
        f.ctx.views[1].finish = 1;
        f.extra.effective_level = 21;
        f.draw = 43;
        f.mutate_level = true; /* Threshold was captured BEFORE RNG. */
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(f.output[6] == 0xa5 && f.output[7] == 0xa5);
    }
    initialize(&f, 0);
    f.actors[0].life = 0;
    f.ctx.read_byte = NULL;
    f.ctx.self_hint = NULL;
    run(&f, KI_CPU_AI_INTERRUPT_RETURN);
    assert(!f.reads && !f.draws);
    initialize(&f, 0);
    f.failed_address = 0x88033eb3u;
    KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
    assert(r.source_address == 0x8800efa8u && r.read_address == f.failed_address && !f.size);
    initialize(&f, 0);
    f.ctx.self_hint = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800f02cu &&
           f.size == 5);
    initialize(&f, 0);
    f.extra.opponent_size = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800efb0u &&
           f.reads == 1);
    for (unsigned gate = 0; gate < 4; ++gate) {
        initialize(&f, 0);
        f.actors[0].character = 11;
        f.ctx.views[0].group_34 = 32;
        if (!gate) {
            f.actors[0].life = 0x7800;
        }
        if (gate == 1) {
            f.hint.delay = 2;
        }
        if (gate == 2) {
            f.actors[0].danger = 1;
        }
        if (gate == 3) {
            f.globals.distance = 0xffff;
        }
        run(&f, KI_CPU_AI_INTERRUPT_RETURN);
        assert(!f.script20 && f.size == 5 && !f.draws);
    }
    initialize(&f, 0);
    f.actors[0].character = 11;
    f.ctx.views[0].group_34 = 32;
    f.globals.distance = 0x10000;
    run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(f.script20);
    initialize(&f, 0);
    f.actors[0].character = 11;
    f.ctx.views[0].group_34 = 32;
    f.actors[1].flags = 0x10;
    f.ctx.globals = NULL;
    run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(f.script20);
}

static void hints(void) {
    Fixture f;
    initialize(&f, 0);
    f.hint.delay = 1;
    acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 29, 250);
    assert(!f.hint.category && !f.hint.delay && !f.field60 && f.hint.cooldown == 5);
    assert(f.actors[0].cooldown == 0x91 && f.state.records[0].bytes[5] == 7);
    initialize(&f, 0);
    f.hint.delay = 1;
    f.field60 = 0x8000;
    run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(!f.hint.delay && f.hint.cooldown == 4 && f.field60 == 0x8000);
    initialize(&f, 0);
    f.hint.delay = 1;
    f.actors[0].height = -1;
    run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(f.hint.delay == 1 && f.hint.cooldown == 4);
    initialize(&f, 0);
    f.hint.delay = 2;
    f.ctx.self_field_60 = NULL;
    run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(f.hint.delay == 1 && f.hint.cooldown == 4);
    initialize(&f, 0);
    f.hint.delay = 1;
    f.ctx.self_field_60 = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800f044u &&
           f.hint.delay == 1);
    initialize(&f, 0);
    f.hint.cooldown = 1;
    f.ctx.self_field_60 = NULL;
    assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800f094u &&
           !f.hint.cooldown);
}

static void history(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.globals.distance = 0x10eff;
        f.extra.effective_level = 58; /* One entry, begins characterID, NOT cursorD4. */
        f.state.history[slot * 128u + f.actors[slot].character + 0x100u] = 1;
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 4, 12);
        assert(!f.field60);
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.globals.distance = 0x10f00;
        f.extra.effective_level = 59; /* Exact boundary skips invalid scan count. */
        run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.globals.distance = 0;
        f.extra.effective_level = 59;
        assert(run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT).source_address == 0x8800f108u);
        initialize(&f, slot);
        f.actors[slot].character = 11;
        f.hint.cooldown = 0;
        f.globals.distance = -1;
        f.extra.effective_level = 0;
        memset(f.state.history + slot * 128u + 0x100u, 1, 128);
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 4, 12); /* Established maximum69. */
        for (unsigned lowbit = 0; lowbit < 2; ++lowbit) {
            initialize(&f, slot);
            f.hint.cooldown = 0;
            f.ctx.views[slot].threat_ticks = 1;
            f.actors[1u - slot].flags = (uint8_t)lowbit;
            f.state.history[slot * 128u + 89u] = 3;
            put_word(f.state.records[slot].bytes + 12, 0xffffffffu);
            KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_ACCEPT);
            acceptance(r, 6u + lowbit, 12);
            assert(r.local_pc == 89 && !f.field60 && !word(f.state.records[slot].bytes + 12));
        }
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.ctx.views[slot].threat_ticks = 1;
        f.actors[slot].character = 11;
        f.state.history[slot * 128u + 97u] = 0x1a;
        put_word(f.state.records[slot].bytes + 12, 0x12345678);
        KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CLASSIFIER);
        assert(r.source_address == 0x8800f1f0u && r.local_pc == 97 && !f.field60 &&
               word(f.state.records[slot].bytes + 12) == 0x12345678u);
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.ctx.views[slot].threat_ticks = 1;
        f.actors[1u - slot].flags = 0x10;
        f.state.history[slot * 128u + 89u] = 0x1a;
        r = run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        assert(r.local_pc == 7 && !f.field60);
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.ctx.views[slot].threat_ticks = 1;
        f.ctx.views[slot].history_cursor = 0;
        f.state.history[slot * 128u + 100u] = 2;
        r = run(&f, KI_CPU_AI_INTERRUPT_ACCEPT);
        assert(r.local_pc == 100); /* 18th read wraps. */
        initialize(&f, slot);
        f.hint.cooldown = 0;
        f.ctx.views[slot].threat_ticks = 1;
        f.ctx.views[slot].history_cursor = 0;
        f.state.history[slot * 128u + 99u] = 2;
        run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        assert(f.field60); /* 19th excluded. */
    }
}

static void continuation(void) {
    Fixture f;
    initialize(&f, 0);
    KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_TIMED);
    assert(r.local_pc == 7 && r.source_address == 0x8800f3c8u && f.reads == 1 &&
           f.output[0] == 0xa5);
    initialize(&f, 0);
    f.state.records[0].bytes[5] = 0;
    r = run(&f, KI_CPU_AI_INTERRUPT_POLICY);
    assert(!r.local_pc && f.reads == 1);
    for (unsigned opcode = 0; opcode < 2; ++opcode) {
        initialize(&f, 0);
        f.state.records[0].bytes[5] = 0;
        f.script_address = 0x88012345;
        f.opcode = (uint8_t)opcode;
        put_word(f.state.records[0].bytes, f.script_address);
        r = run(&f, opcode ? KI_CPU_AI_INTERRUPT_INITIAL : KI_CPU_AI_INTERRUPT_POLICY);
        assert(r.local_pc == f.script_address && f.reads == 2 &&
               word(f.state.records[0].bytes) == f.script_address);
    }
    f.failed_address = f.script_address;
    r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
    assert(r.source_address == 0x8800f22cu && r.read_address == f.script_address &&
           f.hint.cooldown == 3);
}

static bool read_object(void *opaque, unsigned index, uint8_t offset, unsigned width,
                        uint32_t *value) {
    Fixture *f = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    assert(!f->field60 && word(f->state.records[f->ctx.self_slot].bytes + 12) == 0x12345678u);
    ++f->object_reads; /*Source self60 clear precedes all classifier loads.*/
    if (0x8808bc00u + index * 256u + offset == f->failed_object_address) {
        return false;
    }
    *value = width == 1 ? f->object_raw[index][offset] : word(f->object_raw[index] + offset);
    return true;
}

static void classifier_setup(Fixture *f, unsigned slot) {
    initialize(f, slot);
    f->hint.cooldown = 0;
    f->ctx.views[slot].threat_ticks = 1;
    f->state.history[slot * 128u + 89u] = 0x1a;
    put_word(f->state.records[slot].bytes + 12, 0x12345678u);
    f->objects = (KiCpuAiObjectsContext){.record = &f->state.records[slot],
                                         .self_slot = slot,
                                         .opponent_size = &f->size,
                                         .read_field = read_object,
                                         .read_context = f};
    f->ctx.objects = &f->objects;
}

static void classifier_boundaries(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        classifier_setup(&f, slot);
        KiCpuAiInterruptResult r = run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        assert(r.local_pc == 7 && f.object_reads == 30 && !f.field60);
        assert(word(f.state.records[slot].bytes + 12) == 0x12345678u);
        classifier_setup(&f, slot);
        f.object_raw[31][0] = 0x12;
        f.object_raw[31][0x54] = (uint8_t)(1u - slot);
        r = run(&f, KI_CPU_AI_INTERRUPT_ACCEPT);
        acceptance(r, 9, 12);
        assert(r.local_pc == 89 && !word(f.state.records[slot].bytes + 12));
        assert(!f.hint.cooldown && !f.draws && f.actors[slot].cooldown == 0x91);
        classifier_setup(&f, slot);
        f.object_raw[2][0] = 0x12;
        f.object_raw[2][0x54] = (uint8_t)(1u - slot);
        f.object_raw[2][0x8a] = 0x0c;
        put_word(f.object_raw[2] + 4, 32768u * 256u);
        r = run(&f, KI_CPU_AI_INTERRUPT_TIMED); /*Marker alone cannot replace raw sentinel.*/
        assert(r.local_pc == 7 && !f.field60 &&
               word(f.state.records[slot].bytes + 12) == 0x12345678u);
        classifier_setup(&f, slot);
        f.object_raw[2][0] = 0x12;
        f.object_raw[2][0x54] = (uint8_t)(1u - slot);
        put_word(f.object_raw[2] + 4, 46341u * 256u); /*Negative low32 metric still selects9.*/
        acceptance(run(&f, KI_CPU_AI_INTERRUPT_ACCEPT), 9, 12);
        classifier_setup(&f, slot);
        f.failed_object_address = 0x8808db00u;
        r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
        assert(r.source_address == 0x8800fea0u && r.read_address == f.failed_object_address);
        assert(!f.field60 && word(f.state.records[slot].bytes + 12) == 0x12345678u &&
               f.object_reads == 30);
        classifier_setup(&f, slot);
        f.objects.read_field = NULL;
        r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT);
        assert(r.source_address == 0x8800fea0u && r.read_address == 0x8808be00u && !f.object_reads);
        assert(!f.field60 && word(f.state.records[slot].bytes + 12) == 0x12345678u);
        classifier_setup(&f, slot);
        f.ctx.objects = NULL;
        r = run(&f, KI_CPU_AI_INTERRUPT_UNSUPPORTED_CLASSIFIER);
        assert(r.source_address == 0x8800f1f0u && !f.field60 && !f.object_reads);
        /*Irrelevant malformed binding must not be asserted before its load.*/
        classifier_setup(&f, slot);
        f.objects.self_slot = 1u - slot;
        f.actors[1u - slot].flags = 0x10;
        run(&f, KI_CPU_AI_INTERRUPT_TIMED);
        assert(!f.object_reads);
    }
}

static KiCpuAiVmActor project(const uint8_t *b) {
    return (KiCpuAiVmActor){.character = b[0],
                            .screen_x = word(b + 0x68),
                            .motion_axis_x = word(b + 0x74),
                            .motion_axis_z = word(b + 0x78),
                            .velocity_y = signed_word(word(b + 0x10)),
                            .height = signed_word(word(b + 0x98)),
                            .life = (uint16_t)(b[0x54] | (unsigned)b[0x55] << 8),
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

static void original(const char *prepath, const char *postpath, unsigned slot,
                     KiCpuAiInterruptEvent event, uint32_t local) {
    Fixture f;
    initialize(&f, slot);
    FILE *pre = fopen(prepath, "rb"), *post = fopen(postpath, "rb");
    assert(pre && post);
    f.ram = pre;
    KiCpuAiState expected;
    uint8_t out[14], raw[2][256], expected_raw[2][256];
    ram_bytes(pre, 0x88089cc8, &f.state, sizeof(f.state));
    ram_bytes(post, 0x88089cc8, &expected, sizeof(expected));
    ram_bytes(pre, 0x88087280, f.output, 14);
    ram_bytes(post, 0x88087280, out, 14);
    ram_bytes(pre, 0x8808bc00, raw, sizeof(raw));
    ram_bytes(post, 0x8808bc00, expected_raw, sizeof(expected_raw));
    for (unsigned i = 0; i < 2; ++i) {
        f.actors[i] = project(raw[i]);
        f.ctx.views[i] = (KiCpuAiInterruptActor){.source_air = raw[i][0x27],
                                                 .guard_interrupt = raw[i][0x2e],
                                                 .group_34 = raw[i][0x34],
                                                 .finish = raw[i][0x91],
                                                 .threat_ticks = raw[i][0x5f],
                                                 .history_cursor = raw[i][0xd4]};
    }
    f.field60 = word(raw[slot] + 0x60);
    f.script20 = word(raw[slot] + 0x20);
    f.hint = (KiCpuAiHint){
        .category = raw[slot][0xd6], .delay = raw[slot][0xd7], .cooldown = raw[slot][0xd8]};
    f.extra.effective_level = ram_byte(pre, 0x8808dc2c);
    uint8_t adjustment = ram_byte(pre, 0x8808dc2e);
    f.extra.adjustment = (int8_t)(adjustment < 128 ? (int)adjustment : (int)adjustment - 256);
    f.extra.special_actor = ram_word(pre, 0x88088578);
    f.size = ram_byte(pre, 0x88088518);
    f.globals.distance = signed_word(ram_word(pre, 0x880861f4));
    f.ctx.random = NULL; /* These two natural boundaries have no draws. */
    KiCpuAiInterruptResult r = run(&f, event);
    assert(r.local_pc == local && !r.category && !r.cooldown);
    assert(r.source_address == (event == KI_CPU_AI_INTERRUPT_POLICY ? 0x8800f238u : 0x8800f3c8u));
    raw[slot][0xd6] = f.hint.category;
    raw[slot][0xd7] = f.hint.delay;
    raw[slot][0xd8] = f.hint.cooldown;
    put_word(raw[slot] + 0x60, f.field60);
    put_word(raw[slot] + 0x20, f.script20);
    assert(!memcmp(&f.state, &expected, sizeof(expected)) && !memcmp(f.output, out, 14));
    assert(!memcmp(raw, expected_raw, sizeof(raw)) && f.size == ram_byte(post, 0x88088518));
    assert(!ferror(pre) && !ferror(post) && !fclose(pre) && !fclose(post));
    printf("CPU_AI_INTERRUPT_REFERENCE slot=%u event=%u local=%08x "
           "full_state2368_output14_raw_actor512_projection_adapter_size_exact passed\n",
           slot, (unsigned)event, local);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 6);
    reaction();
    finish_and_size();
    hints();
    history();
    continuation();
    classifier_boundaries();
    if (argc == 6) {
        assert(strlen(argv[3]) == 1 && (argv[3][0] == '0' || argv[3][0] == '1'));
        KiCpuAiInterruptEvent event;
        if (!strcmp(argv[4], "POLICY")) {
            event = KI_CPU_AI_INTERRUPT_POLICY;
        } else {
            assert(!strcmp(argv[4], "TIMED"));
            event = KI_CPU_AI_INTERRUPT_TIMED;
        }
        char *end;
        unsigned long local = strtoul(argv[5], &end, 16);
        assert(!*end && local <= UINT32_MAX);
        original(argv[1], argv[2], (unsigned)(argv[3][0] - '0'), event, (uint32_t)local);
    }
    puts("CPU_AI_INTERRUPT_RESULT source_boundaries=passed "
         "classifier_clock_reset_live_bridge=not_accepted");
    return 0;
}
