/* Source-boundary tests, optionally one original flat fixture at argv[1].
 * Numeric fields are hex. record_before/after=32bytes, output_before/after=10,
 * self_before/after and opponent_before/after=256 original actor bytes.
 * Other keys: self_slot,size,level,distance,latch_before/after,source,local_pc,
 * category,event (RETURN/WAIT/QUEUED/INITIAL_CONTINUE/INITIAL_LOCAL_CONTINUE/RESELECT), draw HEX;
 * optional memory ADDRESS HEXBYTES for source airborne-row reads. */
#include "core/ai/cpu_ai_timed.h"
#include "core/combat/combat.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiVmActor actors[2];
    KiCpuAiVmDirectContext vm;
    KiCpuAiTimedContext context;
    uint8_t output[10], latch;
    uint32_t field_60, draws[8];
    KiCpuAiHint hint;
    uint16_t field_28, field_92;
    uint8_t ticks, field_de, field_91;
    uint32_t memory_addresses[128], read_addresses[128];
    uint8_t memory_values[128];
    unsigned memory_count, reads;
    unsigned draw_count, draw_index;
    bool check_draw_order, check_queue39_read;
    uint8_t object_raw[32][256], counter_before;
    KiCpuAiObjectsContext objects;
    uint32_t failed_object_address;
    unsigned object_reads;
} Fixture;

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiVmActor actors[2];
    uint8_t output[10], latch;
    uint32_t field_60;
    KiCpuAiHint hint;
    uint16_t field_28, field_92;
    uint8_t ticks, field_de, field_91;
} Expected;

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static uint16_t half(const uint8_t *bytes) {
    return (uint16_t)((unsigned)bytes[0] | ((unsigned)bytes[1] << 8));
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    if (f->check_draw_order) {
        assert(f->latch == 7);
        assert(f->record.bytes[5] == 9);
        assert(f->output[0] == 0x40 && f->output[8] == 0x48);
    }
    assert(f->draw_index < f->draw_count);
    return f->draws[f->draw_index++];
}

static void memory_byte(Fixture *f, uint32_t address, uint8_t value) {
    assert(f->memory_count < 128);
    f->memory_addresses[f->memory_count] = address;
    f->memory_values[f->memory_count++] = value;
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *f = opaque;
    assert(f->reads < 128);
    f->read_addresses[f->reads++] = address;
    if (f->check_queue39_read && address == 0x880105aau) {
        assert(f->actors[f->vm.self_slot].queued_action == 0);
        assert(f->actors[f->vm.self_slot].received_metadata == 0 && f->record.bytes[5] == 9);
        assert(f->output[0] == 0x40 && f->output[8] == 0x48);
    }
    for (unsigned i = 0; i < f->memory_count; ++i) {
        if (f->memory_addresses[i] == address) {
            *value = f->memory_values[i];
            return true;
        }
    }
    return false;
}

static void initialize(Fixture *f, uint8_t opcode) {
    memset(f, 0, sizeof(*f));
    for (unsigned i = 0; i < sizeof(f->record.bytes); ++i) {
        f->record.bytes[i] = (uint8_t)(0x80u + i);
    }
    for (unsigned i = 0; i < sizeof(f->output); ++i) {
        f->output[i] = (uint8_t)(0x40u + i);
    }
    put_word(f->record.bytes, 0x88082004u);
    put_word(f->record.bytes + 8, 0xa50302f1u);
    f->record.bytes[4] = opcode;
    f->record.bytes[5] = 9;
    f->record.bytes[0x0c] = 80;
    f->record.bytes[0x0d] = 0;
    f->record.bytes[0x15] = 0;
    f->actors[0] = (KiCpuAiVmActor){.character = 8, .flags = 4, .command_gate = 7};
    f->actors[1] = (KiCpuAiVmActor){.character = 2, .life = 0x4000, .danger = 1};
    f->field_60 = 0x12340000u;
    f->vm = (KiCpuAiVmDirectContext){.record = &f->record,
                                     .actors = f->actors,
                                     .random = draw,
                                     .random_context = f,
                                     .read_byte = read_byte,
                                     .read_context = f,
                                     .globals = {.distance = 0x2000}};
    f->context = (KiCpuAiTimedContext){.vm = &f->vm,
                                       .output = f->output,
                                       .self_field_60 = &f->field_60,
                                       .opponent_size = 20,
                                       .effective_level = 31,
                                       .selection_latch = &f->latch,
                                       .self_hint = &f->hint,
                                       .opponent_field_28 = &f->field_28,
                                       .self_threat_ticks = &f->ticks,
                                       .self_boundary_hold = &f->field_de,
                                       .opponent_finish = &f->field_91,
                                       .opponent_danger_ticks = &f->field_92};
}

static Expected snapshot(const Fixture *f) {
    Expected e = {.record = f->record,
                  .latch = f->latch,
                  .field_60 = f->field_60,
                  .hint = f->hint,
                  .field_28 = f->field_28,
                  .ticks = f->ticks,
                  .field_de = f->field_de,
                  .field_91 = f->field_91,
                  .field_92 = f->field_92};
    memcpy(e.actors, f->actors, sizeof(e.actors));
    memcpy(e.output, f->output, sizeof(e.output));
    return e;
}

static void expected_cached(Expected *e) {
    memcpy(e->output, e->record.bytes + 8, 4);
    e->output[8] = e->output[9] = 0;
    e->record.bytes[5] = (uint8_t)((unsigned)e->record.bytes[5] - 1u);
}

static uint32_t handler(uint8_t opcode) {
    switch (opcode) {
    case 1:
    case 2:
    case 3:
        return 0x8800fff8u;
    case 4:
        return 0x8801028cu;
    case 5:
        return 0x88010360u;
    case 6:
        return 0x8800f92cu;
    case 7:
        return 0x8800faf0u;
    case 8:
        return 0x8800ffc8u;
    case 9:
        return 0x8800fe0cu;
    case 10:
        return 0x8800ff98u;
    case 12:
        return 0x8800f948u;
    case 15:
        return 0x88010394u;
    case 35:
        return 0x8801033cu;
    case 37:
        return 0x880103e8u;
    case 38:
        return 0x880103b8u;
    case 39:
        return 0x8801047cu;
    case 11:
    case 26:
        return 0x88010270u;
    case 36:
        return 0x88010328u;
    default:
        return 0;
    }
}

static void check(Fixture *f, const Expected *e, KiCpuAiTimedEvent event, uint32_t source,
                  uint32_t pc, uint32_t category) {
    uint32_t original_handler = handler(f->record.bytes[4]);
    KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f->context);
    assert(r.event == event && r.source_address == source && r.local_pc == pc &&
           r.category == category);
    if (original_handler) {
        assert(r.handler_address == original_handler);
    }
    assert(!memcmp(&f->record, &e->record, sizeof(e->record)));
    assert(!memcmp(f->actors, e->actors, sizeof(e->actors)));
    assert(!memcmp(f->output, e->output, sizeof(e->output)));
    assert(f->latch == e->latch && f->field_60 == e->field_60);
    assert(!memcmp(&f->hint, &e->hint, sizeof(f->hint)) && f->field_28 == e->field_28);
    assert(f->ticks == e->ticks && f->field_de == e->field_de && f->field_91 == e->field_91 &&
           f->field_92 == e->field_92);
    assert(!r.read_address);
    assert(f->draw_index == f->draw_count);
}

