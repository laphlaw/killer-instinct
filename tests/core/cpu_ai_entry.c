/* Bounded entry checks; optional pre.bin post.bin slot read retained original
 * RAM fixtures only in this test. No production RAM loader or live AI bridge. */
#include "core/ai/cpu_ai_entry.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { AGE = 0x66e, POINTER = 0x668, WINDOW = 0x66c };

typedef struct {
    KiCpuAiState state;
    uint8_t output[14], cursors[2], danger, latch;
    KiCpuAiVmActor actors[2];
    KiCpuAiEntryGlobals globals;
    KiCpuAiEntryContext context;
} Fixture;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (i * 8u));
    }
}

static void initialize(Fixture *f, unsigned slot) {
    memset(f, 0, sizeof(*f));
    unsigned char *raw = (unsigned char *)&f->state;
    for (unsigned i = 0; i < sizeof(f->state); ++i) {
        raw[i] = (uint8_t)(i * 29u + 7u);
    }
    put_word(f->state.selector.bytes + POINTER, 0);
    f->state.reserved[8] = 0;
    f->state.selector.bytes[AGE] = f->state.selector.bytes[AGE + 1] = 0;
    for (unsigned i = 0; i < sizeof(f->output); ++i) {
        f->output[i] = (uint8_t)(i + 0x80u);
    }
    f->cursors[0] = 0;
    f->cursors[1] = 127;
    f->danger = 0x77;
    f->latch = 0x99;
    f->actors[0] = (KiCpuAiVmActor){.flags = 0xa5, .danger = 9, .life = 0x7800};
    f->actors[1] = (KiCpuAiVmActor){.flags = 0x4a, .danger = 17, .life = 0x7800};
    f->globals = (KiCpuAiEntryGlobals){.global_danger = &f->danger, .selection_latch = &f->latch};
    f->context = (KiCpuAiEntryContext){
        .state = &f->state,
        .output = f->output,
        .actors = f->actors,
        .globals = &f->globals,
        .self_slot = slot,
        .history = {{.source = 2, .kind = 0x85, .ticks = 3, .history_cursor = &f->cursors[0]},
                    {.source = 1, .kind = 0x0a, .ticks = 1, .history_cursor = &f->cursors[1]}}};
}

static void expected_output(uint8_t output[14], unsigned slot) {
    memset(output + slot * 4u, 0, 4);
    output[slot * 4u + 8u] = output[slot * 4u + 9u] = 0;
}

static void ready(Fixture *f, uint8_t sample) {
    KiCpuAiState expected = f->state;
    KiCpuAiVmActor actors[2];
    memcpy(actors, f->actors, sizeof(actors));
    uint8_t output[14];
    memcpy(output, f->output, sizeof(output));
    unsigned self = f->context.self_slot, opponent = 1u - self;
    uint8_t cursor = (uint8_t)(((unsigned)f->cursors[self] + 1u) & 127u);
    uint8_t other_cursor = f->cursors[opponent];
    unsigned age =
        (unsigned)expected.selector.bytes[AGE] | ((unsigned)expected.selector.bytes[AGE + 1] << 8);
    assert(!(word(expected.selector.bytes + POINTER)) && ((age + 1u) & 63u));
    ++age;
    expected.selector.bytes[AGE] = (uint8_t)age;
    expected.selector.bytes[AGE + 1] = (uint8_t)(age >> 8);
    uint8_t *record = expected.records[self].bytes;
    put_word(record + 0x10, (word(record + 0x10) << 8) + f->actors[self].flags);
    unsigned plane = 0x40u + self * 128u;
    unsigned char *raw = (unsigned char *)&expected;
    raw[plane + cursor] = sample;
    expected.selector.bytes[0x0c] = raw[plane + cursor - 8u];
    raw[plane + cursor + 0x100u] =
        (uint8_t)((f->actors[self].flags & 0xf0u) | (f->actors[opponent].flags & 0x0fu));
    expected_output(output, self);
    uint8_t danger =
        (uint8_t)(f->actors[opponent].second_bar && f->actors[opponent].life < 0x2000u);
    KiCpuAiEntryResult r = ki_cpu_ai_entry_begin(&f->context);
    assert(r.status == KI_CPU_AI_ENTRY_READY && r.source_address == 0x8800edfcu && !r.read_address);
    assert(!memcmp(&f->state, &expected, sizeof(expected)));
    assert(!memcmp(f->output, output, sizeof(output)) &&
           !memcmp(f->actors, actors, sizeof(actors)));
    assert(f->cursors[self] == cursor && f->cursors[opponent] == other_cursor && !f->latch &&
           f->danger == danger);
}

