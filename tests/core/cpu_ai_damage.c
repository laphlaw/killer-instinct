#include "core/ai/cpu_ai_damage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned slot, range, cpu3, cpu7, level, danger, adjustment;
    uint32_t special;
    unsigned calls, fail_at;
} Fixture;

static bool read_owner(void *context, uint32_t address, unsigned width, uint32_t *value) {
    Fixture *f = context;
    if (++f->calls == f->fail_at) {
        return false;
    }
    if (address == 0x88030002u) {
        *value = f->range;
        assert(width == 1);
    } else if (address == 0x8808f5f3u) {
        *value = f->cpu3;
        assert(width == 1);
    } else if (address == 0x8808f5f7u) {
        *value = f->cpu7;
        assert(width == 1);
    } else if (address == 0x8808dc2cu) {
        *value = f->level;
        assert(width == 1);
    } else if (address == 0x8808dc2eu) {
        *value = f->adjustment;
        assert(width == 1);
    } else if (address == 0x88088578u) {
        *value = f->special;
        assert(width == 4);
    } else {
        assert(address == (f->slot ? 0x8808bce4u : 0x8808bde4u) && width == 1);
        *value = f->danger;
    }
    return true;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "r");
    assert(file);
    unsigned count = 0;
    for (;;) {
        Fixture f = {0};
        uint32_t base, remainder, expected;
        unsigned reads;
        int n = fscanf(file, "%u %x %u %x %u %u %u %u %x %u %x %u", &f.slot, &base, &f.range,
                       &remainder, &f.cpu3, &f.cpu7, &f.level, &f.danger, &f.special, &f.adjustment,
                       &expected, &reads);
        if (n == EOF) {
            break;
        }
        assert(n == 12 && reads <= 12);
        uint32_t addresses[12];
        unsigned widths[12];
        for (unsigned i = 0; i < reads; ++i) {
            assert(fscanf(file, "%x %u", &addresses[i], &widths[i]) == 2);
        }
        KiCpuAiDamageContext ctx = {.victim_actor = 0x8808bc00u + f.slot * 256u,
                                    .response_address = 0x88030000u,
                                    .base_word = base,
                                    .random_remainder_word = remainder,
                                    .read = read_owner,
                                    .read_context = &f};
        KiCpuAiDamageResult r = ki_cpu_ai_damage_prefix(&ctx);
        assert(r.complete && r.source_address == 0x88009a6cu && !r.read_address &&
               r.raw_a2 == expected);
        assert(r.read_count == reads && f.calls == reads);
        for (unsigned i = 0; i < reads; ++i) {
            assert(r.reads[i].address == addresses[i] && r.reads[i].width == widths[i]);
        }
        /* Every reached absent read must stop at that exact source load. */
        for (unsigned i = 0; i < reads; ++i) {
            f.calls = 0;
            f.fail_at = i + 1;
            KiCpuAiDamageResult missing = ki_cpu_ai_damage_prefix(&ctx);
            assert(!missing.complete && missing.read_count == i + 1 && f.calls == i + 1);
            assert(missing.read_address == addresses[i] &&
                   missing.source_address == r.reads[i].source_address);
        }
        ++count;
    }
    assert(feof(file) && !ferror(file) && !fclose(file) && count >= 5000);
    assert(!ki_cpu_ai_damage_prefix(NULL).complete);
    KiCpuAiDamageContext bad = {.victim_actor = 0};
    assert(!ki_cpu_ai_damage_prefix(&bad).complete);
    printf("PASS damage prefix %u original-word cases/read widths/order/partial stops; supplied "
           "HI, no live collision/Count\n",
           count);
    return 0;
}
