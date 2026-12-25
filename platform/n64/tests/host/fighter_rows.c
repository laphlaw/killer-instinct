#include "platform/n64/src/io/fighter_rows.h"
#include <assert.h>

int main(void) {
    /* Two spans, including an empty row, a second run and negative deltas. */
    uint8_t packed[] = {
        0, 2,  0,  3, 0, 3,   0, 1, 0,   12, 0,  13, 0,  18, 2,  0,  1,
        6, 16, 32, 3, 1, 254, 2, 1, 255, 99, 10, 12, 14, 88, 16, 77,
    };
    const uint8_t original[] = {99, 10, 6, 3, 2, 10, 12, 16, 1, 1, 14, 1, 88, 5, 32, 1, 1, 16, 77};
    uint8_t out[sizeof original];
    assert(ki_restore_body_rows(out, sizeof out, packed, sizeof packed));
    assert(!memcmp(out, original, sizeof out));
    for (unsigned i = 0; i < sizeof packed; ++i) {
        assert(!ki_restore_body_rows(out, sizeof out, packed, i));
    }
    packed[11] = 11;
    assert(!ki_restore_body_rows(out, sizeof out, packed, sizeof packed));
    packed[11] = 13;
    packed[23] = 250;
    assert(!ki_restore_body_rows(out, sizeof out, packed, sizeof packed));
    return 0;
}
