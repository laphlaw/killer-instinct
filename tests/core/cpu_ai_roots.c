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
    return 0;
}
