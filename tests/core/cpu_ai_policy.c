/* Bounded policy source checks. Optional argv1: original local-policy fixtures;
 * argv2: original selector fixture composed with source caller acceptance.
 * Neither proves a native clock, live bridge or whole AI execution. */
#include "core/ai/cpu_ai_policy.h"
#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY = 512 };

static const uint32_t PC = 0x88082000u;

typedef struct {
    uint32_t addresses[CAPACITY], reads[64];
    uint8_t values[CAPACITY];
    unsigned count, read_count;
} Memory;

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiVmActor self, opponent;
    KiCpuAiVmGlobals globals;
    KiCpuAiSelectorState shared;
    KiCpuAiPolicyContext context;
    Memory memory;
    uint32_t draws[8];
    unsigned draw_count, draw_index;
    bool category_order, acceptance_order, mutate_draw, mutate_chance;
    uint32_t expected_category, old_cursor;
    uint8_t expected_cooldown;
} Fixture;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (i * 8u));
    }
}

static int32_t signed_word(uint32_t value) {
    return value & 0x80000000u ? -1 - (int32_t)~value : (int32_t)value;
}

static bool actor_equal(const KiCpuAiVmActor *a, const KiCpuAiVmActor *b) {
    return a->screen_x == b->screen_x && a->motion_axis_x == b->motion_axis_x &&
           a->motion_axis_z == b->motion_axis_z && a->velocity_y == b->velocity_y &&
           a->height == b->height && a->life == b->life && a->character == b->character &&
           a->facing == b->facing && a->flags == b->flags &&
           a->received_metadata == b->received_metadata && a->action_mask == b->action_mask &&
           a->hits == b->hits && a->second_bar == b->second_bar &&
           a->command_gate == b->command_gate && a->queued_action == b->queued_action &&
           a->danger == b->danger && a->cooldown == b->cooldown;
}

static void memory_byte(Fixture *f, uint32_t address, uint8_t value) {
    Memory *m = &f->memory;
    for (unsigned i = 0; i < m->count; ++i) {
        if (m->addresses[i] == address) {
            m->values[i] = value;
            return;
        }
    }
    assert(m->count < CAPACITY);
    m->addresses[m->count] = address;
    m->values[m->count++] = value;
}

static void memory_word(Fixture *f, uint32_t address, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        memory_byte(f, address + i, (uint8_t)(value >> (i * 8u)));
    }
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Fixture *f = opaque;
    Memory *m = &f->memory;
    assert(m->read_count < 64);
    m->reads[m->read_count++] = address;
    if (f->category_order) {
        assert(!f->record.bytes[0x1a] && !f->self.cooldown);
    }
    for (unsigned i = 0; i < m->count; ++i) {
        if (m->addresses[i] == address) {
            *value = m->values[i];
            if (f->mutate_chance && address == 0x88033ef6u) {
                f->globals.distance = 0x4800;
            }
            return true;
        }
    }
    return false;
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    if (f->category_order) {
        assert(!f->record.bytes[0x1a] && !f->self.cooldown);
    }
    if (f->acceptance_order) {
        assert(f->self.cooldown == f->expected_cooldown);
        assert(word(f->record.bytes) == f->old_cursor);
        assert(f->record.bytes[0x18] == (uint8_t)f->expected_category);
        assert(f->record.bytes[0x19] == (uint8_t)(f->expected_category >> 8));
        assert(f->record.bytes[0x1a] == (uint8_t)f->expected_category);
    }
    if (f->mutate_draw) {
        f->self.character = 7;
        f->globals.distance = -1;
    }
    assert(f->draw_index < f->draw_count);
    return f->draws[f->draw_index++];
}

