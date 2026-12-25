#include "platform/n64/src/arenas/arena_catalog.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const unsigned ids[] = {0, 3, 15, 10, 12, 14, 1, 11},
                   divisors[] = {380, 280, 310, 220, 160, 230, 220, 400};
    const char *paths[] = {"/gym/cache.bin",    "/glacius/cache.bin", "/catwalk/cache.bin",
                           "/temple/cache.bin", "/factory/cache.bin", "/lava/cache.bin",
                           "/castle/cache.bin", "/statue/cache.bin"};
    const uint8_t music[][4] = {{10, 11, 11, 12}, {1, 2, 2, 3},     {70, 71, 71, 73},
                                {30, 31, 31, 32}, {18, 19, 19, 29}, {24, 25, 25, 26},
                                {39, 40, 40, 43}, {30, 31, 31, 32}};
    unsigned comparisons = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const KiArenaSpec *a = ki_arena_spec(ids[i]);
        assert(a && a->id == ids[i] && a->divisor == divisors[i] && a->frames == 100 &&
               a->maps == 99 && !strcmp(a->path, paths[i]) && !memcmp(a->music, music[i], 4));
        for (uint32_t sample = 0; sample < 65536; ++sample) {
            uint32_t bits = sample * 65537u;
            int32_t camera;
            memcpy(&camera, &bits, 4);
            int32_t old = camera / (int32_t)divisors[i];
            unsigned expected = old < 0 ? 0 : old > 792 ? 792 : (unsigned)old;
            assert(ki_arena_scroll(a, camera) == expected);
            ++comparisons;
        }
        const int32_t edges[] = {INT32_MIN,
                                 -(int32_t)divisors[i],
                                 -1,
                                 0,
                                 (int32_t)divisors[i] - 1,
                                 (int32_t)divisors[i],
                                 791 * (int32_t)divisors[i] + (int32_t)divisors[i] - 1,
                                 792 * (int32_t)divisors[i],
                                 793 * (int32_t)divisors[i],
                                 INT32_MAX};
        for (unsigned j = 0; j < sizeof edges / sizeof *edges; ++j) {
            int32_t old = edges[j] / (int32_t)divisors[i];
            unsigned expected = old < 0 ? 0 : old > 792 ? 792 : (unsigned)old;
            assert(ki_arena_scroll(a, edges[j]) == expected);
            ++comparisons;
        }
    }
    /* Variable-stage camera arithmetic is exercised by variable-catalog-host.c. */
    const unsigned variable[] = {2, 4, 13};
    for (unsigned i = 0; i < sizeof variable / sizeof *variable; ++i) {
        assert(ki_arena_spec(variable[i]));
    }
    const unsigned rejected[] = {5, 6, 7, 8, 9, 16, 20, ~0u};
    for (unsigned i = 0; i < sizeof rejected / sizeof *rejected; ++i) {
        assert(!ki_arena_spec(rejected[i]));
    }
    printf("CATALOG_CHECK passed=1 fixed_arenas=8 variable_arenas=3 camera_comparisons=%u "
           "unknown_rejections=8 existing0and3_unchanged=1\n",
           comparisons);
}
