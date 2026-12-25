/* Original initial setup only: no timed continuation, selector or live bridge.
 * Optional argv[1] is the flat retained original-record/facing/D8 fixture. */
#include "core/ai/cpu_ai_controls.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const uint32_t CODE = 0x88082000u;
static const uint8_t permutation[] = {4, 1, 16, 32, 8,  2, 1,  8, 32, 32, 2, 16,
                                      4, 1, 8,  1,  32, 8, 16, 4, 2,  1,  2, 4};

typedef struct {
    KiCpuAiVmRecord record, before_draw;
    KiCpuAiVmActor actor;
    KiCpuAiControlsContext context;
    uint32_t addresses[64], reads[64], draws[4];
    uint8_t values[64];
    unsigned bytes, read_count, draw_count, draw_index;
    bool check_draw, check_35, fail_read;
    uint32_t fail_address;
} Fixture;

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void store_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

static void memory_byte(Fixture *fixture, uint32_t address, uint8_t value) {
    for (unsigned i = 0; i < fixture->bytes; ++i) {
        if (fixture->addresses[i] == address) {
            fixture->values[i] = value;
            return;
        }
    }
    assert(fixture->bytes < sizeof(fixture->addresses) / sizeof(fixture->addresses[0]));
    fixture->addresses[fixture->bytes] = address;
    fixture->values[fixture->bytes++] = value;
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *fixture = opaque;
    assert(fixture->read_count < sizeof(fixture->reads) / sizeof(fixture->reads[0]));
    fixture->reads[fixture->read_count++] = address;
    if (fixture->check_35 && address == CODE + 3u) {
        assert(fixture->record.bytes[0x16] == 17);
        assert(fixture->record.bytes[0x17] == 0xb7);
        assert(word(fixture->record.bytes) == CODE && fixture->record.bytes[5] == 99);
    }
    if (fixture->fail_read && fixture->fail_address == address) {
        return false;
    }
    for (unsigned i = 0; i < fixture->bytes; ++i) {
        if (fixture->addresses[i] == address) {
            *value = fixture->values[i];
            return true;
        }
    }
    return false;
}

static uint32_t random_word(void *opaque) {
    Fixture *fixture = opaque;
    if (fixture->check_draw) {
        assert(!memcmp(&fixture->record, &fixture->before_draw, sizeof(fixture->record)));
        assert(fixture->actor.cooldown == 0x44);
    }
    assert(fixture->draw_index < fixture->draw_count);
    return fixture->draws[fixture->draw_index++];
}

static void initialize(Fixture *fixture, uint8_t opcode, uint8_t direction, uint8_t duration,
                       uint8_t last) {
    memset(fixture, 0, sizeof(*fixture));
    for (unsigned i = 0; i < sizeof(fixture->record.bytes); ++i) {
        fixture->record.bytes[i] = (uint8_t)(0xa0u + i);
    }
    store_word(fixture->record.bytes, CODE);
    fixture->record.bytes[4] = opcode;
    fixture->record.bytes[5] = 99;
    fixture->actor = (KiCpuAiVmActor){.facing = 254,
                                      .cooldown = 0x44,
                                      .height = 0,
                                      .hits = 0,
                                      .queued_action = 77,
                                      .motion_axis_x = 0x12345678};
    fixture->context = (KiCpuAiControlsContext){.record = &fixture->record,
                                                .self = &fixture->actor,
                                                .read_byte = read_byte,
                                                .read_context = fixture,
                                                .random = random_word,
                                                .random_context = fixture};
    memory_byte(fixture, CODE, opcode);
    memory_byte(fixture, CODE + 1u, direction);
    memory_byte(fixture, CODE + 2u, duration);
    memory_byte(fixture, CODE + 3u, last);
    for (unsigned i = 0; i < sizeof(permutation); ++i) {
        memory_byte(fixture, 0x8800f914u + i, permutation[i]);
    }
}

