#include "core/effects/effects.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>

int main(void) {
    static uint8_t bank[KI_FX_BYTES];
    static KiEffectsState baseline, displaced;
    static KiSimulation center, rooftop;
    const unsigned counts[2] = {1, 1};
    const bool hidden[2] = {false, false};

    /* 05744–0575c applies the same orbit to each owner's own X and Z. */
    for (unsigned i = 0; i < 64; ++i) {
        bank[KI_FX_COSINES + i] = 255 - 4 * i;
    }

    rooftop.stage = 7;
    rooftop.fighters[0].x_q8 = -32768;
    rooftop.fighters[0].depth_q8 = 20480;
    rooftop.fighters[1].x_q8 = 45056;
    rooftop.fighters[1].depth_q8 = -28672;
    for (unsigned owner = 0; owner < 2; ++owner) {
        ki_effects_resource_spawn(&baseline, &center, owner, 1);
        ki_effects_resource_spawn(&displaced, &rooftop, owner, 1);
    }
    for (unsigned tick = 0; tick < 128; ++tick) {
        center.tick = rooftop.tick = tick;
        ki_effects_resource_tick(&baseline, bank, &center, counts, hidden);
        ki_effects_resource_tick(&displaced, bank, &rooftop, counts, hidden);
        for (unsigned owner = 0; owner < 2; ++owner) {
            const KiParticle *flat = &baseline.particles[owner];
            const KiParticle *roof = &displaced.particles[owner];
            assert(roof->type == 3 && roof->resource_owner == owner);
            assert(roof->x - flat->x == rooftop.fighters[owner].x_q8);
            assert(roof->z - flat->z == rooftop.fighters[owner].depth_q8);
            assert(roof->y == flat->y && roof->phase == flat->phase);
        }
    }
}
