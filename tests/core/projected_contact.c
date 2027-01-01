/* Original08da4..08e28: collision uses rounded world X/Z radius and screen
 * facing. Include the owner to exercise its private production contact path. */
#include "core/combat/combat.c"
#include "core/stages.h"
#include <stdio.h>

int main(void) {
    unsigned cases = 0;
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        for (unsigned axis = 0; axis < 2; ++axis) {
            for (int side = -1; side <= 1; side += 2) {
                for (unsigned far = 0; far < 2; ++far) {
                    KiCombatRuntime runtime = {0};
                    KiSimulation simulation = {.stage = stage};
                    KiFighter *attacker = &simulation.fighters[0];
                    KiFighter *victim = &simulation.fighters[1];
                    *attacker = (KiFighter){.character = KI_CHARACTER_CINDER,
                                            .facing = side,
                                            .screen_x_q16 = (side > 0 ? 80 : 240) * 65536};
                    *victim = (KiFighter){.character = KI_CHARACTER_CINDER,
                                          .facing = -side,
                                          .screen_x_q16 = (side > 0 ? 240 : 80) * 65536};
                    /* Deliberately reverse world X relative to screen X; after
                     * camera rotation the two orders need not agree. */
                    int separation = (far ? 256 : 24) * 256;
                    if (axis) {
                        victim->depth_q8 = side * separation;
                    } else {
                        victim->x_q8 = -side * separation;
                    }
                    runtime.commands[0].attack_class = 1;
                    KiAttack attack = {
                        .credit = 0, .owner = 0, .life = 1, .points = {0, 63, 40, 63, 40, 3, 0, 3}};
                    uint8_t response[2] = {17, 99};
                    assert(attack_contacts_victim(&runtime, &simulation, &attack, attacker,
                                                  &runtime.commands[0], response, NULL) == !far);
                    assert(response[0] == (far ? 17 : 0) && response[1] == (far ? 99 : 0));
                    ++cases;
                }
            }
        }
    }
    KiEffect effect = {.x = 123, .z = 68608 + 456, .sx = 170 * 65536};
    KiFighter temporary = projectile_fighter(&effect);
    assert(temporary.x_q8 == 123 && temporary.depth_q8 == 456 &&
           temporary.screen_x_q16 == 170 * 65536);
    printf("PROJECTED_CONTACT cases=%u temporary_projectile_axes=1\n", cases);
}