static void cached_case(Fixture *f) {
    Expected e = snapshot(f);
    expected_cached(&e);
    check(f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
}

static void advance_case(Fixture *f) {
    Expected e = snapshot(f);
    e.record.bytes[5] = 0;
    check(f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, word(e.record.bytes), 0);
}

static void wait_and_tail_boundaries(void) {
    Fixture f;
    const uint8_t opcodes[] = {5, 11, 26, 36};
    for (unsigned i = 0; i < sizeof(opcodes); ++i) {
        for (unsigned timer = 0; timer < 2; ++timer) {
            initialize(&f, opcodes[i]);
            f.record.bytes[5] = (uint8_t)timer;
            cached_case(&f); /* timer0 wraps255; timer1 reaches0 but still returns. */
        }
    }
    for (unsigned state = 0; state < 3; ++state) {
        initialize(&f, 5);
        f.actors[0].action_mask = (uint8_t)(state == 0 ? 1 : state == 1 ? 0xc0 : 0);
        f.actors[0].command_gate = 0xff;
        if (state == 1) {
            cached_case(&f);
        } else {
            if (state == 2) {
                f.actors[0].flags = 0;
            }
            advance_case(&f);
        }
    }
    initialize(&f, 36);
    f.actors[0].height = -1;
    f.actors[0].action_mask = 1;
    cached_case(&f); /* Airborne36 bypasses5's immediate advance. */
    initialize(&f, 36);
    f.actors[0].action_mask = 1;
    f.vm.self_slot = 1;
    f.actors[1].flags = 0;
    advance_case(&f); /* Uses original slot, not actor0. */
    uint8_t shared_output[14], expected_output[14];
    for (unsigned i = 0; i < sizeof(shared_output); ++i) {
        shared_output[i] = (uint8_t)(0xb0u + i);
    }
    memcpy(expected_output, shared_output, sizeof(shared_output));
    initialize(&f, 11);
    f.context.output = shared_output + 4;
    memcpy(expected_output + 4, f.record.bytes + 8, 4);
    expected_output[12] = expected_output[13] = 0;
    assert(ki_cpu_ai_vm_timed(&f.context).event == KI_CPU_AI_TIMED_RETURN);
    assert(!memcmp(shared_output, expected_output, sizeof(shared_output)));
    /* Shared-span writes are visible in adjacent storage, with no private copy. */
}

static void completion_case(Fixture *f, bool increment, bool reset) {
    Expected e = snapshot(f);
    if (increment) {
        e.record.bytes[0x15] = (uint8_t)((reset ? 0u : (unsigned)e.record.bytes[0x15]) + 1u);
    }
    if (e.field_60 & 0x8000u) {
        expected_cached(&e);
    } else {
        e.field_60 = 0;
        e.record.bytes[5] = 0;
    }
    check(f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
}

static void timed4_boundaries(void) {
    Fixture f;
    initialize(&f, 4);
    f.actors[1].life = 0;
    f.actors[1].danger = 0;
    f.actors[0].height = 1;
    f.record.bytes[0x0a] = 0;
    completion_case(&f, false, false); /* Opponent gate bypasses airborne/buttons. */
    initialize(&f, 4);
    f.record.bytes[0x0a] = 0xc0;
    cached_case(&f);
    for (unsigned actor = 0; actor < 2; ++actor) {
        initialize(&f, 4);
        f.actors[actor].height = -1;
        f.record.bytes[0x15] = 99;
        cached_case(&f);
    }
    initialize(&f, 4);
    f.record.bytes[0x15] = 34;
    Expected e = snapshot(&f);
    e.record.bytes[0x15] = 35;
    expected_cached(&e);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    initialize(&f, 4);
    f.record.bytes[0x15] = 35;
    completion_case(&f, true, false);
    initialize(&f, 4);
    f.record.bytes[0x15] = 255;
    completion_case(&f, true, false);
    initialize(&f, 4);
    f.record.bytes[0x15] = 255;
    f.actors[0].flags = 0xc0;
    e = snapshot(&f);
    e.record.bytes[0x15] = 1;
    expected_cached(&e);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    for (unsigned sign = 0; sign < 2; ++sign) {
        initialize(&f, 4);
        f.record.bytes[0x15] = 35;
        f.field_60 = sign ? 0x12348000u : 0xffff7fffu;
        completion_case(&f, true, false); /* LH sign and fullword clear. */
    }
    initialize(&f, 4);
    f.record.bytes[0x15] = 35;
    f.context.self_field_60 = NULL;
    e = snapshot(&f);
    e.record.bytes[0x15] = 36;
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x880102fcu, 0, 0);
}

/* Canonical +60/+62 are separate native owners. The raw fallback is poisoned
 * when callbacks own them; these observers also pin the source write phase. */
typedef struct {
    Fixture *fixture;
    KiCancelState cancel;
    unsigned reads, writes, reads_before_write;
    bool raw_view;
    uint8_t old_output[10];
} Timed60Access;

static void observe_timed60(const Timed60Access *access) {
    const Fixture *f = access->fixture;
    assert(f->record.bytes[0x15] == 36 && f->record.bytes[5] == 9);
    assert(!memcmp(f->output, access->old_output, sizeof(f->output)));
}

static uint32_t read_timed60(void *opaque) {
    Timed60Access *access = opaque;
    observe_timed60(access);
    ++access->reads;
    return access->raw_view ? access->fixture->field_60
                            : (uint32_t)(access->cancel.mask & 0xffffu) |
                                  ((uint32_t)(access->cancel.pressed & 0xffffu) << 16);
}

static void write_timed60(void *opaque, uint32_t value) {
    Timed60Access *access = opaque;
    observe_timed60(access);
    assert(access->reads == access->reads_before_write && !value);
    ++access->writes;
    if (access->raw_view) {
        access->fixture->field_60 = value;
    } else {
        access->cancel.mask = value & 0xffffu;
        access->cancel.pressed = value >> 16;
    }
}

static void timed60_setup(Fixture *f, Timed60Access *access) {
    initialize(f, 4);
    f->record.bytes[0x15] = 35;
    f->field_60 = 0x22228000u; /* Negative fallback must not veto callback completion. */
    *access = (Timed60Access){.fixture = f,
                              .reads_before_write = 1,
                              .cancel = {.mask = 0x7fff, .pressed = 0xffff, .script = 0xdeadbeefu}};
    memcpy(access->old_output, f->output, sizeof(f->output));
    f->context.read_field_60 = read_timed60;
    f->context.write_field_60 = write_timed60;
    f->context.field_60_context = access;
}

static void timed60_callbacks(void) {
    Fixture f;
    Timed60Access access;
    Expected e;
    timed60_setup(&f, &access);
    f.record.bytes[0x0a] = 0xc0;
    cached_case(&f);
    assert(!access.reads && !access.writes);
    assert(access.cancel.mask == 0x7fff && access.cancel.pressed == 0xffff);

    timed60_setup(&f, &access);
    e = snapshot(&f);
    e.record.bytes[0x15] = 36;
    e.record.bytes[5] = 0;
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    assert(access.reads == 1 && access.writes == 1);
    assert(!access.cancel.mask && !access.cancel.pressed && access.cancel.script == 0xdeadbeefu);

    timed60_setup(&f, &access);
    access.cancel.mask = 0x8000;
    access.cancel.pressed = 0x1234;
    f.context.self_field_60 = NULL;
    f.context.write_field_60 = NULL;
    e = snapshot(&f);
    e.record.bytes[0x15] = 36;
    expected_cached(&e);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    assert(access.reads == 1 && !access.writes);
    assert(access.cancel.mask == 0x8000 && access.cancel.pressed == 0x1234);

    timed60_setup(&f, &access);
    f.context.self_field_60 = NULL;
    f.context.read_field_60 = NULL;
    e = snapshot(&f);
    e.record.bytes[0x15] = 36;
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x880102fcu, 0, 0);
    assert(!access.reads && !access.writes);

    timed60_setup(&f, &access);
    f.context.self_field_60 = NULL;
    f.context.write_field_60 = NULL;
    e = snapshot(&f);
    e.record.bytes[0x15] = 36;
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x8801030cu, 0, 0);
    assert(access.reads == 1 && !access.writes);
    assert(access.cancel.mask == 0x7fff && access.cancel.pressed == 0xffff);

    /* Per-operation precedence: mixed routes share a single raw canonical word;
     * unlike the split-owner case, the callback and pointer deliberately alias. */
    for (unsigned callback_write = 0; callback_write < 2; ++callback_write) {
        timed60_setup(&f, &access);
        access.raw_view = true;
        f.field_60 = 0xffff7fffu;
        access.reads_before_write = 0;
        if (callback_write) {
            f.context.read_field_60 = NULL;
        } else {
            f.context.write_field_60 = NULL;
        }
        e = snapshot(&f);
        e.record.bytes[0x15] = 36;
        e.record.bytes[5] = 0;
        e.field_60 = 0;
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        assert(access.reads == (callback_write ? 0u : 1u));
        assert(access.writes == callback_write);
        assert(access.cancel.mask == 0x7fff && access.cancel.pressed == 0xffff);
    }
}

