#include "core/effects/effects.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>

static unsigned next_draw(void *context) {
    unsigned *draw = context;
    return (*draw)++;
}

int main(void) {
    static uint8_t bank[KI_FX_BYTES];
    static KiEffectsState effects;
    KiSimulation scene = {0};

    /* One burst with opposite signed random offsets and a native drift. */
    uint8_t *def = bank + KI_FX_PARTICLE_DEFS + 7 * 6;
    def[0] = 5;
    def[3] = 1;
    def[5] = 10;
    for (unsigned mirrored = 0; mirrored < 2; ++mirrored) {
        ki_effects_reset(&effects);
        unsigned draw = 126;
        ki_effects_particle_burst(&effects, bank, 0, 0, 68608, 0, 0, 2, -3, mirrored, next_draw,
                                  &draw);
        assert(draw == 129);
        assert(effects.particles[0].vx == (mirrored ? 7 : -3));
        assert(effects.particles[0].vz == -3);
    }

    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        scene.stage = stage;
        ki_effects_reset(&effects);

        /* Both particles are within the original square floor boundary. */
        effects.particles[0] = (KiParticle){.type = 2, .life = 19, .z = 110592, .vy = 512};
        effects.particles[1] =
            (KiParticle){.type = 1, .life = 19, .z = 110592, .vx = -3, .vz = 256, .vy = -512};
        /* This particle is beyond the roof and should fall through height zero. */
        effects.particles[2] = (KiParticle){.type = 1, .life = 19, .z = 262144, .vy = -512};

        ki_effects_tick(&effects, bank, &scene);
        assert(effects.particles[0].z == 110592 && effects.particles[0].y == 512);
        assert(effects.particles[1].z == 110720 && effects.particles[1].y == 0);
        assert(effects.particles[1].vy == 256);
        assert(effects.particles[1].vx == -1);
        assert(effects.particles[2].z == 262144 && effects.particles[2].y == -512);
        assert(effects.particles[2].vy == -512);
    }

    /* A Canyon deck one eighth of a unit below zero only catches
     * particles within its half-open depth interval. */
    scene.stage = KI1_STAGE_CANYON;
    for (unsigned i = 0; i < sizeof scene.stage_mesh.node / sizeof scene.stage_mesh.node[0]; ++i) {
        scene.stage_mesh.node[i][1] = 2.875f;
    }
    ki_effects_reset(&effects);
    const int depth[] = {208 * 256 - 1, 208 * 256, 315 * 256 - 1, 315 * 256};
    for (unsigned i = 0; i < 4; ++i) {
        effects.particles[i] =
            (KiParticle){.type = 1, .life = 19, .z = depth[i], .y = -8192, .vy = -512};
    }
    effects.particles[4] =
        (KiParticle){.type = 1, .life = 19, .z = depth[0], .y = -0x40000, .vy = -1};
    ki_effects_tick(&effects, bank, &scene);
    for (unsigned i = 0; i < 4; ++i) {
        bool on_deck = i == 1 || i == 2;
        assert(effects.particles[i].y == (on_deck ? -8192 : -8704));
        assert(effects.particles[i].vy == (on_deck ? 256 : -512));
    }
    assert(!effects.particles[4].type);

    scene.stage = 3;
    ki_effects_reset(&effects);
    effects.particles[0] = (KiParticle){.type = 2, .life = 19, .z = 110592, .vy = -512};
    ki_effects_tick(&effects, bank, &scene);
    assert(effects.particles[0].z == 0x18000 && effects.particles[0].y == 0);
    assert(effects.particles[0].vy == 256);
}
