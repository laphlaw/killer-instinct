/* Historical scalar source versus current production fast path. The host build
 * enables the production hook that emulates N64 big-endian word/lane access;
 * actual R4300 execution and whole-selection timing are separate checks. */
#include "runtime/selection_art.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void fast_background(const KiSelectionArt *, uint16_t *);

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long length = ftell(f);
    assert(length > 0);
    size_t bytes = (size_t)length;
    rewind(f);
    uint8_t *asset = malloc(bytes);
    assert(asset && fread(asset, 1, bytes, f) == bytes);
    fclose(f);
    unsigned cases = 0, fast_cases = 0;
    for (unsigned synthetic = 0; synthetic < 2; ++synthetic) {
        for (unsigned source_alignment = 0; source_alignment < 4; ++source_alignment) {
            for (unsigned destination_alignment = 0; destination_alignment < 4;
                 destination_alignment += 2) {
                uint8_t *source = malloc(bytes + 32), *expected = malloc(153600 + 32),
                        *actual = malloc(153600 + 32);
                assert(source && expected && actual);
                assert(!(((uintptr_t)source | (uintptr_t)expected | (uintptr_t)actual) & 3));
                memcpy(source + 16 + source_alignment, asset, bytes);
                if (synthetic) {
                    for (unsigned i = 0; i < 76800; ++i) {
                        /* Odd multiplier visits all65536 uint16 values before repeating. */
                        unsigned color = (i * 40503 + 17) & 65535;
                        source[16 + source_alignment + 72 + 2 * i] = (uint8_t)color;
                        source[16 + source_alignment + 72 + 2 * i + 1] = (uint8_t)(color >> 8);
                    }
                }
                KiSelectionArt art;
                assert(ki_selection_art_init(&art, source + 16 + source_alignment, bytes));
                memset(expected, 0xa5, 153600 + 32);
                memset(actual, 0xa5, 153600 + 32);
                ki_selection_art_background(&art,
                                            (uint16_t *)(expected + 16 + destination_alignment));
                fast_background(&art, (uint16_t *)(actual + 16 + destination_alignment));
                assert(!memcmp(expected, actual, 153600 + 32));
                for (unsigned i = 0; i < 16 + destination_alignment; ++i) {
                    assert(actual[i] == 0xa5);
                }
                for (unsigned i = 16 + destination_alignment + 153600; i < 153600 + 32; ++i) {
                    assert(actual[i] == 0xa5);
                }
                if (!(((uintptr_t)(art.bytes + 72) |
                       (uintptr_t)(actual + 16 + destination_alignment)) &
                      3)) {
                    ++fast_cases;
                }
                free(source);
                free(expected);
                free(actual);
                ++cases;
            }
        }
    }
    free(asset);
    printf(
        "BACKGROUND_COMPLETE passed=1 cases=%u pixels=%u aligned_fast_cases=%u fallback_cases=%u "
        "synthetic_all65536_colors=1 source_alignments=4 destination_alignments=2\n",
        cases, cases * 76800, fast_cases, cases - fast_cases);
    return 0;
}
