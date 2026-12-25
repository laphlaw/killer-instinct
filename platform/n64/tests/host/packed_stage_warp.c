#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    unsigned stride;
    uintptr_t buffer;
} surface_t;

#define PhysicalAddr(address) (address)

enum { KI_STAGE_RAW_WORDS = 64 };

static uint64_t stage_raw_words[KI_STAGE_RAW_WORDS];
static unsigned stage_raw_count, stage_raw_pieces;
static bool stage_raw_overflow;

#include "platform/n64/src/arenas/flat/packed_stage_warp_commands.h"

static void emit_pair(KiPackedWarpLoad *load, const surface_t *source) {
    ki_packed_warp_piece(load, source, 0, 16, 19, 16, 8, 8);
    ki_packed_warp_piece(load, source, 8, 16, 13, 16, 16, 8);
}

int main(void) {
    const surface_t source = {.stride = 640, .buffer = 0x100000};
    const surface_t guard = {.stride = 128, .buffer = 0x140000};

    emit_pair(NULL, &source);
    assert(stage_raw_count == 20 && stage_raw_pieces == 2 && !stage_raw_overflow);
    const uint64_t original_strip[] = {
        UINT64_C(0xe700000000000000), UINT64_C(0xfd10013f00100000), UINT64_C(0xe800000000000000),
        UINT64_C(0xf510040000080200), UINT64_C(0xe600000000000000), UINT64_C(0xf404c0400006805c),
        UINT64_C(0xe800000000000000), UINT64_C(0xf204c0400006805c), UINT64_C(0xe401c05c00000040),
        UINT64_C(0x0260020010000400),
    };
    for (unsigned i = 0; i < sizeof original_strip / sizeof original_strip[0]; ++i) {
        assert(stage_raw_words[i] == original_strip[i]);
    }
    const uint64_t first[] = {stage_raw_words[8], stage_raw_words[9]};
    const uint64_t second[] = {stage_raw_words[18], stage_raw_words[19]};

    stage_raw_count = stage_raw_pieces = 0;
    KiPackedWarpLoad load = {0};
    emit_pair(&load, &source);
    ki_packed_warp_finish_load(&load);
    assert(stage_raw_count == 12 && stage_raw_pieces == 2 && !stage_raw_overflow);
    assert(stage_raw_words[8] == first[0] && stage_raw_words[9] == first[1]);
    assert(stage_raw_words[10] == second[0] && stage_raw_words[11] == second[1]);
    /* Bounds include both source rectangles, even when the second starts left of the first. */
    const uint64_t bounds = UINT64_C(0xf40340400007005c);
    assert(stage_raw_words[5] == bounds);
    assert(stage_raw_words[7] == (bounds ^ UINT64_C(0x0600000000000000)));

    stage_raw_count = stage_raw_pieces = 0;
    load = (KiPackedWarpLoad){0};
    ki_packed_warp_piece(&load, &source, 0, 0, 0, 0, 80, 16);
    /* More than 4 KiB jointly. */
    ki_packed_warp_piece(&load, &source, 80, 0, 80, 0, 80, 16);
    /* Different texture rows, then a different source. */
    ki_packed_warp_piece(&load, &source, 0, 16, 0, 16, 8, 8);
    ki_packed_warp_piece(&load, &guard, 8, 16, 0, 16, 8, 8);
    ki_packed_warp_finish_load(&load);
    assert(stage_raw_count == 40 && stage_raw_pieces == 4 && !stage_raw_overflow);
    assert((uint32_t)stage_raw_words[31] == guard.buffer);

    stage_raw_count = KI_STAGE_RAW_WORDS - 9;
    stage_raw_pieces = 0;
    load = (KiPackedWarpLoad){0};
    ki_packed_warp_piece(&load, &source, 0, 0, 0, 0, 8, 8);
    assert(stage_raw_overflow && stage_raw_count == KI_STAGE_RAW_WORDS - 9 && !stage_raw_pieces);
    puts("PASS packed warp grouping, rectangle order, load bounds and overflow");
    return 0;
}