static void ready(Fixture *fixture, uint32_t controls, uint8_t timer, unsigned advance, bool clear,
                  bool write_e, uint8_t last, bool write_d8) {
    KiCpuAiVmRecord expected = fixture->record;
    KiCpuAiVmActor expected_actor = fixture->actor;
    store_word(expected.bytes, word(expected.bytes) + advance);
    store_word(expected.bytes + 8, controls);
    expected.bytes[5] = timer;
    if (clear) {
        store_word(expected.bytes + 0x14, 0);
    }
    if (write_e) {
        expected.bytes[0xe] = last;
    }
    if (fixture->record.bytes[4] == 35) {
        expected.bytes[0x16] = last;
    }
    if (write_d8) {
        expected_actor.cooldown = last;
    }
    KiCpuAiControlsResult result = ki_cpu_ai_controls_setup(&fixture->context);
    assert(result.status == KI_CPU_AI_CONTROLS_READY && result.source_address == 0x8800f3c8u);
    assert(!result.read_address);
    assert(!memcmp(&fixture->record, &expected, sizeof(expected)));
    assert(!memcmp(&fixture->actor, &expected_actor, sizeof(expected_actor)));
    assert(fixture->draw_index == fixture->draw_count);
}

static void setup_modes(void) {
    const uint8_t opcodes[] = {1, 4, 5, 8, 9, 10, 11, 15, 26, 35, 36, 37, 38, 39};
    Fixture fixture;
    for (unsigned i = 0; i < sizeof(opcodes); ++i) {
        uint8_t opcode = opcodes[i];
        initialize(&fixture, opcode, 1, 17, 20);
        bool wait = opcode == 5 || opcode == 36;
        bool special = opcode == 35;
        bool mode0 = opcode == 1 || opcode == 4 || opcode == 39;
        bool mode2 = opcode == 11 || opcode == 15;
        fixture.check_35 = special;
        if (mode0 || opcode == 26) {
            fixture.draw_count = 1;
            fixture.draws[0] = opcode == 26 ? 16 : 2;
            fixture.check_draw = true;
            fixture.before_draw = fixture.record;
            if (mode0) {
                fixture.before_draw.bytes[0xe] = 20;
            }
        }
        ready(&fixture, wait || special ? 0 : (mode0 ? 0x00100100 : 0x100),
              wait || special ? 1 : (opcode == 26 ? 18 : 17), wait ? 2 : 4, !special,
              !wait && !special, 20, mode2);
        if (wait) {
            assert(fixture.read_count == 1 && fixture.reads[0] == CODE + 1u);
        } else if (special) {
            assert(fixture.read_count == 3 && fixture.reads[0] == CODE + 2u);
            assert(fixture.reads[1] == CODE + 1u && fixture.reads[2] == CODE + 3u);
        } else {
            assert(fixture.reads[0] == CODE + 1u && fixture.reads[1] == CODE + 3u);
            assert(fixture.reads[2] == CODE + 2u);
        }
    }
}