static void initialize(Fixture *f) {
    memset(f, 0, sizeof(*f));
    memset(f->record.bytes, 0xa5, sizeof(f->record.bytes));
    put_word(f->record.bytes, 0x12345678u); /* Deliberately distinct from local PC. */
    f->self = (KiCpuAiVmActor){.character = 8, .action_mask = 1, .cooldown = 77};
    f->opponent.character = 2;
    f->globals.distance = 0xc000;
    f->context = (KiCpuAiPolicyContext){.record = &f->record,
                                        .self = &f->self,
                                        .opponent = &f->opponent,
                                        .globals = &f->globals,
                                        .read_byte = read_byte,
                                        .read_context = f,
                                        .random = draw,
                                        .random_context = f};
    f->category_order = true;
    memory_byte(f, 0x88033ef6u, 32);
    memory_byte(f, 0x88033f02u, 65);
    memory_byte(f, PC + 1u, 1);
}

static void add_draw(Fixture *f, uint32_t value) {
    assert(f->draw_count < 8);
    f->draws[f->draw_count++] = value;
}

static void category(Fixture *f, uint32_t pc, uint32_t expected) {
    KiCpuAiVmRecord record = f->record;
    KiCpuAiVmActor self = f->self, opponent = f->opponent;
    record.bytes[0x1a] = 0;
    self.cooldown = 0;
    KiCpuAiPolicyResult r = ki_cpu_ai_policy_category(&f->context, pc);
    if (r.status != KI_CPU_AI_POLICY_CATEGORY_READY || r.category != expected) {
        fprintf(stderr,
                "Policy mismatch distance=%" PRIx32 " expected=%" PRIu32
                " status=%u category=%" PRIu32 " source=%" PRIx32 " read=%" PRIx32 "\n",
                (uint32_t)f->globals.distance, expected, (unsigned)r.status, r.category,
                r.source_address, r.read_address);
    }
    assert(r.status == KI_CPU_AI_POLICY_CATEGORY_READY && r.category == expected);
    assert(!r.cooldown && !r.script_address && r.source_address == 0x8800f380u && !r.read_address);
    assert(!memcmp(&record, &f->record, sizeof(record)));
    assert(actor_equal(&self, &f->self) && actor_equal(&opponent, &f->opponent));
    assert(f->draw_index == f->draw_count);
}