static void reselect_case(Fixture *f) {
    Expected e = snapshot(f);
    e.latch = 1;
    check(f, &e, KI_CPU_AI_TIMED_RESELECT, 0x8800f400u, 0, e.record.bytes[0x0d]);
}

static void timed1_boundaries(void) {
    Fixture f;
    initialize(&f, 1);
    f.vm.random = NULL;
    f.context.selection_latch = NULL;
    cached_case(&f); /* D0 skips RNG/latch entirely. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.context.self_hint = NULL;
    Expected e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x88010084u, 0, 0);
    const uint8_t levels[] = {0, 17, 18, 23, 24, 30, 31};
    for (unsigned i = 0; i < sizeof(levels); ++i) {
        initialize(&f, (uint8_t)(1u + i % 3u));
        f.record.bytes[0x0d] = 7;
        f.context.effective_level = levels[i];
        if (levels[i] < 31) {
            f.draws[0] = levels[i] < 18 ? 16u : levels[i] < 24 ? 8u : 4u;
            f.draw_count = 1;
        } else {
            f.vm.random = NULL;
        }
        reselect_case(&f); /* RNG bit immediately above each mask must not gate. */
    }
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.context.effective_level = 17;
    f.draws[0] = 1;
    f.draw_count = 1;
    f.context.selection_latch = NULL;
    cached_case(&f); /* Nonzero mask skips later missing latch. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.context.effective_level = 24;
    f.draws[0] = 0;
    f.draw_count = 1;
    f.latch = 7;
    f.check_draw_order = true;
    cached_case(&f); /* Must draw before the already-set latch check. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.context.effective_level = 30;
    f.vm.random = NULL;
    e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM, 0x880101ecu, 0, 0);
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.context.effective_level = 18;
    f.draws[0] = 0;
    f.draw_count = 1;
    f.context.selection_latch = NULL;
    e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x88010230u, 0, 0);
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.vm.globals.distance = 100 * 256;
    cached_case(&f); /* Strict distance comparison, equality fails. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.vm.globals.distance = 100 * 256 - 1;
    reselect_case(&f);
    initialize(&f, 1);
    f.record.bytes[0x0d] = 7;
    f.vm.globals.distance = 120 * 256;
    f.actors[0].height = -1;
    reselect_case(&f); /* Any nonzero raw height adds32. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 255;
    f.vm.globals.distance = -1;
    reselect_case(&f); /* Do not clamp or silently classify category operands. */
}

static void d5_initialize(Fixture *f, uint16_t q) {
    initialize(f, 1);
    f->record.bytes[0x0d] = 5;
    f->field_28 = q;
    f->actors[1].height = 10000;
    f->actors[1].screen_x = 1;
    f->actors[1].facing = 0x80;
    uint32_t row = 0x88010054u + (uint32_t)f->actors[0].character * 4u;
    for (unsigned i = 0; i < 3; ++i) {
        memory_byte(f, row + i, (uint8_t)(250u + i));
    }
}

static void d5_category_case(Fixture *f, uint32_t category) {
    Expected e = snapshot(f);
    e.latch = 1;
    check(f, &e, KI_CPU_AI_TIMED_RESELECT, 0x8800f400u, 0, category);
}

