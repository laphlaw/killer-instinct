#include "core/effects/effects.h"
#include "core/stages.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>

/* Compare all anatomy rows with the bank's source address map, including
 * the Eyedol row whose three bytes occupy two separate bank spans. */
static void check_anatomy(const uint8_t *bank) {
    for (unsigned character = 0; character < KI_CHARACTER_COUNT; ++character) {
        KiSimulation s = {0};
        s.fighters[0].character = character;
        for (unsigned row = 0; row < 17; ++row) {
            KiEffectsState effects;
            ki_effects_reset(&effects);
            uint8_t hit[32] = {[9] = row, [11] = 1};
            ki_effects_spawn(&effects, bank, &s, 1, 0, 1, hit, false);
            const KiEffect *e = &effects.actors[2];
            assert(!effects.errors && e->type == 16);
            uint8_t actual[] = {(uint8_t)e->offset_x, e->offset_y, e->palette};
            unsigned base = ki_effect_anatomy_sources[ki_character_original(character)];
            for (unsigned j = 0; j < 3; ++j) {
                unsigned matches = 0;
                for (unsigned k = 0;
                     k < sizeof ki_effect_source_spans / sizeof ki_effect_source_spans[0]; ++k) {
                    const KiEffectSourceSpan *span = &ki_effect_source_spans[k];
                    unsigned delta = base + 3 * row + j - span->source;
                    if (delta < span->bytes) {
                        assert(actual[j] == bank[span->offset + delta]);
                        ++matches;
                    }
                }
                assert(matches);
            }
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    static uint8_t bank[KI_FX_BYTES];
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank);
    fclose(file);
    check_anatomy(bank);
    for (unsigned victim = 0; victim < 2; ++victim) {
        KiSimulation fight = {0};
        KiEffectsState effects;
        uint8_t hit[32] = {[9] = 1, [11] = 1};
        KiFighter projectile = {.depth_q8 = victim ? 15 : -15};
        ki_effects_reset(&effects);
        ki_effects_spawn_from(&effects, bank, &fight, 1 - victim, victim, 1,
                              (uint8_t[32]){[25] = 16}, true, &projectile);
        assert(effects.actors[2].type == 20 && effects.actors[2].z == 68608 + projectile.depth_q8);
        fight.fighters[victim].character = KI_CHARACTER_SPINAL;
        fight.fighters[1 - victim].character = KI_CHARACTER_RIPTOR;
        ki_effects_reset(&effects);
        ki_effects_spawn(&effects, bank, &fight, 1 - victim, victim, 1, hit, false);
        assert(effects.actors[2].type == 16);
        ki_effects_tick(&effects, bank, &fight);
        assert(!effects.actors[2].type && !effects.actors[3].type);
        assert(effects.random_clock == 3u * 0x9e3779b9u);

        ki_effects_spawn(&effects, bank, &fight, victim, 1 - victim, 1, hit, false);
        ki_effects_tick(&effects, bank, &fight);
        assert(effects.actors[3].type == 17 && effects.actors[3].palette == 72);
    }
    for (unsigned victim = 0; victim < 2; ++victim) {
        KiSimulation s = {.stage = 7, .axis_x = 154, .axis_z = -205};
        s.fighters[0] = (KiFighter){.character = KI_CHARACTER_COMBO,
                                    .x_q8 = -30000,
                                    .depth_q8 = 40000,
                                    .elevation_q8 = 3000};
        s.fighters[1] = (KiFighter){.character = KI_CHARACTER_COMBO,
                                    .x_q8 = 22000,
                                    .depth_q8 = -36000,
                                    .elevation_q8 = 5000};
        KiEffectsState fx;
        ki_effects_reset(&fx);
        const unsigned attacker = 1 - victim;
        uint8_t response[32] = {[9] = 1, [11] = 1, [25] = 16, [26] = 10};
        ki_effects_spawn_from(&fx, bank, &s, attacker, victim, 1, response, false,
                              &s.fighters[attacker]);
        int sign = victim ? -1 : 1;
        assert(fx.actors[2].dx == sign * s.axis_x && fx.actors[2].dz == sign * s.axis_z);
        assert(fx.actors[3].dx == -sign * s.axis_x && fx.actors[3].dz == -sign * s.axis_z);
        assert(fx.actors[3].z == 68608 + s.fighters[attacker].depth_q8);
        fx.actors[2].count = 1;
        fx.actors[2].offset_x = 16;
        /* Allocate the child in an already-visited slot to sample its birth. */
        fx.actors[4] = fx.actors[2];
        fx.actors[2] = (KiEffect){0};
        ki_effects_tick(&fx, bank, &s);
        assert(fx.actors[2].type == 17);
        assert(fx.actors[2].x == s.fighters[victim].x_q8 + sign * 16 * s.axis_x);
        assert(fx.actors[2].z == 68608 + s.fighters[victim].depth_q8 + sign * 16 * s.axis_z);
        assert(!fx.errors);

        KiEffect *blood = &fx.actors[2];
        assert(blood->dx == (victim ? 124 : -123) && blood->dz == (victim ? 223 : -222));
        s.prior_fighters[0].projection_scale = 4000;
        s.prior_fighters[1].projection_scale = 4400;
        blood->x = 25334;
        blood->z = 68023;
        blood->y = 1465;
        blood->vy = 953;
        blood->gravity = 80;
        blood->speed = 655;
        blood->dx = 116;
        blood->dz = -226;
        blood->scale = 4375;
        blood->timer = 512;
        ki_effects_tick(&fx, bank, &s);
        /* Original Chicago Rooftop slot 7 between clocks 321 and 322, mirrored X/Z.
         * A scale of 4375 is behind the retained-fighter threshold of 4462. */
        assert(blood->x == 25631 && blood->z == 67445);
        assert(blood->y == 2338 && blood->vy == 873 && blood->speed == 647);
        assert(blood->shadow_height == 2338);
        assert(fx.order[27] == 2);

        blood->z = 262144;
        blood->y = 0;
        blood->vy = -512;
        blood->gravity = 0;
        blood->pc = 0x208;
        blood->timer = 0;
        ki_effects_tick(&fx, bank, &s);
        assert(blood->type == 17 && blood->y == -512 && blood->vy == -512);
        assert(blood->shadow_height == 16776704);
        assert(blood->frame == 15 && blood->pc == 0x208);
        KiSimulation castle = {.stage = KI1_STAGE_CASTLE_INTERIOR};
        KiEffectsState steps;
        ki_effects_reset(&steps);
        steps.actors[2] = (KiEffect){.type = 17,
                                     .x = -0x6600,
                                     .z = 68608,
                                     .y = 1200,
                                     .vy = -80,
                                     .timer = 512,
                                     .speed = 256,
                                     .dx = 256};
        ki_effects_tick(&steps, bank, &castle);
        assert(steps.actors[2].shadow_height == 96 && steps.actors[2].x == -0x6500);
        ki_effects_tick(&steps, bank, &castle);
        assert(steps.actors[2].shadow_height == 1040);

        KiSimulation canyon = {.stage = KI1_STAGE_CANYON};
        ki_effects_reset(&steps);
        steps.actors[2] = (KiEffect){
            .type = 17, .z = 68608, .y = 80, .vy = -80, .timer = 768, .speed = 256, .dx = 256};
        ki_effects_tick(&steps, bank, &canyon);
        assert(steps.actors[2].shadow_height == 8192 && steps.actors[2].speed == 248);
        ki_effects_tick(&steps, bank, &canyon);
        assert(steps.actors[2].y == -80 && steps.actors[2].vy == -80);
        assert(steps.actors[2].shadow_height == 8192 && steps.actors[2].x == 504);

        ki_effects_reset(&fx);
        KiFighter *fighter = &s.fighters[victim];
        fighter->motion_axis_x = 154;
        fighter->motion_axis_z = -205;
        fighter->impact_impulse_q8 = 512;
        fighter->impact_axis_x = -154;
        fighter->impact_axis_z = 205;
        fx.status[victim] = (KiHitStatus){.ticks = 4, .height = 7};
        ki_effects_status_tick(&fx, bank, &s, victim);
        const KiEffect *status = &fx.actors[2];
        assert(status->type == 26);
        assert(status->x == fighter->x_q8 - 308 && status->z == 68608 + fighter->depth_q8 + 410);
        assert(status->dx == -sign * 154 && status->dz == sign * 205);
        assert(status->y == fighter->elevation_q8 + 7 * 256);

        /* Clocked Desert recoil shifts the signed product in arcade
         * coordinates before mirroring both horizontal axes. */
        ki_effects_reset(&fx);
        s.stage = KI1_STAGE_DESERT_ROOFTOP;
        s.mirror_depth = true;
        fighter->impact_impulse_q8 = 513;
        fx.status[victim] = (KiHitStatus){.ticks = 4, .height = 7};
        ki_effects_status_tick(&fx, bank, &s, victim);
        assert(status->type == 26 && status->x == fighter->x_q8 - 308);
        assert(status->z == 68608 + fighter->depth_q8 + 411);
    }
}
