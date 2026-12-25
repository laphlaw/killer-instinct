/* Source-boundary checks; optional argv[1] is one original pre/post fixture.
 * Flat format: category/character/script HEX; record_before/after HEX64;
 * shared_before/after HEX3296; memory ADDRESS HEXBYTES; draw HEX (repeated).
 * These checks do not establish a native clock, full VM or live AI bridge. */
#include "core/ai/cpu_ai_selector.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define BASE UINT32_C(0x88089f18)
#define ROOT UINT32_C(0x88034000)
#define LIST UINT32_C(0x88035000)

enum { CAPACITY = 8192, POINTER = 0x668, WINDOW = 0x66c, AGE = 0x66e };

typedef struct {
    uint32_t address[CAPACITY];
    uint8_t value[CAPACITY];
    unsigned count;
} Memory;

typedef struct {
    KiCpuAiVmRecord record;
    KiCpuAiSelectorState shared;
    KiCpuAiSelectorContext context;
    Memory memory;
    uint32_t draws[256];
    unsigned draw_count, draw_index;
    bool ordered_draws;
} Fixture;

static uint32_t word(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_word(uint8_t *b, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(value >> (8u * i));
    }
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
        memory_byte(m, address + i, (uint8_t)(value >> (8u * i)));
    }
}

static bool read_byte(void *opaque, uint32_t address, uint8_t *value) {
    Memory *m = opaque;
    for (unsigned i = 0; i < m->count; ++i) {
        if (m->address[i] == address) {
            *value = m->value[i];
            return true;
        }
    }
    return false;
}

static uint32_t draw(void *opaque) {
    Fixture *f = opaque;
    if (f->ordered_draws) {
        assert(f->record.bytes[0x18] == (uint8_t)f->context.category);
        assert(f->record.bytes[0x19] == (uint8_t)(f->context.category >> 8));
        assert(f->record.bytes[0x1a] == (uint8_t)f->context.category);
        assert(word(f->record.bytes) == 0x12345678u);
        assert(word(f->shared.bytes + POINTER) == 0);
    }
    assert(f->draw_index < f->draw_count);
    return f->draws[f->draw_index++];
}

static void initialize(Fixture *f, uint32_t category, unsigned count) {
    memset(f, 0, sizeof(*f));
    memset(f->record.bytes, 0xa5, sizeof(f->record.bytes));
    put_word(f->record.bytes, 0x12345678u);
    f->ordered_draws = true;
    f->context = (KiCpuAiSelectorContext){.record = &f->record,
                                          .shared = &f->shared,
                                          .category = category,
                                          .original_character = 2,
                                          .read_byte = read_byte,
                                          .read_context = &f->memory,
                                          .random = draw,
                                          .random_context = f};
    memory_word(&f->memory, 0x88033d9cu + 8u, ROOT);
    memory_word(&f->memory, ROOT + (category << 2), LIST);
    memory_word(&f->memory, LIST, count);
    for (unsigned i = 0; i < count; ++i) {
        memory_word(&f->memory, LIST + 4u + i * 4u, 0x88082000u + i * 2u);
    }
}

static void add_draw(Fixture *f, uint32_t value) {
    assert(f->draw_count < 256);
    f->draws[f->draw_count++] = value;
}

static unsigned offset(unsigned category, unsigned index) {
    return category * 32u + index * 2u;
}

static void stat(Fixture *f, unsigned category, unsigned index, int score, unsigned packed) {
    unsigned at = offset(category, index);
    f->shared.bytes[at] = (uint8_t)score;
    f->shared.bytes[at + 1] = (uint8_t)packed;
}