static void category_boundaries(void) {
    Fixture f;
    initialize(&f);
    add_draw(&f, 0x12340020u);
    category(&f, 0, 19); /* Inclusive chance, no PC read. */
    const int32_t distances[] = {0x47ff, 0x4800, 0x4801, 0x8fff, 0x9000, -1, INT32_MIN};
    const unsigned expected[] = {17, 18, 18, 18, 19, 17, 17};
    for (unsigned i = 0; i < sizeof(distances) / sizeof(distances[0]); ++i) {
        initialize(&f);
        f.globals.distance = distances[i];
        f.self.height = 0;
        /* Odd flags plus grounded opponent skips near RNG. */
        memory_byte(&f, 0x88033f02u, 65);
        add_draw(&f, 0);
        category(&f, PC, expected[i]);
    }
    initialize(&f);
    f.globals.distance = 0x4800;
    memory_byte(&f, 0x88033f02u, 65);
    add_draw(&f, 48);
    category(&f, PC, 18); /* 32+16, inclusive distance/chance. */
    initialize(&f);
    f.globals.distance = 0x4801;
    memory_byte(&f, 0x88033f02u, 65);
    add_draw(&f, 48);
    category(&f, PC, 1);
    initialize(&f);
    f.globals.distance = -1;
    memory_byte(&f, 0x88033ef6u, 255);
    add_draw(&f, 255);
    category(&f, PC, 17); /* Boost382, no byte truncation. */
    for (unsigned delay = 0; delay <= 25; ++delay) {
        if (delay > 1 && delay < 24) {
            continue;
        }
        initialize(&f);
        f.context.hint_delay = (uint8_t)delay;
        if (!delay || delay == 25) {
            add_draw(&f, 0);
        }
        KiCpuAiCycles cycles = {0};
        if (delay && delay < 25) {
            f.context.cycles = &cycles;
            ki_cpu_ai_cycles_begin(&cycles, 0x8800f238u);
        }
        category(&f, PC, delay && delay < 25 ? 1 : 19);
        if (f.context.cycles) {
            ki_cpu_ai_cycles_finish(&cycles, 0x8800f380u);
            assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE && cycles.elapsed_cycles == 29);
        }
    }
    initialize(&f);
    f.self.height = -1;
    category(&f, PC, 1);
    assert(f.memory.read_count == 2 && f.memory.reads[1] == PC + 1u);
    initialize(&f);
    f.self.action_mask = 0xc0;
    add_draw(&f, 0);
    category(&f, PC, 1);
    initialize(&f);
    f.globals.distance = 0x130ff;
    f.opponent.flags = 0x10;
    memory_byte(&f, 0x88033f02u, 64);
    f.self.height = 1;
    category(&f, PC, 2); /* Near before self-height gate. */
    initialize(&f);
    f.globals.distance = 0x13100;
    f.opponent.flags = 0x10;
    add_draw(&f, 0);
    category(&f, PC, 19); /* Near upper bound excluded. */
    initialize(&f);
    f.globals.distance = 0x3000;
    memory_byte(&f, 0x88033f02u, 64);
    add_draw(&f, 63);
    category(&f, PC, 2);
    initialize(&f);
    f.globals.distance = 0x3000;
    memory_byte(&f, 0x88033f02u, 64);
    add_draw(&f, 64);
    add_draw(&f, 0);
    category(&f, PC, 17); /* First strict equality fails, second draw follows. */
    initialize(&f);
    f.globals.distance = 0x3000;
    f.opponent.height = 1;
    memory_byte(&f, 0x88033f02u, 65);
    add_draw(&f, 63);
    category(&f, PC, 2);
    initialize(&f);
    f.globals.distance = 0x3000;
    f.opponent.flags = 0x10;
    memory_byte(&f, 0x88033f02u, 65);
    add_draw(&f, 0);
    category(&f, PC, 17);
    initialize(&f);
    f.globals.distance = 0x3000;
    memory_byte(&f, PC + 1u, 2);
    memory_byte(&f, 0x88033f02u, 64);
    add_draw(&f, 0);
    category(&f, PC, 17); /* Non1 bypasses first draw. */
    initialize(&f);
    f.globals.distance = 0x3000;
    f.self.height = 1;
    memory_byte(&f, 0x88033f02u, 64);
    add_draw(&f, 64);
    category(&f, PC, 1);
    assert(f.memory.read_count == 3 && f.memory.reads[1] == PC + 1u &&
           f.memory.reads[2] == PC + 1u);
    initialize(&f);
    f.self.height = 1;
    memory_byte(&f, 0, 9);
    category(&f, UINT32_MAX, 1);
    /* Callback mutations prove source rereads rather than entry snapshots. */
    initialize(&f);
    f.mutate_draw = true;
    memory_byte(&f, 0x88033ef5u, 32);
    add_draw(&f, 0);
    KiCpuAiPolicyResult r = ki_cpu_ai_policy_category(&f.context, PC);
    assert(r.status == KI_CPU_AI_POLICY_CATEGORY_READY && r.category == 17 &&
           f.self.character == 7);
    assert(f.memory.reads[f.memory.read_count - 1u] == 0x88033ef5u);
    initialize(&f);
    f.mutate_chance = true;
    add_draw(&f, 32);
    category(&f, PC, 18);
    initialize(&f);
    f.mutate_chance = true;
    add_draw(&f, 33);
    category(&f, PC, 1);
}

static KiCpuAiSelectorContext selector(Fixture *f) {
    f->category_order = false;
    return (KiCpuAiSelectorContext){.record = &f->record,
                                    .shared = &f->shared,
                                    .category = 77,
                                    .original_character = 99,
                                    .read_byte = read_byte,
                                    .read_context = f,
                                    .random = draw,
                                    .random_context = f};
}