static void d5_boundaries(void) {
    Fixture f;
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.actors[0].velocity_y = 1;
    f.actors[1].flags = 0x11;
    f.actors[1].height = 1;
    f.context.self_hint = NULL;
    f.context.opponent_field_28 = NULL;
    reselect_case(&f);
    assert(!f.reads); /* Positive self10 skips all D5 gates. */
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.actors[1].flags = 1;
    f.context.self_hint = NULL;
    f.vm.random = NULL;
    cached_case(&f);
    const uint8_t delays[] = {0, 1, 24, 25, 255};
    for (unsigned i = 0; i < sizeof(delays); ++i) {
        initialize(&f, 1);
        f.record.bytes[0x0d] = 5;
        f.hint.delay = delays[i];
        if (delays[i] && delays[i] < 25) {
            cached_case(&f);
        } else {
            reselect_case(&f);
        }
        assert(!f.reads);
    }
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.actors[0].height = 1;
    f.context.self_hint = NULL;
    Expected e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x88010084u, 0, 0);
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.actors[0].height = 1;
    f.actors[1].flags = 1;
    f.context.opponent_field_28 = NULL;
    f.vm.globals.distance = 120 * 256;
    reselect_case(&f);
    assert(!f.reads);
    initialize(&f, 1);
    f.record.bytes[0x0d] = 5;
    f.actors[1].flags = 0x10;
    f.context.opponent_field_28 = NULL;
    reselect_case(&f); /* Opponent98 zero bypass. */
    d5_initialize(&f, 0);
    f.actors[1].flags = 0x10;
    f.vm.random = NULL;
    cached_case(&f);
    assert(!f.reads);
    d5_initialize(&f, 0);
    f.context.opponent_field_28 = NULL;
    e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x880100d4u, 0, 0);

    d5_initialize(&f, 0x8000);
    d5_category_case(&f, 27);
    assert(f.reads == 2 && f.read_addresses[1] == f.read_addresses[0] + 2u);
    d5_initialize(&f, 0);
    f.actors[1].facing = 0;
    d5_category_case(&f, 12); /* Relative XOR nonnegative keeps overwritten12. */
    assert(f.reads == 3 && f.read_addresses[1] == f.read_addresses[0] + 2u &&
           f.read_addresses[2] == f.read_addresses[0] + 1u);
    d5_initialize(&f, 1);
    f.actors[0].screen_x = 0xffffffffu;
    f.actors[1].screen_x = 0;
    f.actors[1].facing = 0;
    d5_category_case(&f, 12);
    assert(f.reads == 1); /* SUBU wraps to+1. */
    d5_initialize(&f, 0);
    f.actors[1].velocity_y = 1280;
    d5_category_case(&f, 21);
    d5_initialize(&f, 0);
    f.actors[1].velocity_y = 1281;
    d5_category_case(&f, 26);
    d5_initialize(&f, 1);
    f.vm.globals.distance = 88 * 256;
    f.actors[1].height = 14336;
    d5_category_case(&f, 26);
    d5_initialize(&f, 1);
    f.vm.globals.distance = 89 * 256;
    f.actors[1].height = 14336;
    d5_category_case(&f, 21);
    d5_initialize(&f, 1);
    f.vm.globals.distance = 88 * 256;
    f.actors[1].height = 14337;
    d5_category_case(&f, 21);
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = -1;
    f.vm.globals.distance = 10 * 256;
    f.actors[1].height = 74 * 256;
    d5_category_case(&f, 12); /* hq==d, strict comparison fails. */
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = -1;
    f.vm.globals.distance = 10 * 256;
    f.actors[1].height = 74 * 256 - 1;
    d5_category_case(&f, 21);
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = 0;
    f.actors[1].height = 14337;
    f.vm.globals.distance = 67 * 256;
    d5_category_case(&f, 12);
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = 0;
    f.actors[1].height = 14337;
    f.vm.globals.distance = 68 * 256;
    d5_category_case(&f, 21);
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = -1;
    f.actors[1].height = -1;
    f.vm.globals.distance = -65 * 256;
    d5_category_case(&f, 12); /* SRA(-1,8)-64=-65, equality fails. */
    d5_initialize(&f, 1);
    f.actors[1].velocity_y = -1;
    f.actors[1].height = 63 * 256;
    f.vm.globals.distance = -1;
    d5_category_case(&f, 12); /* SRA(-1,8)=-1, not truncation0. */
    const uint16_t q_values[] = {1, 0x8000, 0};
    const unsigned spacing_values[] = {250, 252, 251};
    const uint32_t categories[] = {21, 27, 21};
    for (unsigned i = 0; i < 3; ++i) {
        d5_initialize(&f, q_values[i]);
        f.vm.globals.distance = (int32_t)((spacing_values[i] + 20u) * 256u);
        cached_case(&f); /* Selected final byte controls the strict threshold. */
        d5_initialize(&f, q_values[i]);
        f.vm.globals.distance = (int32_t)((spacing_values[i] + 20u) * 256u - 1u);
        d5_category_case(&f, categories[i]);
    }

    const unsigned failed[] = {0, 2, 1};
    const uint32_t sources[] = {0x880101b0u, 0x880101c0u, 0x880101c4u};
    for (unsigned i = 0; i < 3; ++i) {
        d5_initialize(&f, 0);
        f.context.effective_level = 0;
        f.vm.random = NULL;
        uint32_t row = f.memory_addresses[0];
        f.memory_count = 0;
        for (unsigned j = 0; j < 3; ++j) {
            if (j != failed[i]) {
                memory_byte(&f, row + j, 250);
            }
        }
        e = snapshot(&f);
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_READ && r.source_address == sources[i]);
        assert(r.read_address == row + failed[i] && f.reads == i + 1u && !f.draw_index);
        assert(!memcmp(&f.record, &e.record, sizeof(e.record)) && !memcmp(f.output, e.output, 10));
        assert(!memcmp(f.actors, e.actors, sizeof(e.actors)) && f.latch == e.latch);
    }
}

static void routing_and_spacing_boundaries(void) {
    Fixture f;
    const uint8_t pure[] = {13, 14, 16, 17, 18, 19, 20, 21, 22, 23,
                            24, 25, 27, 28, 29, 30, 31, 32, 33, 34};
    for (unsigned i = 0; i < sizeof(pure); ++i) {
        initialize(&f, pure[i]);
        f.vm.read_byte = NULL;
        f.vm.random = NULL;
        f.context.self_threat_ticks = NULL;
        f.context.self_hint = NULL;
        Expected e = snapshot(&f);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        assert(!f.reads && !f.draw_index);
    }
    for (int delta = -1; delta <= 1; ++delta) {
        initialize(&f, 8);
        f.record.bytes[0x0e] = 255;
        f.context.opponent_size = 255;
        f.vm.globals.distance = 510 * 256 + delta; /*No byte truncation.*/
        if (delta < 0) {
            advance_case(&f);
        } else {
            cached_case(&f);
        }
    }
    for (int height = -1; height <= 1; ++height) {
        for (int velocity = -512; velocity <= -511; ++velocity) {
            initialize(&f, 10);
            f.record.bytes[0x0e] = 5;
            f.actors[1].height = 5 * 256 + height;
            f.actors[1].velocity_y = velocity;
            if (height > 0 || velocity == -511) {
                cached_case(&f);
            } else {
                advance_case(&f);
            }
        }
    }
    for (unsigned branch = 0; branch < 4; ++branch) {
        initialize(&f, 35);
        f.actors[0].height = 1;
        f.actors[0].action_mask = 1;
        f.actors[0].command_gate = branch ? 7 : 0;
        f.record.bytes[0x16] = branch == 1 ? 7 : 0;
        f.record.bytes[0x17] = branch == 2 ? 7 : 0;
        if (branch == 1 || branch == 2) {
            cached_case(&f);
        } else {
            advance_case(&f);
        }
    }
    /*Timed7 reads operands at stored localPC, publishes C before second read,
     * and returns f394 with advanced LOCAL pc, preserving timer/stored cursor.*/
    initialize(&f, 7);
    uint32_t pc = word(f.record.bytes);
    memory_byte(&f, pc + 1u, 250);
    memory_byte(&f, pc + 2u, 31);
    Expected e = snapshot(&f);
    e.record.bytes[0x0c] = 14;
    e.record.bytes[0x0d] = 31;
    check(&f, &e, KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE, 0x8800f394u, pc + 4u, 0);
    assert(f.reads == 2 && f.read_addresses[0] == pc + 1u && f.read_addresses[1] == pc + 2u);
    for (unsigned failed = 0; failed < 2; ++failed) {
        initialize(&f, 7);
        if (failed) {
            memory_byte(&f, pc + 1u, 250);
        }
        e = snapshot(&f);
        if (failed) {
            e.record.bytes[0x0c] = 14;
        }
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_READ);
        assert(r.source_address == (failed ? 0x8800fb08u : 0x8800faf4u));
        assert(r.read_address == pc + 1u + failed && f.reads == failed + 1u);
        assert(!memcmp(&f.record, &e.record, sizeof(e.record)) && !memcmp(f.output, e.output, 10));
    }
    initialize(&f, 7);
    put_word(f.record.bytes, 0xfffffffeu);
    memory_byte(&f, 0xffffffffu, 1);
    memory_byte(&f, 0, 2);
    e = snapshot(&f);
    e.record.bytes[0x0c] = 21;
    e.record.bytes[0x0d] = 2;
    check(&f, &e, KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE, 0x8800f394u, 2, 0);
}

static void expected_emit(Expected *e, uint32_t controls) {
    put_word(e->output, controls);
    e->output[8] = e->output[9] = 0;
    e->record.bytes[5] = (uint8_t)((unsigned)e->record.bytes[5] - 1u);
}

