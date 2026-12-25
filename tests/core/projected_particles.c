#include "core/effects/effects.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>

int main(void) {
    static uint8_t bank[KI_FX_BYTES];
    static KiEffectsState effects;
    KiSimulation scene = {0};

    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        scene.stage = stage;
        ki_effects_reset(&effects);

        /* Both particles are within the original square floor boundary. */
        effects.particles[0] = (KiParticle){.type = 2, .life = 19, .z = 110592, .vy = 512};
        effects.particles[1] =
            (KiParticle){.type = 1, .life = 19, .z = 110592, .vz = 256, .vy = -512};
        /* This particle is beyond the roof and should fall through height zero. */
        effects.particles[2] = (KiParticle){.type = 1, .life = 19, .z = 262144, .vy = -512};

        ki_effects_tick(&effects, bank, &scene);
        assert(effects.particles[0].z == 110592 && effects.particles[0].y == 512);
        assert(effects.particles[1].z == 110720 && effects.particles[1].y == 0);
        assert(effects.particles[1].vy == 256);
        assert(effects.particles[2].z == 262144 && effects.particles[2].y == -512);
        assert(effects.particles[2].vy == -512);
    }

    scene.stage = 3;
    ki_effects_reset(&effects);
    effects.particles[0] = (KiParticle){.type = 2, .life = 19, .z = 110592, .vy = -512};
    ki_effects_tick(&effects, bank, &scene);
    assert(effects.particles[0].z == 0x18000 && effects.particles[0].y == 0);
    assert(effects.particles[0].vy == 256);
}