static void direction_and_random_boundaries(void) {
    Fixture fixture;
    const uint32_t positive[] = {0, 0x200, 0x100, 0x100};
    const uint32_t negative[] = {0, 0x100, 0x200, 0x200};
    for (unsigned facing = 0; facing < 2; ++facing) {
        for (unsigned direction = 0; direction < 4; ++direction) {
            initialize(&fixture, 8, (uint8_t)(direction | 12u), 0, 255);
            fixture.actor.facing = facing ? 128 : 127;
            uint32_t controls = (facing ? negative[direction] : positive[direction]) | 0xc0u;
            ready(&fixture, controls, 0, 4, true, true, 255, false);
        }
    }
    initialize(&fixture, 1, 0xf0, 255, 0);
    ready(&fixture, 0, 255, 4, true, true, 0, false); /* No orphan random duration. */
    initialize(&fixture, 1, 0, 17, 255);
    fixture.draw_count = 1;
    fixture.draws[0] = 0xfffffff0u;
    ready(&fixture, 0x00010001, 17, 4, true, true, 255, false); /* FF still draws. */
    assert(fixture.reads[3] == 0x8800f914u && fixture.reads[4] == 0x8800f915u);
    initialize(&fixture, 4, 0, 17, 20);
    fixture.draw_count = 1;
    fixture.draws[0] = 1;
    ready(&fixture, 0x00100000, 17, 4, true, true, 20, false); /* Forward scan, not lowest bit. */
    initialize(&fixture, 39, 0, 17, 2);
    fixture.draw_count = 1;
    fixture.draws[0] = 0xffffffffu;
    ready(&fixture, 0x00020000, 17, 4, true, true, 2, false);
    assert(fixture.reads[3] == 0x8800f923u && fixture.reads[8] == 0x8800f928u);
    const uint32_t draws[] = {0, 254, 255, 0xffffff00u};
    const uint8_t timers[] = {2, 0, 1, 2};
    for (unsigned i = 0; i < sizeof(draws) / sizeof(draws[0]); ++i) {
        initialize(&fixture, 26, 1, 255, 0x91);
        fixture.draw_count = 1;
        fixture.draws[0] = draws[i];
        ready(&fixture, 0x100, timers[i], 4, true, true, 0x91, false);
    }
    initialize(&fixture, 36, 0, 0, 0);
    ready(&fixture, 0, 0, 2, true, false, 0, false); /* Setup does not decrement zero. */
    initialize(&fixture, 8, 0, 0, 0);
    store_word(fixture.record.bytes, 0xfffffffeu);
    memory_byte(&fixture, 0xffffffffu, 0);
    memory_byte(&fixture, 0, 255);
    memory_byte(&fixture, 1, 0);
    ready(&fixture, 0, 255, 4, true, true, 0, false);
    assert(word(fixture.record.bytes) == 2);
}