static void raw_wait_boundaries(void) {
    Fixture f;
    initialize(&f, 15);
    f.actors[1].flags = 0x40;
    f.context.self_threat_ticks = NULL;
    advance_case(&f); /*First guard bypasses missing5F.*/
    initialize(&f, 15);
    f.context.self_threat_ticks = NULL;
    Expected e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x880103a4u, 0, 0);
    initialize(&f, 15);
    cached_case(&f);
    for (unsigned opcode = 15; opcode <= 38; ++opcode) {
        if (opcode != 15 && opcode != 37 && opcode != 38) {
            continue;
        }
        for (unsigned facing = 0; facing < 2; ++facing) {
            for (unsigned crouch = 0; crouch < 2; ++crouch) {
                initialize(&f, (uint8_t)opcode);
                f.ticks = 255;
                f.actors[0].facing = facing ? 0x80 : 0x7f;
                f.actors[1].flags = (uint8_t)crouch;
                f.record.bytes[5] = 0;
                e = snapshot(&f);
                expected_emit(&e, (0x100u | (crouch ? 0x80u : 0u)) ^ (facing ? 0x300u : 0u));
                check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
            }
        }
    }
    for (unsigned timer = 0; timer <= 4; ++timer) {
        initialize(&f, 38);
        f.actors[1].flags = 0x40;
        f.context.self_threat_ticks = NULL;
        f.record.bytes[5] = (uint8_t)timer;
        e = snapshot(&f);
        if (timer >= 3) {
            e.record.bytes[5] = 3;
        }
        check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT, 0x880103ecu, 0, 0);
    }
    const uint8_t flag_patterns[] = {0, 0x40, 0x80, 0xc0};
    for (unsigned i = 0; i < sizeof(flag_patterns); ++i) {
        initialize(&f, 38);
        f.actors[1].flags = flag_patterns[i];
        f.ticks = 1;
        f.record.bytes[5] = 255;
        e = snapshot(&f);
        if (flag_patterns[i] == 0x40) {
            e.record.bytes[5] = 3;
        }
        expected_emit(&e, 0x100);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    }
    for (unsigned opcode = 37; opcode <= 38; ++opcode) {
        initialize(&f, (uint8_t)opcode);
        f.record.bytes[0x0e] = 1;
        f.actors[1].height = 257;
        e = snapshot(&f);
        expected_emit(&e, word(e.record.bytes + 8) & 0xffffu);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        initialize(&f, (uint8_t)opcode);
        advance_case(&f); /*Oppheight0.*/
        initialize(&f, (uint8_t)opcode);
        f.actors[1].height = 1;
        f.actors[1].velocity_y = -511;
        e = snapshot(&f);
        expected_emit(&e, word(e.record.bytes + 8) & 0xffffu);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        initialize(&f, (uint8_t)opcode);
        f.actors[1].height = 1;
        f.actors[1].velocity_y = -512;
        if (opcode == 37) {
            advance_case(&f);
        } else {
            e = snapshot(&f);
            memset(e.record.bytes, 0, 8);
            check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        }
    }
    initialize(&f, 38);
    f.actors[1].height = 1;
    f.actors[1].velocity_y = -512;
    f.actors[0].height = -1;
    e = snapshot(&f);
    expected_emit(&e, word(e.record.bytes + 8) & 0xffffu);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    initialize(&f, 38);
    f.actors[1].flags = 0x40;
    f.actors[1].height = 1;
    f.actors[1].velocity_y = -512;
    e = snapshot(&f);
    e.record.bytes[5] = 0;
    check(&f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, word(e.record.bytes), 0);
}

static void direct_routing_boundaries(void) {
    Fixture f;
    initialize(&f, 6);
    f.actors[0].height = 1;
    f.vm.read_byte = NULL;
    f.vm.random = NULL;
    Expected e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN_WAIT, 0x8800f930u, 0, 0);
    initialize(&f, 12);
    f.vm.read_byte = NULL;
    e = snapshot(&f);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN_WAIT, 0x8800f950u, 0, 0);
    initialize(&f, 12);
    f.actors[0].action_mask = 1;
    f.actors[0].command_gate = 0;
    e = snapshot(&f);
    KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
    assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_READ && r.source_address == 0x8800f99cu);
    assert(r.read_address == word(f.record.bytes) + 1u && f.reads == 1);
    assert(!memcmp(&f.record, &e.record, sizeof(e.record)) && !memcmp(f.output, e.output, 10));
    initialize(&f, 12);
    f.actors[0].action_mask = 1;
    f.actors[0].command_gate = 0;
    f.actors[0].hits = 3;
    f.actors[1].flags = 0x10;
    f.actors[1].danger = 0;
    f.actors[1].second_bar = 1;
    f.actors[1].life = 0x1000;
    memory_byte(&f, word(f.record.bytes) + 1u, 0x53);
    f.vm.random = NULL;
    e = snapshot(&f);
    e.actors[0].queued_action = 0x53;
    check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM, 0x8800fa68u, 0, 0);
    assert(f.reads == 1); /*BF publication before unsupported RNG, no cleanup.*/
}

static void initialize39(Fixture *f, int delta) {
    initialize(f, 39);
    f->field_91 = 1;
    f->field_92 = 80;
    f->actors[0].action_mask = 1;
    f->actors[0].command_gate = 0xff;
    f->vm.globals.distance = (94 + delta) * 256;
    memory_byte(f, 0x88033e8du, 30);
    memory_byte(f, 0x880105abu, 124);
    memory_byte(f, 0x880105aau, 0x53);
}

static void queue39_case(Fixture *f) {
    Expected e = snapshot(f);
    e.actors[f->vm.self_slot].queued_action = 0x53;
    e.actors[f->vm.self_slot].received_metadata = 150;
    e.record.bytes[5] = 0;
    check(f, &e, KI_CPU_AI_TIMED_RETURN_QUEUED, 0x8800f3ecu, 0, 0);
    assert(f->reads == 3 && f->read_addresses[0] == 0x88033e8du &&
           f->read_addresses[1] == 0x880105abu && f->read_addresses[2] == 0x880105aau);
}

