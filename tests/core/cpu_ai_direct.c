/* Bounded original6/12 leaf tests. Optional argv[1] is the retained flat source
 * fixture adapter, not an autonomous match or complete VM/clock oracle. */
#include "core/ai/cpu_ai_vm.h"
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { MEMORY_CAPACITY = 128 };

static const uint32_t CODE = 0x88082000u;
static const uint32_t ROOT = 0x88034000u;
static const uint32_t LIST = 0x88034500u;

typedef struct {
    uint32_t address[MEMORY_CAPACITY];
    uint8_t value[MEMORY_CAPACITY];
    unsigned count, reads;
} Memory;

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiVmActor actors[2];
    KiCpuAiVmDirectContext context;
    Memory memory;
    uint32_t draws[8];
    unsigned draw_count, draw_index;
    bool check_draw_order;
    uint8_t expected_action, expected_opponent47, expected_timer;
} Fixture;

static uint32_t word(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static void put_word(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i] = (uint8_t)(value >> (i * 8));
    }
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static void memory_byte(Memory *memory, uint32_t address, uint8_t value) {
    for (unsigned i = 0; i < memory->count; ++i) {
        if (memory->address[i] == address) {
            memory->value[i] = value;
            return;
        }
    }
    assert(memory->count < MEMORY_CAPACITY);
    memory->address[memory->count] = address;
    memory->value[memory->count++] = value;
}

static void memory_word(Memory *memory, uint32_t address, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        memory_byte(memory, address + i, (uint8_t)(value >> (i * 8)));
    }
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Memory *memory = opaque;
    ++memory->reads;
    for (unsigned i = 0; i < memory->count; ++i) {
        if (memory->address[i] == address) {
            *value = memory->value[i];
            return true;
        }
    }
    return false;
}

static uint32_t draw(void *opaque) {
    Fixture *fixture = opaque;
    unsigned self = fixture->context.self_slot;
    if (fixture->check_draw_order) {
        assert(fixture->actors[self].queued_action == fixture->expected_action);
        assert(fixture->actors[1u - self].received_metadata == fixture->expected_opponent47);
        assert(fixture->record.bytes[5] == fixture->expected_timer);
        assert(word(fixture->record.bytes) == CODE);
    }
    assert(fixture->draw_index < fixture->draw_count);
    return fixture->draws[fixture->draw_index++];
}

static void initialize(Fixture *fixture, uint8_t opcode, uint8_t action) {
    memset(fixture, 0, sizeof(*fixture));
    fixture->context = (KiCpuAiVmDirectContext){
        .record = &fixture->record,
        .actors = fixture->actors,
        .read_byte = read_byte,
        .read_context = &fixture->memory,
        .random = draw,
        .random_context = fixture,
        .globals = {.distance = 0x3000, .world_axis_x = 0x12345678, .world_axis_z = 0x87654321}};
    for (unsigned i = 0; i < sizeof(fixture->record.bytes); ++i) {
        fixture->record.bytes[i] = (uint8_t)(0xa0u + i);
    }
    put_word(fixture->record.bytes, CODE);
    fixture->record.bytes[4] = opcode;
    fixture->record.bytes[5] = 99;
    fixture->record.bytes[0x19] = 0;
    fixture->actors[0] = (KiCpuAiVmActor){.character = 8,
                                          .action_mask = 1,
                                          .screen_x = 100,
                                          .motion_axis_x = 1,
                                          .motion_axis_z = 2,
                                          .facing = 5,
                                          .queued_action = 77};
    fixture->actors[1] =
        (KiCpuAiVmActor){.character = 2, .life = 0x7800, .screen_x = 200, .received_metadata = 91};
    memory_byte(&fixture->memory, CODE, opcode);
    memory_byte(&fixture->memory, CODE + 1u, action);
}

static void accepted(Fixture *fixture, uint8_t final_action) {
    KiCpuAiVmRecord expected = fixture->record;
    uint32_t cursor = word(expected.bytes);
    put_word(expected.bytes, cursor + 2u);
    expected.bytes[5] = expected.bytes[0x19] = 0;
    KiCpuAiVmResult result = ki_cpu_ai_vm_direct(&fixture->context);
    assert(result.status == KI_CPU_AI_VM_QUEUED && !result.read_address);
    assert(!memcmp(&fixture->record, &expected, sizeof(expected)));
    assert(fixture->actors[fixture->context.self_slot].queued_action == final_action);
    assert(fixture->draw_index == fixture->draw_count);
}