static void unsupported_and_order(void) {
    Fixture fixture;
    initialize(&fixture, 6, 1, 17, 20);
    KiCpuAiVmRecord before = fixture.record;
    assert(ki_cpu_ai_controls_setup(&fixture.context).status ==
           KI_CPU_AI_CONTROLS_UNSUPPORTED_OPCODE);
    assert(!fixture.read_count && !memcmp(&fixture.record, &before, sizeof(before)));
    const unsigned offsets[] = {1, 3, 2};
    for (unsigned i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        initialize(&fixture, 1, 1, 17, 20);
        fixture.fail_read = true;
        fixture.fail_address = CODE + offsets[i];
        before = fixture.record;
        KiCpuAiControlsResult result = ki_cpu_ai_controls_setup(&fixture.context);
        assert(result.status == KI_CPU_AI_CONTROLS_UNSUPPORTED_READ);
        assert(result.read_address == CODE + offsets[i]);
        assert(!memcmp(&fixture.record, &before, sizeof(before)) && !fixture.draw_index);
    }
    for (unsigned i = 0; i < 2; ++i) {
        initialize(&fixture, 35, 1, 17, 20);
        fixture.fail_read = true;
        fixture.fail_address = CODE + (i ? 3u : 1u);
        before = fixture.record;
        if (i) {
            before.bytes[0x16] = 17;
        }
        assert(ki_cpu_ai_controls_setup(&fixture.context).status ==
               KI_CPU_AI_CONTROLS_UNSUPPORTED_READ);
        assert(!memcmp(&fixture.record, &before, sizeof(before)));
    }
    for (unsigned mode3 = 0; mode3 < 2; ++mode3) {
        initialize(&fixture, mode3 ? 26 : 1, 1, 17, 20);
        fixture.context.random = NULL;
        before = fixture.record;
        if (!mode3) {
            before.bytes[0xe] = 20;
        }
        assert(ki_cpu_ai_controls_setup(&fixture.context).status ==
               KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM);
        assert(!memcmp(&fixture.record, &before, sizeof(before)));
    }
    initialize(&fixture, 1, 1, 17, 20);
    fixture.draw_count = 1;
    fixture.fail_read = true;
    fixture.fail_address = 0x8800f914u;
    before = fixture.record;
    before.bytes[0xe] = 20;
    KiCpuAiControlsResult result = ki_cpu_ai_controls_setup(&fixture.context);
    assert(result.status == KI_CPU_AI_CONTROLS_UNSUPPORTED_READ &&
           result.read_address == 0x8800f914u);
    assert(fixture.draw_index == 1 && !memcmp(&fixture.record, &before, sizeof(before)));
    initialize(&fixture, 1, 0, 17, 0x80);
    fixture.draw_count = 1;
    before = fixture.record;
    before.bytes[0xe] = 0x80;
    result = ki_cpu_ai_controls_setup(&fixture.context);
    assert(result.status == KI_CPU_AI_CONTROLS_UNSUPPORTED_READ &&
           result.read_address == 0x8800f92cu);
    assert(!memcmp(&fixture.record, &before, sizeof(before)) && fixture.draw_index == 1);
    /* Source has no hardcoded24-byte scan cap. This supplied byte is a boundary
     * test of continued reading, not a claim of a feasible strategy mask80. */
    initialize(&fixture, 1, 0, 17, 0x80);
    fixture.draw_count = 1;
    memory_byte(&fixture, 0x8800f92cu, 0x98);
    ready(&fixture, 0x00800000, 17, 4, true, true, 0x80, false);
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

static void record_words(FILE *file, KiCpuAiVmRecord *record) {
    for (unsigned i = 0; i < 8; ++i) {
        store_word(record->bytes + 4u * i, read_hex(file));
    }
}

static void recorded_reference(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    token(file, "CPU_AI_CONTROLS_FIXTURES_V1");
    unsigned cases = read_hex(file);
    for (unsigned c = 0; c < cases; ++c) {
        Fixture fixture;
        initialize(&fixture, 1, 0, 0, 0);
        fixture.bytes = 0;
        token(file, "CASE");
        char label[80];
        assert(fscanf(file, "%79s", label) == 1);
        token(file, "PRE_RECORD");
        record_words(file, &fixture.record);
        token(file, "ACTOR");
        uint32_t values[4];
        for (unsigned i = 0; i < 4; ++i) {
            values[i] = read_hex(file);
            assert(values[i] <= UINT8_MAX);
        }
        fixture.actor.facing = (uint8_t)values[0];
        fixture.actor.cooldown = (uint8_t)values[1];
        KiCpuAiVmActor expected_actor = fixture.actor;
        expected_actor.facing = (uint8_t)values[2];
        expected_actor.cooldown = (uint8_t)values[3];
        token(file, "MEMORY");
        unsigned bytes = read_hex(file);
        for (unsigned i = 0; i < bytes; ++i) {
            uint32_t address = read_hex(file), value = read_hex(file);
            assert(value <= UINT8_MAX);
            memory_byte(&fixture, address, (uint8_t)value);
        }
        token(file, "DRAWS");
        fixture.draw_count = read_hex(file);
        assert(fixture.draw_count <= sizeof(fixture.draws) / sizeof(fixture.draws[0]));
        for (unsigned i = 0; i < fixture.draw_count; ++i) {
            fixture.draws[i] = read_hex(file);
        }
        token(file, "POST_RECORD");
        KiCpuAiVmRecord expected;
        record_words(file, &expected);
        token(file, "END");
        KiCpuAiControlsResult result = ki_cpu_ai_controls_setup(&fixture.context);
        assert(result.status == KI_CPU_AI_CONTROLS_READY && result.source_address == 0x8800f3c8u);
        assert(!memcmp(&fixture.record, &expected, sizeof(expected)));
        assert(!memcmp(&fixture.actor, &expected_actor, sizeof(expected_actor)));
        assert(fixture.draw_index == fixture.draw_count);
        printf("CPU_AI_CONTROLS_REFERENCE case=%s record32_facing_D8_exact draws=%u passed\n",
               label, fixture.draw_index);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file));
    assert(fclose(file) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2);
    setup_modes();
    direction_and_random_boundaries();
    unsupported_and_order();
    if (argc == 2) {
        recorded_reference(argv[1]);
    }
    puts("CPU_AI_CONTROLS_RESULT source_boundaries=passed timed_execution=not_implemented "
         "live_bridge=not_implemented");
    return 0;
}