static void timed39_boundaries(void) {
    Fixture f;
    for (unsigned missing = 0; missing < 3; ++missing) {
        initialize39(&f, -9);
        if (!missing) {
            f.context.opponent_finish = NULL;
        } else if (missing == 1) {
            f.context.opponent_danger_ticks = NULL;
        } else {
            f.context.self_boundary_hold = NULL;
        }
        Expected e = snapshot(&f);
        check(&f, &e, KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT,
              !missing       ? 0x8801047cu
              : missing == 1 ? 0x88010494u
                             : 0x880104f8u,
              0, 0);
        assert(f.reads == (missing == 2 ? 2u : 0u));
    }
    for (unsigned guard = 0; guard < 3; ++guard) {
        initialize39(&f, -8);
        f.vm.read_byte = NULL;
        f.context.self_boundary_hold = NULL;
        if (!guard) {
            f.field_91 = 0;
            f.context.opponent_danger_ticks = NULL;
        } else if (guard == 1) {
            f.actors[1].danger = 0;
            f.context.opponent_danger_ticks = NULL;
        } else {
            f.field_92 = 79;
        }
        advance_case(&f);
        assert(!f.reads);
    }
    initialize39(&f, -8);
    f.check_queue39_read = true;
    queue39_case(&f);
    initialize39(&f, 0);
    f.context.self_boundary_hold = NULL;
    cached_case(&f);
    assert(f.reads == 2);
    initialize39(&f, -9);
    f.field_de = 1;
    advance_case(&f);
    assert(f.reads == 2);
    initialize39(&f, -9);
    Expected e = snapshot(&f);
    expected_emit(&e, word(e.record.bytes + 8) ^ 0x300u);
    check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
    /*SRA(-1)=-1, threshold0 ->nearqueue; truncating division would cached-return.*/
    initialize39(&f, 0);
    f.memory_values[0] = f.memory_values[1] = 30;
    f.vm.globals.distance = -1;
    f.context.self_boundary_hold = NULL;
    e = snapshot(&f);
    e.actors[0].queued_action = 0x53;
    e.actors[0].received_metadata = 150;
    e.record.bytes[5] = 0;
    check(&f, &e, KI_CPU_AI_TIMED_RETURN_QUEUED, 0x8800f3ecu, 0, 0);
    for (int delta = -8; delta <= -1; ++delta) {
        initialize39(&f, delta);
        f.context.self_boundary_hold = NULL;
        f.actors[0].velocity_y = 256;
        queue39_case(&f);
    }
    /*Controlled original clock502: observed distance56b6, threshold94, action53,
     * BF0->53/state47=96/cursor34f38. Unrecorded velocity/locks/fullrecord/output
     * are supplied below; this is a PROJECTED SOURCE witness, not full oracle.*/
    initialize39(&f, -8);
    f.vm.globals.distance = 0x56b6;
    put_word(f.record.bytes, 0x88034f38u);
    f.record.bytes[5] = 0xd4;
    queue39_case(&f);
    for (unsigned guard = 0; guard < 8; ++guard) {
        initialize39(&f, -8);
        f.memory_count = 2;
        f.context.self_boundary_hold = NULL;
        switch (guard) {
        case 0:
            f.actors[0].height = -1;
            break;
        case 1:
            f.actors[1].height = 1;
            break;
        case 2:
            f.actors[0].velocity_y = 257;
            break;
        case 3:
            f.actors[0].action_mask = 0xc0;
            break;
        case 4:
            f.vm.globals.danger_lock = 0x80;
            break;
        case 5:
            f.vm.globals.result_ticks = 0x80;
            break;
        case 6:
            f.vm.globals.ultra_mode = 0x8000;
            break;
        default:
            f.vm.globals.finishing_type = 0x8000;
            break;
        }
        e = snapshot(&f);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        assert(f.reads == 2); /*Never action-read or timer-countdown on rejection.*/
    }
    for (unsigned failed = 0; failed < 3; ++failed) {
        initialize39(&f, -8);
        uint32_t address = f.memory_addresses[failed];
        for (unsigned i = failed; i + 1u < f.memory_count; ++i) {
            f.memory_addresses[i] = f.memory_addresses[i + 1u];
            f.memory_values[i] = f.memory_values[i + 1u];
        }
        --f.memory_count;
        e = snapshot(&f);
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        const uint32_t sources[] = {0x880104c8u, 0x880104ccu, 0x88010588u};
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_READ && r.source_address == sources[failed]);
        assert(r.read_address == address && f.reads == failed + 1u);
        assert(!memcmp(&f.record, &e.record, sizeof(e.record)) &&
               !memcmp(f.actors, e.actors, sizeof(e.actors)));
        assert(!memcmp(f.output, e.output, 10));
    }
    initialize39(&f, -8);
    KiCpuAiVmActor swap = f.actors[0];
    f.actors[0] = f.actors[1];
    f.actors[1] = swap;
    f.vm.self_slot = 1;
    queue39_case(&f); /*Borrowed pointers correspond to caller's original slot.*/
    initialize39(&f, -8);
    f.field_92 = 0xffff;
    queue39_case(&f); /*LHU not signedLH.*/
    initialize39(&f, -8);
    f.actors[0].character = 11;
    f.memory_addresses[1] = 0x880105b1u;
    f.memory_values[1] = 136;
    f.memory_addresses[2] = 0x880105b0u;
    f.memory_values[2] = 9;
    f.vm.globals.distance = (136 - 30 - 1) * 256;
    e = snapshot(&f);
    e.actors[0].queued_action = 9;
    e.actors[0].received_metadata = 150;
    e.record.bytes[5] = 0;
    check(&f, &e, KI_CPU_AI_TIMED_RETURN_QUEUED, 0x8800f3ecu, 0,
          0); /*Instruction alias, source-only.*/
}

static bool read_object(void *opaque, unsigned index, uint8_t offset, unsigned width,
                        uint32_t *value) {
    Fixture *f = opaque;
    assert(index < 32 && (width == 1 || width == 4));
    assert(f->record.bytes[0x14] == f->counter_before); /*No counter store during scan.*/
    ++f->object_reads;
    if (0x8808bc00u + index * 256u + offset == f->failed_object_address) {
        return false;
    }
    *value = width == 1 ? f->object_raw[index][offset] : word(f->object_raw[index] + offset);
    return true;
}

static void bind_objects(Fixture *f, unsigned slot) {
    f->vm.self_slot = slot;
    f->objects = (KiCpuAiObjectsContext){.record = &f->record,
                                         .opponent_size = &f->context.opponent_size,
                                         .self_slot = slot,
                                         .read_field = read_object,
                                         .read_context = f};
    f->context.objects = &f->objects;
    f->counter_before = f->record.bytes[0x14];
}