static void permission(Fixture *fixture, uint8_t flags, uint8_t candidate) {
    fixture->actors[0].command_gate = flags;
    memory_word(&fixture->memory, 0x88033d44u + fixture->actors[0].character * 4u, ROOT);
    memory_word(&fixture->memory, ROOT + (flags & 0x3fu) * 4u, LIST);
    memory_byte(&fixture->memory, LIST, candidate);
    memory_byte(&fixture->memory, LIST + 1u, 0);
}

static void guards_and_permissions(void) {
    Fixture fixture;
    for (unsigned guard = 0; guard < 7; ++guard) {
        initialize(&fixture, 6, 35);
        switch (guard) {
        case 0:
            fixture.actors[0].height = -1;
            break;
        case 1:
            fixture.actors[0].velocity_y = 257;
            break;
        case 2:
            fixture.actors[0].action_mask = 0xc0;
            break;
        case 3:
            fixture.context.globals.danger_lock = 1;
            break;
        case 4:
            fixture.context.globals.result_ticks = 1;
            break;
        case 5:
            fixture.context.globals.ultra_mode = 0x100;
            break;
        case 6:
            fixture.context.globals.finishing_type = 0x100;
            break;
        }
        KiCpuAiVmRecord previous = fixture.record;
        KiCpuAiVmActor actors[2];
        memcpy(actors, fixture.actors, sizeof(actors));
        assert(ki_cpu_ai_vm_direct(&fixture.context).status == KI_CPU_AI_VM_WAIT);
        assert(!fixture.memory.reads && !fixture.draw_index);
        assert(!memcmp(&fixture.record, &previous, sizeof(previous)));
        assert(!memcmp(fixture.actors, actors, sizeof(actors)));
    }
    initialize(&fixture, 12, 35);
    fixture.actors[0].height = INT32_MAX;
    fixture.actors[0].velocity_y = INT32_MAX;
    accepted(&fixture, 35); /* 12 skips both6-specific gates. */
    initialize(&fixture, 6, 35);
    fixture.actors[0].velocity_y = 256;
    accepted(&fixture, 35);
    initialize(&fixture, 6, 35);
    fixture.actors[0].velocity_y = INT32_MIN;
    accepted(&fixture, 35);

    for (unsigned mode = 0; mode < 4; ++mode) {
        initialize(&fixture, 6, 35);
        uint8_t flags = mode < 2 ? 0x41 : 0xc1;
        uint8_t candidate = mode & 1u ? 34 : 35;
        permission(&fixture, flags, candidate);
        bool permit = mode == 0 || mode == 3;
        if (permit) {
            accepted(&fixture, 35);
        } else {
            KiCpuAiVmRecord expected = fixture.record;
            expected.bytes[0x19] = 1;
            assert(ki_cpu_ai_vm_direct(&fixture.context).status == KI_CPU_AI_VM_WAIT);
            assert(!memcmp(&fixture.record, &expected, sizeof(expected)));
            assert(fixture.actors[0].queued_action == 77);
        }
    }
    for (unsigned negative = 0; negative < 2; ++negative) {
        initialize(&fixture, 12, 0);
        permission(&fixture, negative ? 0x80 : 1, 0);
        assert(ki_cpu_ai_vm_direct(&fixture.context).status == KI_CPU_AI_VM_WAIT);
        assert(fixture.record.bytes[0x19] == 1); /* Both sentinel orders reject action0. */
    }
    const uint8_t retry[] = {169, 170, 255};
    for (unsigned i = 0; i < sizeof(retry); ++i) {
        initialize(&fixture, 6, 35);
        permission(&fixture, 1, 34);
        fixture.record.bytes[0x19] = retry[i];
        if (i) {
            accepted(&fixture, 35); /* 171 and256 accept before byte clear. */
        } else {
            assert(ki_cpu_ai_vm_direct(&fixture.context).status == KI_CPU_AI_VM_WAIT);
            assert(fixture.record.bytes[0x19] == 170 && fixture.record.bytes[0x18] == 0xb8);
        }
    }
}

