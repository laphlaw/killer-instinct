/* Compare every indexed choice with its original counted list, preserving
 * duplicates and low script targets. This checks selection, not feasibility
 * of the caller or execution of the selected script. */
#include "core/ai/cpu_ai_data.h"
#include "core/ai/cpu_ai_selector.h"
#include <assert.h>
#include <stdio.h>

static unsigned char ram[0x800000];

static uint32_t original(uint32_t address, unsigned width) {
    uint32_t offset = address - 0x88000000u;
    assert(offset <= sizeof ram - width);
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) {
        value |= (uint32_t)ram[offset + i] << (8 * i);
    }
    return value;
}

typedef struct {
    unsigned count, index, calls;
} Choice;

static uint32_t choose(void *opaque) {
    Choice *c = opaque;
    assert(c->calls++ == 0);
    /* Include high bits while still selecting the requested occurrence. */
    return c->count * 0x1000000u + c->index;
}

/* Walk both predicate edges. Reselection retains the current character
 * rather than mixing all eleven roots into a character's graph. */
static uint16_t seen[sizeof ram];
static uint16_t categories[41], windows[41];
static uint16_t owners[40], offsets[256], actions[256];
static unsigned records, extent, per_root[12], low_edges[4];

static void walk(unsigned id, uint32_t pc) {
    if (pc < 0x88000000u) {
        assert(pc >= 1 && pc <= 3);
        ++low_edges[pc];
        return;
    }
    unsigned index = pc - 0x88000000u, bit = 1u << (id - 1);
    assert(index < sizeof ram);
    if (seen[index] & bit) {
        return;
    }
    unsigned op = original(pc, 1);
    assert(op <= 39);
    unsigned width = 0;
    bool branch = false;
    switch (op) {
    case 0:
        width = 1;
        break;
    case 5:
    case 6:
    case 12:
    case 13:
    case 16:
    case 36:
        width = 2;
        break;
    case 1:
    case 4:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 15:
    case 25:
    case 26:
    case 35:
    case 37:
    case 38:
    case 39:
        width = 4;
        break;
    default:
        branch = true;
        width = ((pc + (op == 2 || op == 3 ? 10u : 8u)) & ~3u) - pc;
    }
    if (!seen[index]) {
        ++records;
        extent += width;
        for (unsigned j = 0; j < width; ++j) {
            uint8_t value;
            assert(ki_cpu_ai_data_read_byte(NULL, pc + j, &value));
            assert(value == original(pc + j, 1));
        }
    }
    seen[index] |= bit;
    ++per_root[id];
    if (!owners[op]) {
        printf("witness %u %u %08x\n", op, id, pc);
    }
    owners[op] |= bit;
    if (!op) {
        /* F29C and F368 can inspect the byte after a terminal opcode,
         * including the shared category 40 program. */
        uint8_t following;
        if (!ki_cpu_ai_data_read_byte(NULL, pc + 1, &following)) {
            fprintf(stderr, "missing terminal lookahead %08x\n", pc + 1);
            assert(false);
        }
        assert(following == original(pc + 1, 1));
        return;
    }
    unsigned arg = original(pc + 1, 1);
    if (op == 2 || op == 3) {
        offsets[arg] |= bit;
    }
    if (op == 6 || op == 12) {
        actions[arg] |= bit;
    }
    if (op == 7) {
        unsigned next = original(pc + 2, 1);
        assert(next == 5);
        windows[next] |= bit;
    }
    if (op == 13) {
        assert(arg == 3 || arg == 5 || arg == 18 || arg == 19);
        categories[arg] |= bit;
        if (arg == 40) {
            walk(id, 0x88034f34u);
        } else {
            unsigned root = original(0x88033d9cu + 4 * id, 4);
            unsigned list = original(root + 4 * arg, 4);
            for (unsigned i = 0; i < original(list, 2); ++i) {
                walk(id, original(list + 4 + 4 * i, 4));
            }
        }
        return;
    }
    if (branch) {
        walk(id, original(pc + width - 4, 4));
    }
    if (op != 23 && op != 30) {
        walk(id, pc + width);
    }
}

static void report(const char *name, const uint16_t *values, unsigned count) {
    printf("%s", name);
    for (unsigned i = 0; i < count; ++i) {
        if (values[i]) {
            printf(" %u=%03x", i, values[i]);
        }
    }
    puts("");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(ram, 1, sizeof ram, f) == sizeof ram);
    assert(fgetc(f) == EOF && !ferror(f) && !fclose(f));
    unsigned total = 0, low = 0;
    for (unsigned id = 1; id <= 11; ++id) {
        uint32_t root = original(0x88033d9cu + 4 * id, 4);
        for (unsigned category = 1; category <= 40; ++category) {
            bool common = category == 40;
            uint32_t list = common ? 0 : original(root + 4 * category, 4);
            unsigned count = common ? 1 : original(list, 2);
            assert(count && count <= 16);
            for (unsigned i = 0; i < count; ++i) {
                KiCpuAiVmRecord record = {0};
                KiCpuAiSelectorState state = {0};
                Choice choice = {count, i, 0};
                KiCpuAiSelectorContext ctx = {.record = &record,
                                              .shared = &state,
                                              .original_character = id,
                                              .category = category,
                                              .read_byte = ki_cpu_ai_data_read_byte,
                                              .random = choose,
                                              .random_context = &choice};
                KiCpuAiSelectorResult result = ki_cpu_ai_select(&ctx);
                uint32_t expected = common ? 0x88034f34u : original(list + 4 + 4 * i, 4);
                assert(result.status == KI_CPU_AI_SELECTOR_OK && result.script_address == expected);
                assert(record.bytes[0x18] == category && !record.bytes[0x19] &&
                       record.bytes[0x1a] == category);
                assert(choice.calls == !common);
                walk(id, expected);
                if (!common) {
                    ++total;
                    low += expected < 0x88000000u;
                    if (category >= 3) {
                        assert(state.bytes[category * 32 + 2 * i + 1] == 0x1c);
                    }
                }
            }
        }
    }
    assert(total == 1269 && low == 3);
    printf("11 roots, 429 list references, %u occurrences, %u low targets, shared bypass passed\n",
           total, low);
    printf("records=%u bytes=%u low=%u/%u/%u\n", records, extent, low_edges[1], low_edges[2],
           low_edges[3]);
    for (unsigned id = 1; id <= 11; ++id) {
        printf(" %u=%u", id, per_root[id]);
    }
    puts("");
    report("ops", owners, 40);
    report("categories", categories, 41);
    report("windows", windows, 41);
    report("offsets", offsets, 256);
    report("actions", actions, 256);
    assert(records == 4007 && extent == 14007);
    for (unsigned i = 0; i < 256; ++i) {
        if (offsets[i]) {
            assert(i == 0x2c || i == 0x55 || i == 0x5f || i == 0x95 || i == 0xbb);
        }
    }
    assert(owners[24] == (1u << 10) && owners[27] == (1u << 1));
    assert(owners[39] == 0x7ff);
    for (unsigned i = 0; i < 40; ++i) {
        bool absent = i == 19 || i == 20 || i == 22 || i == 25 || i == 33 || i == 34;
        assert((owners[i] == 0) == absent);
    }
    assert(low_edges[1] == 2 && low_edges[2] == 1 && low_edges[3] == 2);
    return 0;
}