static void object_boundaries(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        initialize(&f, 9);
        bind_objects(&f, slot);
        f.record.bytes[0x0e] = 3;
        f.context.opponent_size = 1;
        f.vm.globals.distance = 4 * 256;
        f.record.bytes[0x14] = f.counter_before = 255;
        Expected e = snapshot(&f);
        e.record.bytes[0x14] = 0;
        expected_cached(&e);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
        assert(f.object_reads == 30); /*Fallback equality keeps cached controls.*/

        initialize(&f, 9);
        bind_objects(&f, slot);
        f.record.bytes[0x0e] = 0;
        f.context.opponent_size = 1;
        f.vm.globals.distance = -1;
        e = snapshot(&f);
        ++e.record.bytes[0x14];
        expected_cached(&e);
        check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0); /*SRA(-1,8)=-1, equality.*/

        initialize(&f, 9);
        bind_objects(&f, slot);
        f.record.bytes[0x0e] = 0;
        uint8_t actual_size = 5;
        f.objects.opponent_size = &actual_size;
        f.context.opponent_size = 0;
        f.vm.globals.distance = 4 * 256;
        e = snapshot(&f);
        ++e.record.bytes[0x14];
        e.record.bytes[5] = 0;
        check(&f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, 0x88082004u, 0);
        /*Object threshold uses actual borrowed owner, never legacy copied size.*/

        initialize(&f, 9);
        bind_objects(&f, slot);
        f.record.bytes[0x0e] = 0;
        f.context.opponent_size = 1;
        f.vm.globals.distance = 46341 * 256; /*Low32 square is negative signed.*/
        e = snapshot(&f);
        ++e.record.bytes[0x14];
        e.record.bytes[5] = 0;
        check(&f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, 0x88082004u, 0);

        for (unsigned distance = 3; distance <= 4; ++distance) {
            initialize(&f, 9);
            bind_objects(&f, slot);
            f.record.bytes[0x0e] = 3;
            f.context.opponent_size = 1;
            /*Tie in slots2 and31: raw nearest drives caller, marker is irrelevant.*/
            for (unsigned index = 2; index <= 31; index += 29) {
                f.object_raw[index][0] = 0x12;
                f.object_raw[index][0x54] = (uint8_t)(1u - slot);
                put_word(f.object_raw[index] + 4, distance * 256u);
            }
            e = snapshot(&f);
            e.record.bytes[0x14] = 0;
            if (distance == 3) {
                e.record.bytes[5] = 0;
                check(&f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, 0x88082004u, 0);
            } else {
                expected_cached(&e);
                check(&f, &e, KI_CPU_AI_TIMED_RETURN, 0x8800f3ecu, 0, 0);
            }
        }
        initialize(&f, 9);
        bind_objects(&f, slot);
        f.record.bytes[0x0e] = 0;
        f.context.opponent_size = 1;
        f.object_raw[2][0] = 0x12;
        f.object_raw[2][0x54] = (uint8_t)(1u - slot);
        f.object_raw[2][0x8a] = 0x0c;
        put_word(f.object_raw[2] + 4, 32768u * 256u);
        f.vm.globals.distance = 0;
        e = snapshot(&f);
        ++e.record.bytes[0x14];
        e.record.bytes[5] = 0;
        check(&f, &e, KI_CPU_AI_TIMED_INITIAL_CONTINUE, 0x8800f390u, 0x88082004u, 0);

        initialize(&f, 9);
        bind_objects(&f, slot);
        f.failed_object_address = 0x8808db00u;
        e = snapshot(&f);
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_READ && r.source_address == 0x8800fea0u);
        assert(r.read_address == f.failed_object_address && f.object_reads == 30);
        assert(!memcmp(&f.record, &e.record, sizeof(f.record)) && !memcmp(f.output, e.output, 10));
        f.objects.opponent_size = NULL;
        f.object_reads = 0;
        r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT && r.source_address == 0x8800fe70u);
        assert(r.read_address == 0x88088518u && !f.object_reads && !f.draw_index);
    }
    initialize(&f, 9);
    Expected e = snapshot(&f);
    KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
    assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_CONTEXT && r.source_address == 0x8800fe0cu);
    assert(!memcmp(&f.record, &e.record, sizeof(f.record)) && !memcmp(f.output, e.output, 10));
}

static void unsupported_handlers(void) {
    const uint8_t opcodes[] = {0, 40, 255};
    const uint32_t targets[] = {0x8800f7c0u, 0, 0};
    Fixture f;
    for (unsigned i = 0; i < sizeof(opcodes); ++i) {
        initialize(&f, opcodes[i]);
        Expected e = snapshot(&f);
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == KI_CPU_AI_TIMED_UNSUPPORTED_OPCODE && r.handler_address == targets[i]);
        assert(r.source_address == (targets[i] ? targets[i] : 0x8800f3dcu));
        assert(!memcmp(&f.record, &e.record, sizeof(e.record)) && !memcmp(f.output, e.output, 10));
        assert(!memcmp(f.actors, e.actors, sizeof(e.actors)) && !f.draw_index);
    }
}

static unsigned nibble(char c) {
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (unsigned)(c - 'a' + 10);
    }
    if (c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A' + 10);
    }
    assert(0 && "invalid fixture hex");
    return 0;
}

static void hex_bytes(const char *text, uint8_t *bytes, size_t size) {
    assert(strlen(text) == size * 2);
    for (size_t i = 0; i < size; ++i) {
        bytes[i] = (uint8_t)((nibble(text[i * 2]) << 4) | nibble(text[i * 2 + 1]));
    }
}

