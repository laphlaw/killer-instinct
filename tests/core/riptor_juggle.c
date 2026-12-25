/* Original Riptor ender/juggle shots store the scale high bytes at actor59/5B. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    /* Original ender57/103 shots58–60/104–106 begin SB actor59=24.
     * Execute their real scripts through normal projectile initialization. */
    for (unsigned owner = 0; owner < 2; ++owner) {
        for (unsigned powered = 0; powered < 2; ++powered) {
            for (unsigned shot = 0; shot < 3; ++shot) {
                KiGame g;
                assert(
                    ki_game_reset_characters(&g, owner ? KI_CHARACTER_FULGORE : KI_CHARACTER_RIPTOR,
                                             owner ? KI_CHARACTER_RIPTOR : KI_CHARACTER_FULGORE));
                KiEffect *e = &g.effects.actors[2];
                *e = (KiEffect){.type = 19,
                                .character = KI_CHARACTER_RIPTOR,
                                .owner = owner,
                                .script = (powered ? 104 : 58) + shot,
                                .offset_y = 55,
                                .speed = 1536,
                                .stretch_x = 0x1025};
                ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
                assert(e->type == 18 && !g.effects.errors);
                assert(e->stretch_x == 0x1825);
                assert(e->attack_slot && g.combat.attacks[e->attack_slot - 1].owner == 2);
                assert(e->kind == 1 && e->combo_class == 8);
                size_t n = ki_game_save(&g, NULL, 0);
                void *blob = malloc(n);
                assert(blob);
                assert(ki_game_save(&g, blob, n) == n);
                KiGame restored;
                assert(ki_game_load(&restored, blob, n));
                assert(restored.effects.actors[2].stretch_x == 0x1825);
                assert(ki_game_hash(&g) == ki_game_hash(&restored));
                free(blob);
            }
        }
    }
    for (unsigned owner = 0; owner < 2; ++owner) {
        for (unsigned triple = 0; triple < 2; ++triple) {
            KiGame g;
            assert(ki_game_reset_characters(&g, owner ? KI_CHARACTER_FULGORE : KI_CHARACTER_RIPTOR,
                                            owner ? KI_CHARACTER_RIPTOR : KI_CHARACTER_FULGORE));
            KiEffect *e = &g.effects.actors[2];
            *e = (KiEffect){.type = 18,
                            .character = KI_CHARACTER_RIPTOR,
                            .owner = owner,
                            .pc = triple ? 0x88071672u : 0x88071542u,
                            .group = 23,
                            .flags = 4,
                            .facing = owner ? -1 : 1,
                            .x = g.simulation.fighters[owner].x_q8,
                            .z = 68608,
                            .y = 81 * 256,
                            .shadow_height = 81 * 256,
                            .stretch_y = 0x1025};
            ki_combat_projectile_tick(&g.combat, NULL, &g.effects, &g.simulation, 2);
            assert(e->type == 18 && !g.effects.errors);
            assert(e->stretch_y == 0x1825); /* SB preserves the neighboring low byte. */
            assert(e->attack_slot && g.combat.attacks[e->attack_slot - 1].owner == 2);
            size_t n = ki_game_save(&g, NULL, 0);
            void *blob = malloc(n);
            assert(blob);
            assert(ki_game_save(&g, blob, n) == n);
            KiGame restored;
            assert(ki_game_load(&restored, blob, n));
            assert(restored.effects.actors[2].stretch_y == 0x1825);
            assert(ki_game_hash(&g) == ki_game_hash(&restored));
            free(blob);
        }
    }
    puts("RIPTOR_JUGGLE_PASS ender_six_scripts single_triple_both_owners preserved_low_byte "
         "attack_slot codec");
}