static void accepted(Fixture *f, unsigned index, int score, unsigned packed) {
    KiCpuAiVmRecord expected_record = f->record;
    KiCpuAiSelectorState expected_shared = f->shared;
    expected_record.bytes[0x18] = (uint8_t)f->context.category;
    expected_record.bytes[0x19] = (uint8_t)(f->context.category >> 8);
    expected_record.bytes[0x1a] = (uint8_t)f->context.category;
    uint32_t category = f->context.category;
    if (category >= 3 && category < 0x80000000u && category != 40) {
        unsigned at = offset(category, index);
        expected_shared.bytes[at] = (uint8_t)score;
        expected_shared.bytes[at + 1] = (uint8_t)packed;
        put_word(expected_shared.bytes + POINTER, BASE + at);
        expected_shared.bytes[WINDOW] = 170;
    }
    KiCpuAiSelectorResult result = ki_cpu_ai_select(&f->context);
    assert(result.status == KI_CPU_AI_SELECTOR_OK);
    assert(result.script_address == (category == 40 ? 0x88034f34u : 0x88082000u + index * 2u));
    assert(!memcmp(&f->record, &expected_record, sizeof(expected_record)));
    assert(!memcmp(&f->shared, &expected_shared, sizeof(expected_shared)));
    assert(f->draw_index == f->draw_count);
}

static void selection_boundaries(void) {
    Fixture f;
    initialize(&f, 40, 0);
    f.context.read_byte = NULL;
    f.context.random = NULL;
    put_word(f.shared.bytes + POINTER, BASE + 0x20);
    f.shared.bytes[WINDOW] = 9;
    accepted(&f, 0, 0, 0);
    initialize(&f, 2, 3);
    f.ordered_draws = false;
    memset(f.shared.bytes, 0x96, sizeof(f.shared.bytes));
    add_draw(&f, 0x100u);
    accepted(&f, 1, 0, 0); /* Full word modulo3, not low byte. */
    initialize(&f, 0x80000102u, 1);
    add_draw(&f, 0);
    accepted(&f, 0, 0, 0);
    initialize(&f, 5, 3);
    stat(&f, 5, 0, 10, 0x10);
    stat(&f, 5, 2, 4, 0x20);
    add_draw(&f, 0);
    add_draw(&f, 2);
    add_draw(&f, 1);
    accepted(&f, 1, 0, 0x1c);
    initialize(&f, 5, 2);
    stat(&f, 5, 0, 8, 0x10);
    stat(&f, 5, 1, 5, 0x10);
    add_draw(&f, 1);
    accepted(&f, 1, 5, 0x2c); /* Inclusive best-3. */
    initialize(&f, 5, 2);
    stat(&f, 5, 0, 0, 0x10);
    stat(&f, 5, 1, -7, 0x20);
    add_draw(&f, 1);
    accepted(&f, 1, -7, 0x3c); /* -7/2 truncates to -3. */
    initialize(&f, 5, 2);
    stat(&f, 5, 0, 8, 0x10);
    stat(&f, 5, 1, 4, 0x10);
    add_draw(&f, 1);
    add_draw(&f, 0);
    accepted(&f, 0, 8, 0x2c);
    for (unsigned all_used = 0; all_used < 2; ++all_used) {
        initialize(&f, 5, 2);
        stat(&f, 5, 0, all_used ? 8 : 0, all_used ? 0x10 : 0);
        stat(&f, 5, 1, 0, 0x10);
        for (unsigned i = 0; i < 100; ++i) {
            add_draw(&f, 1);
        }
        add_draw(&f, 1);
        accepted(&f, 1, 0, 0x2c); /* 101st unfiltered draw. */
    }
    initialize(&f, 5, 1);
    stat(&f, 5, 0, -3, 0xff);
    add_draw(&f, 0);
    accepted(&f, 0, -2, 0x8c); /* SRA differs from signed divide. */
    initialize(&f, 5, 17);     /* No invented16-candidate clamp; next row aliases. */
    add_draw(&f, 16);
    accepted(&f, 16, 0, 0x1c);
    initialize(&f, 5, 1);
    f.context.original_character = 7;
    memory_word(&f.memory, 0x88033d9cu + 7u * 4u, ROOT);
    stat(&f, 5, 0, 8, 0x2b);
    add_draw(&f, 0);
    accepted(&f, 0, 8, 0x3c);
    initialize(&f, 5, 1);
    f.ordered_draws = false;
    put_word(f.shared.bytes + POINTER, BASE + 0x20);
    f.shared.bytes[WINDOW] = 3;
    f.shared.bytes[AGE] = 63;
    stat(&f, 5, 0, 9, 0x10);
    add_draw(&f, 0);
    accepted(&f, 0, 9, 0x2c); /* Replaces old feedback; no hidden aging. */
    initialize(&f, 5, 1);
    memory_word(&f.memory, LIST + 4u, 2);
    add_draw(&f, 0);
    KiCpuAiSelectorResult result = ki_cpu_ai_select(&f.context);
    assert(result.status == KI_CPU_AI_SELECTOR_OK && result.script_address == 2);
}