static KiCpuAiVmActor project(const uint8_t *raw) {
    return (KiCpuAiVmActor){.screen_x = word(raw + 0x68),
                            .motion_axis_x = word(raw + 0x74),
                            .motion_axis_z = word(raw + 0x78),
                            .velocity_y = signed_word(word(raw + 0x10)),
                            .height = signed_word(word(raw + 0x98)),
                            .life = half(raw + 0x54),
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

static void original_fixture(const char *path) {
    Fixture f;
    initialize(&f, 0);
    uint8_t self_before[256] = {0}, self_after[256] = {0}, opponent_before[256] = {0},
            opponent_after[256] = {0};
    Expected e = {0};
    uint32_t source = 0, local_pc = 0, category = 0;
    KiCpuAiTimedEvent event = KI_CPU_AI_TIMED_RETURN;
    unsigned seen = 0;
    FILE *file = fopen(path, "r");
    assert(file);
    char line[1600], key[40], value[1500], extra[1500];
    while (fgets(line, sizeof(line), file)) {
        if (line[0] == '#' || line[0] == '\n') {
            continue;
        }
        int fields = sscanf(line, "%39s %1499s %1499s", key, value, extra);
        assert(fields >= 2);
        uint32_t numeric = 0;
        if (!strcmp(key, "event")) {
            if (!strcmp(value, "RETURN")) {
                event = KI_CPU_AI_TIMED_RETURN;
            } else if (!strcmp(value, "WAIT")) {
                event = KI_CPU_AI_TIMED_RETURN_WAIT;
            } else if (!strcmp(value, "QUEUED")) {
                event = KI_CPU_AI_TIMED_RETURN_QUEUED;
            } else if (!strcmp(value, "INITIAL_LOCAL_CONTINUE")) {
                event = KI_CPU_AI_TIMED_INITIAL_LOCAL_CONTINUE;
            } else if (!strcmp(value, "INITIAL_CONTINUE")) {
                event = KI_CPU_AI_TIMED_INITIAL_CONTINUE;
            } else {
                assert(!strcmp(value, "RESELECT"));
                event = KI_CPU_AI_TIMED_RESELECT;
            }
            seen |= 1u;
        } else if (!strcmp(key, "record_before")) {
            hex_bytes(value, f.record.bytes, 32);
            seen |= 2u;
        } else if (!strcmp(key, "record_after")) {
            hex_bytes(value, e.record.bytes, 32);
            seen |= 4u;
        } else if (!strcmp(key, "output_before")) {
            hex_bytes(value, f.output, 10);
            seen |= 8u;
        } else if (!strcmp(key, "output_after")) {
            hex_bytes(value, e.output, 10);
            seen |= 16u;
        } else if (!strcmp(key, "self_before")) {
            hex_bytes(value, self_before, 256);
            seen |= 32u;
        } else if (!strcmp(key, "self_after")) {
            hex_bytes(value, self_after, 256);
            seen |= 64u;
        } else if (!strcmp(key, "opponent_before")) {
            hex_bytes(value, opponent_before, 256);
            seen |= 128u;
        } else if (!strcmp(key, "opponent_after")) {
            hex_bytes(value, opponent_after, 256);
            seen |= 256u;
        } else {
            assert(sscanf(value, "%" SCNx32, &numeric) == 1);
            if (!strcmp(key, "self_slot")) {
                assert(numeric < 2);
                f.vm.self_slot = numeric;
                seen |= 512u;
            } else if (!strcmp(key, "size")) {
                assert(numeric < 256);
                f.context.opponent_size = (uint8_t)numeric;
                seen |= 1024u;
            } else if (!strcmp(key, "level")) {
                assert(numeric < 256);
                f.context.effective_level = (uint8_t)numeric;
                seen |= 2048u;
            } else if (!strcmp(key, "distance")) {
                f.vm.globals.distance = signed_word(numeric);
                seen |= 4096u;
            } else if (!strcmp(key, "latch_before")) {
                assert(numeric < 256);
                f.latch = (uint8_t)numeric;
                seen |= 8192u;
            } else if (!strcmp(key, "latch_after")) {
                assert(numeric < 256);
                e.latch = (uint8_t)numeric;
                seen |= 16384u;
            } else if (!strcmp(key, "source")) {
                source = numeric;
                seen |= 32768u;
            } else if (!strcmp(key, "local_pc")) {
                local_pc = numeric;
                seen |= 65536u;
            } else if (!strcmp(key, "category")) {
                category = numeric;
                seen |= 131072u;
            } else if (!strcmp(key, "draw")) {
                assert(f.draw_count < 8);
                f.draws[f.draw_count++] = numeric;
            } else if (!strcmp(key, "memory")) {
                assert(fields == 3 && !(strlen(extra) & 1u));
                for (size_t i = 0; i < strlen(extra) / 2; ++i) {
                    memory_byte(&f, numeric + (uint32_t)i,
                                (uint8_t)((nibble(extra[i * 2]) << 4) | nibble(extra[i * 2 + 1])));
                }
            } else {
                assert(0 && "unknown fixture key");
            }
        }
    }
    assert(!ferror(file));
    fclose(file);
    assert(seen == 262143u);
    f.actors[f.vm.self_slot] = project(self_before);
    f.actors[1u - f.vm.self_slot] = project(opponent_before);
    e.actors[f.vm.self_slot] = project(self_after);
    e.actors[1u - f.vm.self_slot] = project(opponent_after);
    f.field_60 = word(self_before + 0x60);
    e.field_60 = word(self_after + 0x60);
    f.hint = (KiCpuAiHint){self_before[0xd6], self_before[0xd7], self_before[0xd8]};
    f.field_28 = half(opponent_before + 0x28);
    e.hint = f.hint;
    e.field_28 = f.field_28;
    f.ticks = self_before[0x5f];
    f.field_de = self_before[0xde];
    f.field_91 = opponent_before[0x91];
    f.field_92 = half(opponent_before + 0x92);
    e.ticks = f.ticks;
    e.field_de = f.field_de;
    e.field_91 = f.field_91;
    e.field_92 = f.field_92;
    check(&f, &e, event, source, local_pc, category);
    put_word(self_before + 0x60, f.field_60);
    self_before[0xbf] = f.actors[f.vm.self_slot].queued_action;
    self_before[0x47] = f.actors[f.vm.self_slot].received_metadata;
    assert(!memcmp(self_before, self_after, 256));
    assert(!memcmp(opponent_before, opponent_after, 256));
    printf("Original timed fixture: exact record32/output10/actor256x2/latch/event, %u draws\n",
           f.draw_count);
}

/* Reuse the accepted direct adapter format, but invoke production TIMED routing.
 * Original captures project the direct leaf; these are routing regressions,
 * not newly observed timed6/12 retry boundaries. */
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

static void publish_actor(uint8_t *raw, const KiCpuAiVmActor *actor) {
    raw[0xbf] = actor->queued_action;
    raw[0x47] = actor->received_metadata;
    raw[0x24] = actor->facing;
    put_word(raw + 0x74, actor->motion_axis_x);
    put_word(raw + 0x78, actor->motion_axis_z);
}

static void direct_references(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    token(file, "CPU_AI_DIRECT_FIXTURES_V1");
    unsigned count = read_hex(file);
    for (unsigned c = 0; c < count; ++c) {
        Fixture f;
        initialize(&f, 6);
        uint8_t raw[2][256], expected[2][256], expected_record[32], output[10];
        memcpy(output, f.output, 10);
        token(file, "CASE");
        uint32_t label = read_hex(file);
        f.vm.self_slot = read_hex(file);
        assert(f.vm.self_slot < 2);
        uint32_t status = read_hex(file);
        assert(status <= KI_CPU_AI_VM_QUEUED);
        token(file, "PRE_ACTORS");
        raw_words(file, raw[0], 64);
        raw_words(file, raw[1], 64);
        f.actors[0] = project(raw[0]);
        f.actors[1] = project(raw[1]);
        token(file, "PRE_RECORD");
        raw_words(file, f.record.bytes, 8);
        token(file, "GLOBALS");
        uint32_t globals[7];
        for (unsigned i = 0; i < 7; ++i) {
            globals[i] = read_hex(file);
        }
        assert(globals[0] < 256 && globals[1] < 256 && globals[2] < 65536 && globals[3] < 65536);
        f.vm.globals = (KiCpuAiVmGlobals){.danger_lock = (uint8_t)globals[0],
                                          .result_ticks = (uint8_t)globals[1],
                                          .ultra_mode = (uint16_t)globals[2],
                                          .finishing_type = (uint16_t)globals[3],
                                          .distance = signed_word(globals[4]),
                                          .world_axis_x = globals[5],
                                          .world_axis_z = globals[6]};
        token(file, "MEMORY");
        unsigned bytes = read_hex(file);
        for (unsigned i = 0; i < bytes; ++i) {
            uint32_t address = read_hex(file), value = read_hex(file);
            assert(value < 256);
            memory_byte(&f, address, (uint8_t)value);
        }
        token(file, "DRAWS");
        f.draw_count = read_hex(file);
        assert(f.draw_count <= 8);
        for (unsigned i = 0; i < f.draw_count; ++i) {
            f.draws[i] = read_hex(file);
        }
        token(file, "POST_ACTORS");
        raw_words(file, expected[0], 64);
        raw_words(file, expected[1], 64);
        token(file, "POST_RECORD");
        raw_words(file, expected_record, 8);
        token(file, "END");
        uint8_t opcode = f.record.bytes[4];
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&f.context);
        assert(r.event == (status == KI_CPU_AI_VM_WAIT ? KI_CPU_AI_TIMED_RETURN_WAIT
                                                       : KI_CPU_AI_TIMED_RETURN_QUEUED));
        assert(r.handler_address == handler(opcode) && !r.read_address && !r.local_pc &&
               !r.category);
        if (status == KI_CPU_AI_VM_QUEUED) {
            assert(r.source_address == 0x8800f3ecu);
        }
        for (unsigned i = 0; i < 2; ++i) {
            publish_actor(raw[i], &f.actors[i]);
            assert(!memcmp(raw[i], expected[i], 256));
        }
        assert(!memcmp(f.record.bytes, expected_record, 32) && !memcmp(f.output, output, 10));
        assert(f.draw_index == f.draw_count);
        printf("Direct-through-timed reference %" PRIu32
               ": actors512/record32/output/draws exact\n",
               label);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file));
    assert(!fclose(file));
}

int main(int argc, char **argv) {
    assert(argc <= 3);
    wait_and_tail_boundaries();
    timed4_boundaries();
    timed60_callbacks();
    timed1_boundaries();
    d5_boundaries();
    routing_and_spacing_boundaries();
    raw_wait_boundaries();
    direct_routing_boundaries();
    timed39_boundaries();
    object_boundaries();
    unsupported_handlers();
    if (argc == 2) {
        original_fixture(argv[1]);
    }
    if (argc == 3) {
        assert(!strcmp(argv[1], "--direct"));
        direct_references(argv[2]);
    }
    puts("Bounded timed-handler source-boundary checks passed");
    return 0;
}
