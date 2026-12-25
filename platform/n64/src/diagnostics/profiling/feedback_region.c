#include "feedback_region.h"
#include <assert.h>
#include <string.h>
unsigned ki_feedback_region_requested, ki_feedback_region_mode, ki_feedback_region_pairs,
    ki_feedback_region_rows, ki_feedback_region_added;
uint8_t ki_feedback_region_mask[240];
/* Rowpairs preserve original edge operation order; consecutive duplicates
 * have identical dependency and can be merged. Bound aborts instead of losing it. */
static uint16_t (*pairs)[2];

int ki_feedback_region_bind(void *memory, size_t bytes) {
    if (!memory || ((uintptr_t)memory & 7) || bytes < 65536 || ki_feedback_region_mode) {
        return 0;
    }
    pairs = memory;
    return 1;
}

void ki_feedback_region_release(void) {
    assert(!ki_feedback_region_mode);
    pairs = NULL;
    ki_feedback_region_requested = 0;
    ki_feedback_region_pairs = ki_feedback_region_rows = ki_feedback_region_added = 0;
    memset(ki_feedback_region_mask, 0, sizeof ki_feedback_region_mask);
}

void ki_feedback_region_begin(void) {
    assert(pairs);
    ki_feedback_region_mode = 1;
    ki_feedback_region_pairs = 0;
    ki_feedback_region_added = 0;
    memset(ki_feedback_region_mask, 0, sizeof ki_feedback_region_mask);
    for (unsigned y = 0; y <= 228; y += 6) {
        ki_feedback_region_mask[y] = 1;
    }
    ki_feedback_region_mask[239] = 1;
}

int ki_feedback_region_edge_dependency_active(unsigned src, unsigned dst) {
    if (!ki_feedback_region_mode) {
        return 0;
    }
    assert(src < 76800 && dst < 76800);
    unsigned s = src / 320, d = dst / 320;
    if (ki_feedback_region_mode == 1) {
        if (s != d && (!ki_feedback_region_pairs || pairs[ki_feedback_region_pairs - 1][0] != s ||
                       pairs[ki_feedback_region_pairs - 1][1] != d)) {
            assert(ki_feedback_region_pairs < 16384);
            pairs[ki_feedback_region_pairs][0] = s;
            pairs[ki_feedback_region_pairs++][1] = d;
        }
        return 1;
    }
    return !ki_feedback_region_mask[d];
}

void ki_feedback_region_finish(void) {
    assert(ki_feedback_region_mode == 1);
    for (unsigned n = ki_feedback_region_pairs; n--;) {
        unsigned s = pairs[n][0], d = pairs[n][1];
        if (ki_feedback_region_mask[d] && !ki_feedback_region_mask[s]) {
            ki_feedback_region_mask[s] = 1;
            ++ki_feedback_region_added;
        }
    }
    ki_feedback_region_rows = 0;
    for (unsigned y = 0; y < 240; ++y) {
        ki_feedback_region_rows += ki_feedback_region_mask[y];
    }
    ki_feedback_region_mode = 2;
}