static void unsupported_boundaries(void) {
    Fixture f;
    initialize(&f, 5, 1);
    f.context.read_byte = NULL;
    KiCpuAiSelectorResult r = ki_cpu_ai_select(&f.context);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_READ && r.source_address == 0x8800f44cu);
    assert(f.record.bytes[0x18] == 5 && f.record.bytes[0x19] == 0 && f.record.bytes[0x1a] == 5);
    assert(!word(f.shared.bytes + POINTER) && !f.draw_index);
    initialize(&f, 5, 0);
    r = ki_cpu_ai_select(&f.context);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_COUNT && !f.draw_index);
    initialize(&f, 5, 1);
    f.context.random = NULL;
    r = ki_cpu_ai_select(&f.context);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM && r.source_address == 0x8800f564u);
    initialize(&f, 0x102, 1);
    r = ki_cpu_ai_select(&f.context);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE && r.source_address == 0x8800f488u);
    assert(f.record.bytes[0x19] == 1 && !f.draw_index);
    initialize(&f, 5, 1);
    add_draw(&f, 0);
    /* Retain only root/category/count, making the script delay-slot read fail. */
    f.memory.count = 12;
    r = ki_cpu_ai_select(&f.context);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_READ && r.source_address == 0x8800f5c4u);
    assert(f.draw_index == 1 && !word(f.shared.bytes + POINTER) && !f.shared.bytes[WINDOW]);
}

static void maintenance_boundaries(void) {
    KiCpuAiSelectorState state = {{0}};
    state.bytes[AGE] = 63;
    state.bytes[0] = 10;
    state.bytes[1] = 0x1c; /* Excluded row0. */
    state.bytes[0x20] = 5;
    state.bytes[0x21] = 0x1c;
    state.bytes[0x22] = 127;
    state.bytes[0x23] = 0x30;
    state.bytes[0x24] = 128;
    state.bytes[0x25] = 0x30;
    state.bytes[0x65e] = 255;
    state.bytes[0x65f] = 0x40;
    state.bytes[0x660] = 0x96;
    state.bytes[0x66d] = 0x77;
    put_word(state.bytes + POINTER, BASE + 0x22);
    state.bytes[WINDOW] = 170;
    assert(ki_cpu_ai_selector_maintain(&state, 0, 0x20).status == KI_CPU_AI_SELECTOR_OK);
    assert(state.bytes[0] == 10 && state.bytes[1] == 0x1c);
    assert(state.bytes[0x20] == 5 && state.bytes[0x21] == 0x1b);
    assert(state.bytes[0x22] == 134 && state.bytes[0x24] == 129); /* Decay then+8. */
    assert(state.bytes[0x65e] == 0 && state.bytes[0x65f] == 0x40);
    assert(state.bytes[0x660] == 0x96 && state.bytes[0x66d] == 0x77);
    assert(!word(state.bytes + POINTER) && state.bytes[WINDOW] == 169);
    state.bytes[AGE] = 255;
    state.bytes[AGE + 1] = 255;
    assert(ki_cpu_ai_selector_maintain(&state, 0, 0).status == KI_CPU_AI_SELECTOR_OK);
    assert(!state.bytes[AGE] && !state.bytes[AGE + 1]);
    for (unsigned flags = 0; flags < 4; ++flags) {
        memset(&state, 0, sizeof(state));
        state.bytes[0x20] = 252;
        put_word(state.bytes + POINTER, BASE + 0x20);
        state.bytes[WINDOW] = 1;
        assert(ki_cpu_ai_selector_maintain(&state, flags & 1 ? 0x20 : 0, flags & 2 ? 0x20 : 0)
                   .status == KI_CPU_AI_SELECTOR_OK);
        assert(state.bytes[0x20] == (uint8_t)(252 + (flags & 2 ? 8 : 0) - (flags & 1 ? 8 : 0)));
        assert(!state.bytes[WINDOW]);
        assert(word(state.bytes + POINTER) == (flags ? 0 : BASE + 0x20));
    }
    memset(&state, 0, sizeof(state));
    state.bytes[0x20] = 33;
    put_word(state.bytes + POINTER, BASE + 0x20);
    assert(ki_cpu_ai_selector_maintain(&state, 0x20, 0x20).status == KI_CPU_AI_SELECTOR_OK);
    assert(!word(state.bytes + POINTER) && !state.bytes[WINDOW] && state.bytes[0x20] == 33);
    put_word(state.bytes + POINTER, 1);
    state.bytes[WINDOW] = 4;
    KiCpuAiSelectorResult r = ki_cpu_ai_selector_maintain(&state, 0x20, 0x20);
    assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_STATE && r.source_address == 0x8800ed30u);
    assert(word(state.bytes + POINTER) == 1 && state.bytes[WINDOW] == 3);
    /* In-slice pointer alias observes the earlier window store, then writes it. */
    put_word(state.bytes + POINTER, BASE + WINDOW);
    state.bytes[WINDOW] = 3;
    assert(ki_cpu_ai_selector_maintain(&state, 0, 0x20).status == KI_CPU_AI_SELECTOR_OK);
    assert(!word(state.bytes + POINTER) && state.bytes[WINDOW] == 10);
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

