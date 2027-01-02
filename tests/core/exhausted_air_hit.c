/* Original09cfc..09d24 and09f5c/09f88->0a074: underflow of air response20.
 * Caller-conditioned contacts; the actual user recording is a separate oracle. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

int main(void) {
    unsigned cases = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned bar = 0; bar < 2; ++bar) {
            for (unsigned elevated = 0; elevated < 2; ++elevated) {
                for (unsigned empty = 0; empty < 2; ++empty) {
                    for (unsigned stun = 0; stun < 2; ++stun) {
                        KiGame g;
                        assert(ki_game_reset_characters(&g, slot ? 1 : 5, slot ? 5 : 1));
                        unsigned v = 1 - slot;
                        KiFighter *a = &g.simulation.fighters[slot], *b = &g.simulation.fighters[v];
                        a->elevation_q8 = a->shadow_height_q8 = 4096;
                        a->velocity_y_q8 = 1536;
                        b->elevation_q8 = b->shadow_height_q8 = elevated ? 8192 : 0;
                        b->velocity_y_q8 = elevated ? 1068 : 0;
                        b->impact_impulse_q8 = 777;
                        g.combat.players[slot].flags = 4;
                        g.combat.vitals[v].life_q8 = empty ? 0 : 30720;
                        g.combat.vitals[v].second_bar = bar;
                        g.combat.commands[v].stun = stun ? 105 : 0;
                        uint8_t response[2] = {0};
                        KiCombatHooks hooks = {.contact_response = response};
                        apply_hit(&g.combat, &hooks, &g.simulation, slot, 82, NULL);
                        assert(response[0] == elevated &&
                               response[1] == (elevated ? empty ? 0xf0 : 20 : 0));
                        assert(g.combat.hit_event.damage_q8 > 0);
                        if (empty && elevated) {
                            assert(g.combat.players[v].reaction == 19);
                            assert(b->velocity_y_q8 == 1792 && b->gravity == 128);
                            assert(b->impact_speed_q8 == 1280 && b->impact_decay_q8 == 16);
                            assert(b->impact_impulse_q8 ==
                                   777); /* F0 skips ordinary0a0d0's7E store. */
                        } else if (elevated) {
                            assert(g.combat.players[v].reaction == 21);
                            assert(b->velocity_y_q8 == 1174 && b->gravity == 128);
                        } else {
                            assert(g.combat.players[v].reaction == 3);
                            assert(b->velocity_y_q8 == 768);
                        }
                        ++cases;
                    }
                }
            }
        }
    }
    /* A strong redirected launch chooses reaction18 but keeps its own velocity. */
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g;
        assert(ki_game_reset_characters(&g, slot ? 1 : 5, slot ? 5 : 1));
        unsigned v = 1 - slot;
        g.simulation.fighters[v].shadow_height_q8 = 8192;
        g.combat.vitals[v].life_q8 = 0;
        apply_hit(&g.combat, NULL, &g.simulation, slot, 119, NULL);
        assert(g.combat.players[v].reaction == 19 &&
               g.simulation.fighters[v].velocity_y_q8 == 3328);
        ++cases;
    }
    /* 09f98..09fc4 chooses by physical actor. Elevated type18 projectiles
     * share the grounded launch, while Eyedol has his own launch at any height. */
    const unsigned shots[] = {54, 55, 56, 111};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned elevated = 0; elevated < 2; ++elevated) {
            for (unsigned i = 0; i <= sizeof(shots) / sizeof(*shots); ++i) {
                bool boss = i == sizeof(shots) / sizeof(*shots);
                unsigned character = boss ? KI_CHARACTER_EYEDOL : KI_CHARACTER_CINDER;
                KiGame g;
                assert(ki_game_reset_characters(&g, slot ? KI_CHARACTER_SPINAL : character,
                                                slot ? character : KI_CHARACTER_SPINAL));
                unsigned v = 1 - slot;
                KiFighter *a = &g.simulation.fighters[slot], *b = &g.simulation.fighters[v];
                int height = elevated ? 4096 : 0;
                a->elevation_q8 = a->shadow_height_q8 = boss ? height : 0;
                b->elevation_q8 = b->shadow_height_q8 = 8192;
                b->velocity_y_q8 = 1068;
                b->impact_impulse_q8 = 777;
                g.combat.players[slot].flags = 4;
                g.combat.vitals[v].life_q8 = 30720;
                KiEffect shot = {.type = 18, .owner = slot, .character = character, .y = height,
                                 .shadow_height = height, .impulse = 512, .facing = 1};
                uint8_t response[2] = {0};
                KiCombatHooks hooks = {.contact_response = response};
                apply_hit(&g.combat, &hooks, &g.simulation, slot, boss ? 0 : shots[i],
                          boss ? NULL : &shot);
                assert(response[0] == 1 && response[1] == 20);
                assert(g.combat.players[v].reaction == 21);
                assert(b->velocity_y_q8 == 1280 && b->gravity == (boss ? 144 : 112));
                assert(b->impact_speed_q8 == (boss ? 1536 : 1024));
                assert(b->impact_decay_q8 == (boss ? 2 : 8));
                assert(b->impact_impulse_q8 == (boss ? 777 : shot.impulse));
                ++cases;
            }
        }
    }
    /* 09fac uses +98 even when Y disagrees. Without actor flag 4,
     * 09fe0 uses response recoil and keeps both vertical velocities. */
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned high = 0; high < 2; ++high) {
            for (unsigned active = 0; active < 2; ++active) {
                for (int speed = -256; speed <= 256; speed += 256) {
                    for (unsigned hit = 0; hit < 2; ++hit) {
                        KiGame g;
                        assert(ki_game_reset_characters(
                            &g, slot ? KI_CHARACTER_SPINAL : KI_CHARACTER_RIPTOR,
                            slot ? KI_CHARACTER_RIPTOR : KI_CHARACTER_SPINAL));
                        KiFighter *a = &g.simulation.fighters[slot];
                        KiFighter *b = &g.simulation.fighters[1 - slot];
                        a->shadow_height_q8 = high ? 4096 : 0;
                        a->elevation_q8 = high ? 0 : 4096;
                        a->velocity_x_q8 = speed * a->facing;
                        a->velocity_y_q8 = 1536;
                        b->elevation_q8 = b->shadow_height_q8 = 8192;
                        b->velocity_y_q8 = 1068;
                        b->gravity = 90;
                        b->impact_impulse_q8 = 777;
                        g.combat.players[slot].flags = active ? 4 : 0;
                        g.combat.vitals[1 - slot].life_q8 = 30720;
                        apply_hit(&g.combat, NULL, &g.simulation, slot, hit, NULL);
                        assert(g.combat.players[1 - slot].reaction == 21);
                        assert(a->velocity_y_q8 == (high && active ? 1152 : 1536));
                        assert(b->impact_impulse_q8 == (high && !active ? 0 : 777));
                        if (!high) {
                            assert(b->velocity_y_q8 == 1280 && b->gravity == 112);
                            assert(b->impact_speed_q8 == 1024 && b->impact_decay_q8 == 8);
                        } else if (!active) {
                            assert(b->velocity_y_q8 == 1068 && b->gravity == 90);
                            assert(b->impact_speed_q8 == (hit ? 1280 : 1024));
                            assert(b->impact_decay_q8 == 255);
                        } else if (speed < 0) {
                            assert(b->velocity_y_q8 == 896 && b->gravity == 120);
                            assert(b->impact_speed_q8 == 768 && b->impact_decay_q8 == 8);
                        } else {
                            assert(b->velocity_y_q8 == 1174 && b->gravity == 128);
                            assert(b->impact_speed_q8 == (speed ? 704 : 960));
                            assert(b->impact_decay_q8 == 8);
                        }
                        ++cases;
                    }
                }
            }
        }
    }
    printf("EXHAUSTED_AIR_HIT cases=%u both_seats=1 both_bars=1 ground/full_life_controls=1 "
           "retained_impulse=1 strong_launch=1 eyedol=1 projectiles=4\n",
           cases);
}