static void overrides_and_facing(void) {
    Fixture fixture;
    for (unsigned route = 0; route < 10; ++route) {
        initialize(&fixture, 6, 35);
        fixture.actors[0].hits = 3;
        fixture.actors[1].flags = 0x10;
        fixture.actors[1].second_bar = 1;
        fixture.actors[1].life = 8191;
        switch (route) {
        case 0:
            fixture.actors[0].hits = 2;
            break;
        case 1:
            fixture.actors[1].flags = 0;
            break;
        case 2:
            fixture.actors[1].danger = 1;
            break;
        case 3:
            fixture.actors[1].height = -1;
            break;
        case 4:
            fixture.actors[1].second_bar = 0;
            break;
        case 5:
            fixture.actors[1].life = 8192;
            break;
        case 6:
            fixture.draws[0] = 0xffffffffu;
            break;
        case 7:
            fixture.draws[0] = 0xfffffff8u;
            break;
        case 8:
            fixture.actors[0].character = 11;
            break;
        case 9:
            break; /* Original override table may itself contain action0. */
        }
        if (route >= 6) {
            fixture.draw_count = 1;
            fixture.check_draw_order = true;
            fixture.expected_action = 35;
            fixture.expected_opponent47 = 91;
            fixture.expected_timer = 99;
        }
        if (route == 7 || route == 9) {
            memory_byte(&fixture.memory, 0x88033f06u + 8u, route == 7 ? 69 : 0);
        }
        uint8_t final_action = route == 7 ? 69 : (route == 9 ? 0 : 35);
        accepted(&fixture, final_action);
        assert(fixture.actors[1].received_metadata ==
               (route < 2 ? 91 : ((route == 7 || route == 9) ? 40 : 12)));
    }
    for (unsigned route = 0; route < 6; ++route) {
        initialize(&fixture, 12, 35);
        fixture.actors[0].screen_x = 0;
        fixture.actors[1].screen_x = 0;
        fixture.actors[1].height = route == 0 || route == 1 ? 4096 : 4095;
        fixture.context.globals.distance = route == 0 ? 2815 : 2816;
        if (route == 3) {
            fixture.actors[0].screen_x = 0x04000000u;
        }
        if (route == 4) {
            fixture.actors[0].screen_x = 0x80000000u;
        }
        if (route == 5) {
            fixture.actors[1].screen_x = 1;
        }
        accepted(&fixture, 35);
        if (!route) {
            assert(fixture.actors[0].facing == 5);
            assert(fixture.actors[0].motion_axis_x == 1 && fixture.actors[0].motion_axis_z == 2);
        } else {
            assert(fixture.actors[0].facing == (route == 3 || route == 5 ? 2 : 254));
            assert(fixture.actors[0].motion_axis_x == 0x12345678u);
            assert(fixture.actors[0].motion_axis_z == 0x87654321u);
        }
    }
    initialize(&fixture, 12, 35);
    KiCpuAiVmActor temporary = fixture.actors[0];
    fixture.actors[0] = fixture.actors[1];
    fixture.actors[1] = temporary;
    fixture.context.self_slot = 1;
    accepted(&fixture, 35);
    assert(fixture.actors[0].queued_action == 0 && fixture.actors[1].facing == 2);
}

static void explicit_unsupported(void) {
    Fixture fixture;
    initialize(&fixture, 5, 35);
    assert(ki_cpu_ai_vm_direct(&fixture.context).status == KI_CPU_AI_VM_UNSUPPORTED_OPCODE);
    assert(!fixture.memory.reads);
    initialize(&fixture, 6, 35);
    fixture.context.read_byte = NULL;
    KiCpuAiVmResult result = ki_cpu_ai_vm_direct(&fixture.context);
    assert(result.status == KI_CPU_AI_VM_UNSUPPORTED_READ && result.read_address == CODE + 1u);
    assert(fixture.actors[0].queued_action == 77);
    initialize(&fixture, 6, 35);
    fixture.actors[0].command_gate = 1;
    result = ki_cpu_ai_vm_direct(&fixture.context);
    assert(result.status == KI_CPU_AI_VM_UNSUPPORTED_READ && result.read_address == 0x88033d64u);
    initialize(&fixture, 6, 35);
    permission(&fixture, 1, 34);
    --fixture.memory.count; /* Remove zero sentinel; no fabricated terminator. */
    result = ki_cpu_ai_vm_direct(&fixture.context);
    assert(result.status == KI_CPU_AI_VM_UNSUPPORTED_READ && result.read_address == LIST + 1u);
    assert(!fixture.record.bytes[0x19]);
    for (unsigned missing = 0; missing < 2; ++missing) {
        initialize(&fixture, 6, 35);
        fixture.actors[0].hits = 3;
        fixture.actors[1].flags = 0x10;
        fixture.actors[1].second_bar = 1;
        fixture.actors[1].life = 8191;
        fixture.draw_count = 1;
        if (missing) {
            fixture.context.random = NULL;
        }
        result = ki_cpu_ai_vm_direct(&fixture.context);
        assert(result.status ==
               (missing ? KI_CPU_AI_VM_UNSUPPORTED_RANDOM : KI_CPU_AI_VM_UNSUPPORTED_READ));
        assert(fixture.actors[0].queued_action == 35 && fixture.actors[1].received_metadata == 91);
        assert(fixture.record.bytes[5] == 99 && word(fixture.record.bytes) == CODE);
        assert(fixture.draw_index == (missing ? 0u : 1u));
    }
    initialize(&fixture, 12, 35);
    put_word(fixture.record.bytes, 0xfffffffeu);
    memory_byte(&fixture.memory, 0xffffffffu, 35);
    accepted(&fixture, 35);
    assert(!word(fixture.record.bytes));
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
                            .danger = raw[0xe4]};
}