static void accept_data(Fixture *f, uint32_t category, uint32_t count, uint32_t script) {
    memory_word(f, 0x88033dbcu, 0x88034000u); /* selfchar8, not selectorchar99. */
    memory_word(f, 0x88034000u + (category << 2), 0x88035000u);
    memory_word(f, 0x88035000u, count);
    memory_word(f, 0x88035004u, script);
}

static void acceptance_boundaries(void) {
    Fixture f;
    initialize(&f);
    KiCpuAiSelectorContext s = selector(&f);
    KiCpuAiVmRecord expected = f.record;
    expected.bytes[0x18] = 40;
    expected.bytes[0x19] = 0;
    expected.bytes[0x1a] = 40;
    put_word(expected.bytes, 0x88034f34u);
    KiCpuAiPolicyResult r = ki_cpu_ai_policy_accept(&s, &f.self, 40, 0x1234fau);
    assert(r.status == KI_CPU_AI_POLICY_ACCEPTED && r.source_address == 0x8800f390u);
    assert(r.category == 40 && r.cooldown == 0x1234fau && r.script_address == 0x88034f34u);
    assert(f.self.cooldown == 250 && !memcmp(&f.record, &expected, sizeof(expected)));
    assert(!f.memory.read_count && !f.draw_index && s.category == 77 && s.original_character == 99);
    initialize(&f);
    s = selector(&f);
    accept_data(&f, 0x80000102u, 1, 2);
    add_draw(&f, 0);
    f.acceptance_order = true;
    f.expected_category = 0x80000102u;
    f.old_cursor = word(f.record.bytes);
    f.expected_cooldown = 12;
    r = ki_cpu_ai_policy_accept(&s, &f.self, f.expected_category, 12);
    assert(r.status == KI_CPU_AI_POLICY_ACCEPTED && word(f.record.bytes) == 2);
    assert(f.record.bytes[0x19] == 1 && r.category == 0x80000102u && f.draw_index == 1);
    /* No next-opcode dereference: accepted original address2 remains raw. */
    assert(f.memory.read_count == 14);
}

static void unsupported_boundaries(void) {
    Fixture f;
    initialize(&f);
    f.context.read_byte = NULL;
    f.globals.distance = 0x3000;
    KiCpuAiPolicyResult r = ki_cpu_ai_policy_category(&f.context, PC);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f268u);
    assert(r.read_address == 0x88033f02u && !f.self.cooldown && !f.record.bytes[0x1a]);
    assert(word(f.record.bytes) == 0x12345678u && !f.draw_index);
    initialize(&f);
    memory_byte(&f, 0x88033f02u, 64);
    r = ki_cpu_ai_policy_category(&f.context, 0);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f29cu &&
           r.read_address == 1);
    initialize(&f);
    f.context.random = NULL;
    r = ki_cpu_ai_policy_category(&f.context, PC);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM && r.source_address == 0x8800f2e4u);
    initialize(&f);
    f.context.random = NULL;
    f.globals.distance = 0x3000;
    memory_byte(&f, 0x88033f02u, 64);
    r = ki_cpu_ai_policy_category(&f.context, PC);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM && r.source_address == 0x8800f2acu);
    initialize(&f);
    f.self.height = 1;
    r = ki_cpu_ai_policy_category(&f.context, 0);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f368u &&
           r.read_address == 1);
    initialize(&f);
    f.context.read_byte = NULL;
    f.globals.distance = 0x13100;
    add_draw(&f, 0);
    r = ki_cpu_ai_policy_category(&f.context, PC);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f304u &&
           f.draw_index == 1);
    initialize(&f);
    KiCpuAiSelectorContext s = selector(&f);
    s.read_byte = NULL;
    r = ki_cpu_ai_policy_accept(&s, &f.self, 0x1234u, 0x10014u);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_READ && r.source_address == 0x8800f44cu);
    assert(f.self.cooldown == 20 && f.record.bytes[0x18] == 0x34 && f.record.bytes[0x19] == 0x12);
    assert(word(f.record.bytes) == 0x12345678u && !r.script_address);
    initialize(&f);
    s = selector(&f);
    accept_data(&f, 1, 0, 0);
    r = ki_cpu_ai_policy_accept(&s, &f.self, 1, 12);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_COUNT && word(f.record.bytes) == 0x12345678u);
    initialize(&f);
    s = selector(&f);
    accept_data(&f, 1, 1, 0);
    s.random = NULL;
    r = ki_cpu_ai_policy_accept(&s, &f.self, 1, 12);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM && word(f.record.bytes) == 0x12345678u);
    initialize(&f);
    s = selector(&f);
    accept_data(&f, 0x102, 1, 0);
    r = ki_cpu_ai_policy_accept(&s, &f.self, 0x102, 12);
    assert(r.status == KI_CPU_AI_POLICY_UNSUPPORTED_STATE && f.record.bytes[0x19] == 1);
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

