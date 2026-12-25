#ifndef FLAT_AXIS_PAYLOAD_H
#define FLAT_AXIS_PAYLOAD_H

#include <assert.h>
#include <stdint.h>
#include <string.h>

/* The recorded v58 and v60 streams predate 788f7183, which publishes the
 * arcade pair axis on flat stages too (original 039b4/058fc copy it to actor
 * 74/78). In the recorded replay P1 stays left of P2, so the only difference is
 * these five words changing from 0 to 256. Assert both values exactly, then
 * bring the in-memory copy up to date so every other byte is still compared. */
static inline void flat_axis_publication(uint8_t *prior, const uint8_t *current, unsigned tick) {
    static const struct {
        unsigned offset, first_tick;
    } words[] = {
        {1556, 1}, {1812, 1}, /* fighters[0..1].motion_axis_x */
        {2112, 2}, {2368, 2}, /* prior_fighters[0..1].motion_axis_x */
        {2408, 1},            /* simulation axis_x */
    };

    static const uint8_t unset[4] = {0}, positive[4] = {0, 1};
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i) {
        const unsigned at = words[i].offset;
        assert(!memcmp(prior + at, unset, 4));
        assert(!memcmp(current + at, tick >= words[i].first_tick ? positive : unset, 4));
        memcpy(prior + at, current + at, 4);
    }
}

#endif