static void publish_actor(uint8_t *raw, const KiCpuAiVmActor *actor) {
    /* This slice writes only BF/47 and the facing helper's24/74/78. */
    raw[0xbf] = actor->queued_action;
    raw[0x47] = actor->received_metadata;
    raw[0x24] = actor->facing;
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

static void raw_words(FILE *file, uint8_t *raw, unsigned words) {
    for (unsigned i = 0; i < words; ++i) {
        put_word(raw + i * 4u, read_hex(file));
    }
}

static void recorded_reference(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    token(file, "CPU_AI_DIRECT_FIXTURES_V1");
    unsigned cases = read_hex(file);
    for (unsigned c = 0; c < cases; ++c) {
        Fixture fixture;
        initialize(&fixture, 6, 0);
        memset(&fixture.memory, 0, sizeof(fixture.memory));
        uint8_t raw[2][256], expected[2][256], expected_record[32];
        token(file, "CASE");
        uint32_t label = read_hex(file);
        fixture.context.self_slot = read_hex(file);
        assert(fixture.context.self_slot < 2);
        KiCpuAiVmStatus status = (KiCpuAiVmStatus)read_hex(file);
        assert(status == KI_CPU_AI_VM_WAIT || status == KI_CPU_AI_VM_QUEUED);
        token(file, "PRE_ACTORS");
        raw_words(file, raw[0], 64);
        raw_words(file, raw[1], 64);
        for (unsigned i = 0; i < 2; ++i) {
            fixture.actors[i] = project_actor(raw[i]);
        }
        token(file, "PRE_RECORD");
        raw_words(file, fixture.record.bytes, 8);
        token(file, "GLOBALS");
        uint32_t globals[7];
        for (unsigned i = 0; i < 7; ++i) {
            globals[i] = read_hex(file);
        }
        assert(globals[0] <= UINT8_MAX && globals[1] <= UINT8_MAX);
        assert(globals[2] <= UINT16_MAX && globals[3] <= UINT16_MAX);
        fixture.context.globals = (KiCpuAiVmGlobals){.danger_lock = (uint8_t)globals[0],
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
            assert(value <= UINT8_MAX);
            memory_byte(&fixture.memory, address, (uint8_t)value);
        }
        token(file, "DRAWS");
        fixture.draw_count = read_hex(file);
        assert(fixture.draw_count <= sizeof(fixture.draws) / sizeof(fixture.draws[0]));
        for (unsigned i = 0; i < fixture.draw_count; ++i) {
            fixture.draws[i] = read_hex(file);
        }
        token(file, "POST_ACTORS");
        raw_words(file, expected[0], 64);
        raw_words(file, expected[1], 64);
        token(file, "POST_RECORD");
        raw_words(file, expected_record, 8);
        token(file, "END");
        KiCpuAiVmResult result = ki_cpu_ai_vm_direct(&fixture.context);
        assert(result.status == status && !result.read_address);
        for (unsigned i = 0; i < 2; ++i) {
            publish_actor(raw[i], &fixture.actors[i]);
            assert(!memcmp(raw[i], expected[i], sizeof(raw[i])));
        }
        assert(!memcmp(fixture.record.bytes, expected_record, sizeof(expected_record)));
        assert(fixture.draw_index == fixture.draw_count);
        printf("CPU_AI_DIRECT_REFERENCE case=%" PRIu32
               " actors512_record32_exact draws=%u passed\n",
               label, fixture.draw_index);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file));
    assert(fclose(file) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2);
    guards_and_permissions();
    overrides_and_facing();
    explicit_unsupported();
    if (argc == 2) {
        recorded_reference(argv[1]);
    }
    puts("CPU_AI_DIRECT_RESULT source_boundaries=passed runtime_integration=not_implemented");
    return 0;
}