static void original_policy(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    token(file, "CPU_AI_POLICY_FIXTURES_V1");
    unsigned cases;
    assert(fscanf(file, "%u", &cases) == 1);
    for (unsigned c = 0; c < cases; ++c) {
        Fixture f;
        initialize(&f);
        f.memory.count = 0;
        char label[80];
        uint8_t raw[2][256], post[2][256], record[32];
        token(file, "CASE");
        assert(fscanf(file, "%79s", label) == 1);
        uint32_t pc = read_hex(file);
        f.globals.distance = signed_word(read_hex(file));
        uint32_t expected = read_hex(file), cooldown = read_hex(file);
        token(file, "PRE_SELF");
        raw_words(file, raw[0], 64);
        token(file, "PRE_OPPONENT");
        raw_words(file, raw[1], 64);
        f.self = project_actor(raw[0]);
        f.opponent = project_actor(raw[1]);
        f.context.hint_delay = raw[0][0xd7];
        token(file, "PRE_RECORD");
        raw_words(file, f.record.bytes, 8);
        token(file, "MEMORY");
        unsigned count = read_hex(file);
        for (unsigned i = 0; i < count; ++i) {
            uint32_t address = read_hex(file), value = read_hex(file);
            assert(value <= 255);
            memory_byte(&f, address, (uint8_t)value);
        }
        token(file, "DRAWS");
        count = read_hex(file);
        for (unsigned i = 0; i < count; ++i) {
            add_draw(&f, read_hex(file));
        }
        token(file, "POST_SELF");
        raw_words(file, post[0], 64);
        token(file, "POST_OPPONENT");
        raw_words(file, post[1], 64);
        token(file, "POST_RECORD");
        raw_words(file, record, 8);
        token(file, "END");
        KiCpuAiPolicyResult r = ki_cpu_ai_policy_category(&f.context, pc);
        assert(r.status == KI_CPU_AI_POLICY_CATEGORY_READY && r.category == expected &&
               r.cooldown == cooldown);
        raw[0][0xd8] = f.self.cooldown;
        assert(!memcmp(raw[0], post[0], 256) && !memcmp(raw[1], post[1], 256));
        KiCpuAiVmActor expected_self = project_actor(post[0]),
                       expected_opponent = project_actor(post[1]);
        assert(actor_equal(&f.self, &expected_self) &&
               actor_equal(&f.opponent, &expected_opponent));
        assert(!memcmp(f.record.bytes, record, 32) && f.draw_index == f.draw_count);
        printf("CPU_AI_POLICY_REFERENCE case=%s record32_actor_views_exact raw_D8_adapter_exact "
               "draws=%u passed\n",
               label, f.draw_index);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file));
    assert(!fclose(file));
}

static unsigned nibble(char c) {
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (unsigned)(c - 'a') + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A') + 10;
    }
    assert(0 && "invalid hex");
    return 0;
}

static void hex_bytes(const char *text, uint8_t *bytes, size_t count) {
    assert(strlen(text) == count * 2);
    for (size_t i = 0; i < count; ++i) {
        bytes[i] = (uint8_t)((nibble(text[i * 2]) << 4) | nibble(text[i * 2 + 1]));
    }
}