static void layout_and_history(void) {
    Fixture f;
    const uint8_t starts[] = {127, 0, 6, 7, 126, 255};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < sizeof(starts); ++i) {
            initialize(&f, slot);
            f.cursors[slot] = starts[i];
            ready(&f, slot ? 0x1a : 0x95); /* No extra low-nibble mask. */
        }
        for (unsigned gate = 0; gate < 3; ++gate) {
            initialize(&f, slot);
            if (gate == 0) {
                f.context.history[slot].source = 0;
            }
            if (gate == 1) {
                f.context.history[slot].ticks = 0;
            }
            if (gate == 2) {
                f.context.history[slot].source_air = 255;
            }
            ready(&f, 0);
        }
    }
    initialize(&f, 0);
    put_word(f.state.records[0].bytes + 0x10, 0xffffffffu);
    ready(&f, 0x95);
    assert(word(f.state.records[0].bytes + 0x10) == 0xffffffa5u);
    /* Two slot calls share age, delayed sample and overlapping output bytes. */
    initialize(&f, 0);
    ready(&f, 0x95);
    assert(f.output[4] == 0x84 && f.output[8] == 0);
    f.context.self_slot = 1;
    ready(&f, 0x1a);
    assert(f.state.selector.bytes[AGE] == 2 && f.output[4] == 0 && f.output[10] == 0x8a);
    /* Compile-time layout assertions plus these alias writes prove one owner. */
    unsigned char *raw = (unsigned char *)&f.state;
    raw[0x25c] = 0x73;
    assert(f.state.selector.bytes[0x0c] == 0x73);
    raw[0x38] = 0xe1;
    assert(f.state.records[1].bytes[0x18] == 0xe1);
    f.state.hints.chance[0] = 123;
    assert(raw[0x8c0] == 123);
}

static void eligibility_and_danger(void) {
    Fixture f;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned guard = 0; guard < 3; ++guard) {
            initialize(&f, slot);
            KiCpuAiState before = f.state;
            uint8_t output[14];
            memcpy(output, f.output, sizeof(output));
            expected_output(output, slot);
            f.actors[1u - slot].second_bar = 1;
            f.actors[1u - slot].life = 0x1fff;
            if (guard == 0) {
                f.globals.round_ticks = 33;
            }
            if (guard == 1) {
                f.globals.result_owner = 255;
            }
            if (guard == 2) {
                f.state.reserved[8] = 1;
            }
            before = f.state;
            f.context.history[slot].history_cursor = NULL; /* Rejected path does not need it. */
            uint8_t cursors[2];
            memcpy(cursors, f.cursors, 2);
            KiCpuAiEntryResult r = ki_cpu_ai_entry_begin(&f.context);
            assert(r.status == KI_CPU_AI_ENTRY_RETURN && r.source_address == 0x8800eb98u &&
                   !r.read_address);
            assert(!memcmp(&before, &f.state, sizeof(before)) && !memcmp(output, f.output, 14));
            assert(!memcmp(cursors, f.cursors, 2) && !f.latch && f.danger == 1);
        }
    }
    initialize(&f, 1);
    f.globals.round_ticks = 32;
    ready(&f, 0x1a);
    initialize(&f, 0);
    f.state.reserved[9] = 255;
    ready(&f, 0x95); /* High byte9f11 must not trigger source LBU9f10. */
    const uint16_t life[] = {0, 0x1fff, 0x2000, 0xffff};
    for (unsigned i = 0; i < sizeof(life) / sizeof(life[0]); ++i) {
        for (unsigned second = 0; second < 2; ++second) {
            initialize(&f, 0);
            f.actors[1].life = life[i];
            f.actors[1].second_bar = (uint8_t)second;
            ready(&f, 0x95);
        }
    }
    for (unsigned flags = 0; flags < 4; ++flags) {
        initialize(&f, 1);
        f.actors[0].life = 1;
        f.actors[0].second_bar = 255;
        f.globals.cpu_p1 = (uint8_t)(flags & 1u);
        f.globals.cpu_p2 = (uint8_t)(flags & 2u);
        ready(&f, 0x1a);
        assert(f.danger == 1); /* No entry CPU-flag gate. */
        f.globals.round_ticks = 33;
        KiCpuAiCycles cycles = {0};
        ki_cpu_ai_cycles_begin(&cycles, 0x8800ebacu);
        assert(ki_cpu_ai_entry_begin_with_cycles(&f.context, &cycles).status ==
               KI_CPU_AI_ENTRY_RETURN);
        ki_cpu_ai_cycles_finish(&cycles, 0x8800eb98u);
        assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
        assert(cycles.elapsed_cycles == (flags & 1u ? 46u : 42u));
    }
}