static void original_fixture(const char *path) {
    Fixture f;
    initialize(&f, 0, 0);
    f.memory.count = 0;
    f.ordered_draws = false;
    KiCpuAiVmRecord expected_record = {{0}};
    KiCpuAiSelectorState expected_shared = {{0}};
    uint32_t script = 0;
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
            f.context.category = value;
            seen |= 1;
        } else if (!strcmp(key, "character")) {
            assert(value < 256);
            f.context.original_character = (uint8_t)value;
            seen |= 2;
        } else if (!strcmp(key, "script")) {
            script = value;
            seen |= 4;
        } else if (!strcmp(key, "record_before")) {
            hex_bytes(first, f.record.bytes, sizeof(f.record.bytes));
            seen |= 8;
        } else if (!strcmp(key, "record_after")) {
            hex_bytes(first, expected_record.bytes, sizeof(expected_record.bytes));
            seen |= 16;
        } else if (!strcmp(key, "shared_before")) {
            hex_bytes(first, f.shared.bytes, sizeof(f.shared.bytes));
            seen |= 32;
        } else if (!strcmp(key, "shared_after")) {
            hex_bytes(first, expected_shared.bytes, sizeof(expected_shared.bytes));
            seen |= 64;
        } else if (!strcmp(key, "draw")) {
            add_draw(&f, value);
        } else if (!strcmp(key, "memory")) {
            assert(count == 3 && !(strlen(second) & 1u));
            for (size_t i = 0; i < strlen(second) / 2; ++i) {
                memory_byte(&f.memory, value + (uint32_t)i,
                            (uint8_t)((nibble(second[i * 2]) << 4) | nibble(second[i * 2 + 1])));
            }
        } else {
            assert(0 && "unknown fixture key");
        }
    }
    assert(!ferror(file));
    fclose(file);
    assert(seen == 127);
    KiCpuAiSelectorResult result = ki_cpu_ai_select(&f.context);
    assert(result.status == KI_CPU_AI_SELECTOR_OK && result.script_address == script);
    assert(!memcmp(f.record.bytes, expected_record.bytes, sizeof(f.record.bytes)));
    assert(!memcmp(f.shared.bytes, expected_shared.bytes, sizeof(f.shared.bytes)));
    assert(f.draw_index == f.draw_count);
    printf("Original selector fixture: exact record32/shared1648/script, %u draws\n", f.draw_count);
}

int main(int argc, char **argv) {
    assert(argc <= 2);
    selection_boundaries();
    unsupported_boundaries();
    maintenance_boundaries();
    if (argc == 2) {
        original_fixture(argv[1]);
    }
    puts("Bounded selector/maintenance source-boundary checks passed");
    return 0;
}