static void selector_composition(const char *path) {
    Fixture f;
    initialize(&f);
    KiCpuAiSelectorContext s = selector(&f);
    f.memory.count = 0;
    KiCpuAiVmRecord record = {{0}};
    KiCpuAiSelectorState shared = {{0}};
    uint32_t script = 0, category = 0;
    unsigned seen = 0;
    FILE *file = fopen(path, "r");
    assert(file);
    char line[17000], key[32], first[16500], second[16500];
    while (fgets(line, sizeof(line), file)) {
        if (line[0] == '#' || line[0] == '\n') {
            continue;
        }
        int count = sscanf(line, "%31s %16499s %16499s", key, first, second);
        assert(count >= 2);
        uint32_t value = 0;
        if (!strcmp(key, "category") || !strcmp(key, "character") || !strcmp(key, "script") ||
            !strcmp(key, "draw") || !strcmp(key, "memory")) {
            assert(sscanf(first, "%" SCNx32, &value) == 1);
        }
        if (!strcmp(key, "category")) {
            category = value;
            seen |= 1;
        } else if (!strcmp(key, "character")) {
            assert(value < 256);
            f.self.character = (uint8_t)value;
            seen |= 2;
        } else if (!strcmp(key, "script")) {
            script = value;
            seen |= 4;
        } else if (!strcmp(key, "record_before")) {
            hex_bytes(first, f.record.bytes, 32);
            seen |= 8;
        } else if (!strcmp(key, "record_after")) {
            hex_bytes(first, record.bytes, 32);
            seen |= 16;
        } else if (!strcmp(key, "shared_before")) {
            hex_bytes(first, f.shared.bytes, sizeof(f.shared.bytes));
            seen |= 32;
        } else if (!strcmp(key, "shared_after")) {
            hex_bytes(first, shared.bytes, sizeof(shared.bytes));
            seen |= 64;
        } else if (!strcmp(key, "draw")) {
            add_draw(&f, value);
        } else if (!strcmp(key, "memory")) {
            assert(count == 3 && !(strlen(second) & 1u));
            for (size_t i = 0; i < strlen(second) / 2; ++i) {
                memory_byte(&f, value + (uint32_t)i,
                            (uint8_t)((nibble(second[i * 2]) << 4) | nibble(second[i * 2 + 1])));
            }
        } else {
            assert(0 && "unknown fixture key");
        }
    }
    assert(!ferror(file) && !fclose(file) && seen == 127);
    f.acceptance_order = true;
    f.expected_category = category;
    f.expected_cooldown = 250;
    f.old_cursor = word(f.record.bytes);
    put_word(record.bytes, script); /* Source f38c publication beyond selector fixture. */
    KiCpuAiPolicyResult r = ki_cpu_ai_policy_accept(&s, &f.self, category, 250);
    assert(r.status == KI_CPU_AI_POLICY_ACCEPTED && r.script_address == script &&
           f.self.cooldown == 250);
    assert(!memcmp(f.record.bytes, record.bytes, 32) &&
           !memcmp(f.shared.bytes, shared.bytes, sizeof(shared.bytes)));
    assert(f.draw_index == f.draw_count);
    puts("CPU_AI_POLICY_COMPOSITION original_selector_record32_shared1648_draws_exact "
         "source_caller_cursor_D8_checked acceptance_runtime_not_captured");
}

int main(int argc, char **argv) {
    assert(argc >= 1 && argc <= 3);
    category_boundaries();
    acceptance_boundaries();
    unsupported_boundaries();
    if (argc >= 2) {
        original_policy(argv[1]);
    }
    if (argc == 3) {
        selector_composition(argv[2]);
    }
    puts("CPU_AI_POLICY_RESULT source_boundaries=passed "
         "outer_eligibility_clock_live_bridge=not_implemented");
    return 0;
}