static void maintenance_and_failure(void) {
    Fixture f;
    initialize(&f, 0);
    memset(&f.state, 0, sizeof(f.state));
    f.state.selector.bytes[AGE] = 63;
    f.state.selector.bytes[0x20] = 9;
    f.state.selector.bytes[0x21] = 0x10;
    f.state.selector.bytes[0x22] = 250;
    f.state.selector.bytes[0x23] = 0x1c;
    put_word(f.state.selector.bytes + POINTER, 0x88089f38u);
    f.state.selector.bytes[WINDOW] = 1;
    f.actors[0].flags = 0x20;
    f.actors[1].flags = 0x20;
    KiCpuAiEntryResult r = ki_cpu_ai_entry_begin(&f.context);
    assert(r.status == KI_CPU_AI_ENTRY_READY && f.state.selector.bytes[AGE] == 64);
    assert(f.state.selector.bytes[0x20] == 8); /* Age9→8, then+8-8. */
    assert(f.state.selector.bytes[0x23] == 0x1b && !word(f.state.selector.bytes + POINTER));
    assert(!f.state.selector.bytes[WINDOW] && f.state.records[0].bytes[0x10] == 0x20);
    initialize(&f, 1);
    f.state.selector.bytes[AGE] = 255;
    f.state.selector.bytes[AGE + 1] = 255;
    r = ki_cpu_ai_entry_begin(&f.context);
    assert(r.status == KI_CPU_AI_ENTRY_READY && !f.state.selector.bytes[AGE] &&
           !f.state.selector.bytes[AGE + 1]);
    /* Unsupported feedback pointer stops after clears/age/window, before history. */
    initialize(&f, 0);
    put_word(f.state.selector.bytes + POINTER, 0x88089f17u);
    f.state.selector.bytes[WINDOW] = 2;
    KiCpuAiState expected = f.state;
    expected.selector.bytes[AGE] = 1;
    expected.selector.bytes[WINDOW] = 1;
    uint8_t output[14];
    memcpy(output, f.output, 14);
    expected_output(output, 0);
    f.context.history[0].history_cursor = NULL;
    r = ki_cpu_ai_entry_begin(&f.context);
    assert(r.status == KI_CPU_AI_ENTRY_UNSUPPORTED_STATE && r.source_address == 0x8800ed30u &&
           r.read_address == 0x88089f17u);
    assert(!memcmp(&expected, &f.state, sizeof(expected)) && !memcmp(output, f.output, 14));
    assert(!f.latch && !f.danger && f.cursors[0] == 0);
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

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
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

static void original_fixture(const char *pre_path, const char *post_path, unsigned slot) {
    FILE *pre = fopen(pre_path, "rb"), *post = fopen(post_path, "rb");
    assert(pre && post);
    Fixture f;
    initialize(&f, slot);
    KiCpuAiState expected;
    uint8_t output[14], actors[2][256], expected_actors[2][256];
    ram_bytes(pre, 0x88089cc8u, &f.state, sizeof(f.state));
    ram_bytes(post, 0x88089cc8u, &expected, sizeof(expected));
    ram_bytes(pre, 0x88087280u, f.output, 14);
    ram_bytes(post, 0x88087280u, output, 14);
    ram_bytes(pre, 0x8808bc00u, actors, sizeof(actors));
    ram_bytes(post, 0x8808bc00u, expected_actors, sizeof(expected_actors));
    for (unsigned i = 0; i < 2; ++i) {
        f.actors[i] = project_actor(actors[i]);
        f.context.history[i] = (KiCpuAiEntryHistoryView){.source = actors[i][0x5c],
                                                         .kind = actors[i][0x5d],
                                                         .ticks = actors[i][0x5f],
                                                         .source_air = actors[i][0x27],
                                                         .history_cursor = &actors[i][0xd4]};
    }
    f.globals.round_ticks = ram_byte(pre, 0x88086228u);
    f.globals.result_owner = ram_byte(pre, 0x88088522u);
    f.globals.cpu_p1 = ram_byte(pre, 0x8808f5f3u);
    f.globals.cpu_p2 = ram_byte(pre, 0x8808f5f7u);
    f.danger = ram_byte(pre, 0x8808623cu);
    f.latch = ram_byte(pre, 0x88087b78u);
    uint8_t expected_danger = ram_byte(post, 0x8808623cu),
            expected_latch = ram_byte(post, 0x88087b78u);
    KiCpuAiVmActor projected[2];
    memcpy(projected, f.actors, sizeof(projected));
    KiCpuAiEntryResult r = ki_cpu_ai_entry_begin(&f.context);
    assert(r.status == KI_CPU_AI_ENTRY_READY && r.source_address == 0x8800edfcu);
    assert(!memcmp(&f.state, &expected, sizeof(expected)) && !memcmp(f.output, output, 14));
    assert(!memcmp(f.actors, projected, sizeof(projected)) &&
           !memcmp(actors, expected_actors, sizeof(actors)));
    assert(f.danger == expected_danger && f.latch == expected_latch);
    assert(!ferror(pre) && !ferror(post) && !fclose(pre) && !fclose(post));
    printf("CPU_AI_ENTRY_REFERENCE slot=%u state2368_output14_exact typed_actors_unchanged "
           "raw_D4_adapter_exact latch_danger_exact passed\n",
           slot);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 4);
    layout_and_history();
    eligibility_and_danger();
    maintenance_and_failure();
    if (argc == 4) {
        assert(strlen(argv[3]) == 1 && (argv[3][0] == '0' || argv[3][0] == '1'));
        original_fixture(argv[1], argv[2], (unsigned)(argv[3][0] - '0'));
    }
    puts("CPU_AI_ENTRY_RESULT source_boundaries=passed "
         "interrupt_vm_clock_live_bridge=not_implemented");
    return 0;
}
