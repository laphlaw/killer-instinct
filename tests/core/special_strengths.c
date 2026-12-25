/* Native reachability/recovery checks for previously undocumented strengths.
 * Expected IDs come from original standing command tables, not arcade timing
 * or damage oracles. Full original interactions remain separate acceptance. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum { QCF, QCB, REVERSE_QUARTER, DRAGON, CHARGE, DOUBLE_FORWARD, HALF_BACK };

typedef struct {
    unsigned character, motion, button, action;
    const char *name;
} Case;

static const Case cases[] = {
    {3, QCF, 32, 43, "jago-fireball-mp"},
    {3, QCF, 64, 44, "jago-fireball-hp"},
    {3, DRAGON, 32, 40, "jago-uppercut-mp"},
    {3, DRAGON, 64, 41, "jago-uppercut-hp"},
    {3, REVERSE_QUARTER, 128, 46, "jago-kick-lk"},
    {3, REVERSE_QUARTER, 512, 48, "jago-kick-hk"},
    {4, CHARGE, 32, 35, "orchid-charge-mp"},
    {4, CHARGE, 64, 36, "orchid-charge-hp"},
    {4, CHARGE, 256, 38, "orchid-charge-mk"},
    {4, CHARGE, 512, 39, "orchid-charge-hk"},
    {4, QCF, 32, 50, "orchid-projectile-mp"},
    {4, QCF, 64, 51, "orchid-projectile-hp"},
    {4, REVERSE_QUARTER, 32, 83, "orchid-transformation-mp"},
    {5, CHARGE, 32, 77, "thunder-charge-mp"},
    {5, CHARGE, 64, 78, "thunder-charge-hp"},
    {5, QCB, 32, 50, "thunder-reverse-mp"},
    {5, HALF_BACK, 64, 51, "thunder-half-back-hp"},
    {5, QCF, 256, 36, "thunder-projectile-mk"},
    {5, QCF, 512, 37, "thunder-projectile-hk"},
    {6, QCF, 32, 40, "glacius-projectile-mp"},
    {6, QCF, 64, 41, "glacius-projectile-hp"},
    {6, QCF, 256, 55, "glacius-teleport-mk"},
    {6, QCF, 512, 57, "glacius-teleport-hk"},
    {6, CHARGE, 32, 5, "glacius-charge-mp"},
    {6, CHARGE, 64, 23, "glacius-charge-hp"},
    {7, DOUBLE_FORWARD, 64, 71, "cinder-forward-hp"},
    {7, CHARGE, 64, 48, "cinder-long-charge-hp"},
    {7, DRAGON, 256, 1, "cinder-rising-mk"},
    {7, DRAGON, 512, 2, "cinder-rising-hk"},
    {7, HALF_BACK, 32, 33, "cinder-half-back-mp"},
    {7, HALF_BACK, 64, 42, "cinder-half-back-hp"},
    {7, DOUBLE_FORWARD, 256, 44, "cinder-forward-mk"},
    {7, DOUBLE_FORWARD, 512, 45, "cinder-forward-hk"},
    {8, QCB, 32, 54, "riptor-projectile-mp"},
    {8, QCB, 64, 55, "riptor-projectile-hp"},
    {8, CHARGE, 32, 23, "riptor-charge-mp"},
    {8, CHARGE, 64, 24, "riptor-charge-hp"},
    {8, REVERSE_QUARTER, 256, 40, "riptor-reverse-mk"},
    {8, REVERSE_QUARTER, 512, 41, "riptor-reverse-hk"},
    {8, CHARGE, 256, 50, "riptor-charge-mk"},
    {8, CHARGE, 512, 51, "riptor-charge-hk"},
    {9, DOUBLE_FORWARD, 32, 66, "spinal-forward-mp"},
    {9, DOUBLE_FORWARD, 64, 65, "spinal-forward-hp"},
};

static unsigned controls(const Case *test, unsigned tick) {
    static const unsigned directions[][5] = {{8, 10, 2}, {8, 9, 1}, {10, 8, 9},      {2, 8, 10},
                                             {1, 2},     {2, 0, 2}, {2, 10, 8, 9, 1}};
    if (tick < 100) {
        return 0;
    }
    tick -= 100;
    if (test->motion == CHARGE) {
        return tick < 60 ? 1 : tick == 60 ? 2 | test->button : 0;
    }
    unsigned length = test->motion == HALF_BACK ? 5 : 3;
    if (tick >= (length - 1) * 3 + 1) {
        return 0;
    }
    unsigned step = tick / 3;
    return directions[test->motion][step] | (step == length - 1 ? test->button : 0);
}

static void check_thunder_ground_impact(const uint8_t *bank) {
    static const unsigned strengths[] = {128, 256, 512};
    for (unsigned i = 0; i < sizeof strengths / sizeof strengths[0]; ++i) {
        const Case shot = {KI_CHARACTER_THUNDER, QCF, strengths[i], 35 + i, "phoenix"};
        KiGame game;
        assert(ki_game_reset_characters(&game, KI_CHARACTER_THUNDER, KI_CHARACTER_FULGORE));
        bool projectile_live = false;
        bool saw_impact = false;
        for (unsigned tick = 0; tick < 240; ++tick) {
            KiTickInput input = {.tick = game.simulation.tick};
            input.held[0] = tick > 106 ? 8 : controls(&shot, tick);
            input.held[1] = tick < 110 ? 2 : 0;
            assert(ki_game_step(&game, bank, &input));

            const KiEffect *projectile = &game.effects.actors[2];
            const bool live =
                projectile->type == 18 && projectile->character == KI_CHARACTER_THUNDER;
            unsigned splash = 0;
            for (unsigned particle = 0; particle < KI_PARTICLES; ++particle) {
                const KiParticle *p = &game.effects.particles[particle];
                splash += p->type == 1 && p->color == 9;
            }
            if (projectile_live && !live) {
                assert(splash > 0);
                saw_impact = true;
                break;
            }
            assert(splash == 0);
            projectile_live = live;
        }
        assert(saw_impact && !game.effects.errors);
    }
    puts("THUNDER_GROUND_IMPACT_RESULT weak/medium/strong=3 passed");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    uint8_t *bank = malloc(KI_FX_BYTES);
    FILE *file = fopen(argv[1], "rb");
    assert(file && bank && fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES);
    fclose(file);
    unsigned failures = 0;
    for (unsigned index = 0; index < sizeof(cases) / sizeof(*cases); ++index) {
        const Case *test = &cases[index];
        KiGame game;
        assert(ki_game_reset_characters(&game, test->character, KI_CHARACTER_FULGORE));
        unsigned seen = 0, error = 0, recovered = 0, normal = 0, selected = 0;
        for (unsigned tick = 0; tick < 600; ++tick) {
            KiTickInput input = {.tick = game.simulation.tick};
            input.held[0] = tick == 500 ? 16 : controls(test, tick);
            assert(ki_game_step(&game, bank, &input));
            const KiCombatState *actor = &game.combat.players[0];
            error |= actor->error | game.combat.players[1].error | game.effects.errors;
            if (tick >= 100 && tick < 200 && actor->active) {
                if (!selected) {
                    selected = actor->action;
                }
                seen |= actor->action == test->action;
            }
            if (tick == 480) {
                recovered = !actor->active && !game.simulation.fighters[0].airborne;
            }
            if (tick == 500) {
                normal = actor->active;
            }
        }
        unsigned passed = seen && !error && recovered && normal;
        failures += !passed;
        printf("SPECIAL name=%s expected=%u selected=%u seen=%u error=%u recovered=%u normal=%u "
               "passed=%u\n",
               test->name, test->action, selected, seen, error, recovered, normal, passed);
    }
    check_thunder_ground_impact(bank);
    free(bank);
    printf("SPECIAL_RESULT cases=%zu failures=%u\n", sizeof(cases) / sizeof(*cases), failures);
    return failures ? 1 : 0;
}
