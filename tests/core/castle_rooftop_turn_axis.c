/* KI v1.5d Castle Rooftop melee launch at A164–A244. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

static uint8_t bank[KI_FX_BYTES];
static KiGame game;

static void check_turn(int x1, int z1, int x2, int z2, int heading, int axis_x, int axis_z,
                       int hit_x, int hit_z) {
    assert(ki_game_reset_castle_rooftop_players_from(&game, KI_CHARACTER_THUNDER,
                                                     KI_CHARACTER_EYEDOL, 0, NULL));
    KiSimulation *simulation = &game.simulation;
    KiFighter *attacker = &simulation->fighters[0];
    KiFighter *victim = &simulation->fighters[1];
    attacker->x_q8 = x1;
    attacker->depth_q8 = z1;
    attacker->screen_x_q16 = 100 << 16;
    victim->x_q8 = x2;
    victim->depth_q8 = z2;
    victim->screen_x_q16 = 160 << 16;
    memcpy(simulation->prior_fighters, simulation->fighters, sizeof simulation->prior_fighters);
    simulation->axis_x = axis_x;
    simulation->axis_z = axis_z;
    simulation->projected_motion.heading = heading;

    game.combat.commands[0].hits = 14;
    game.combat.commands[1].previous_reaction = 16;
    game.combat.commands[1].stun = 60;
    game.combat.vitals[1].second_bar = 1;
    game.combat.vitals[1].life_q8 = 4052;
    const KiCombatHooks hooks = {.effect_bank = bank};

    apply_hit(&game.combat, &hooks, simulation, 0, 0x3d, NULL);
    assert(game.combat.commands[0].hits == 15);
    assert(victim->impact_axis_x == hit_x && victim->impact_axis_z == hit_z);
    assert(simulation->stage_turn_ticks == 120);
}

static void check_ultra_turn_timer(void) {
    assert(ki_game_reset_castle_rooftop_players_from(&game, KI_CHARACTER_THUNDER,
                                                     KI_CHARACTER_EYEDOL, 0, NULL));
    KiSimulation *simulation = &game.simulation;
    KiCombatState *thunder = &game.combat.players[0];
    const KiCombatHooks hooks = {.effect_bank = bank};
    const KiInput input = {0};
    const uint32_t ultra_entry = 0x88056628u;
    const uint32_t ultra_complete = 0x88056914u;
    assert(script_byte(0, ultra_entry + 1) == 74);
    assert(script_byte(0, ultra_complete + 1) == 74);
    thunder->active = 1;
    thunder->script = ultra_entry;
    thunder->timer_q8 = 0;
    simulation->stage_turn_ticks = 17;
    advance_fighter_script(&game.combat, &hooks, simulation, 0, &input);
    assert(game.combat.announcer.ultra_mode == 1);
    assert(simulation->stage_turn_ticks == 255);
    ki_simulation_finalize(simulation);
    assert(simulation->stage_turn_ticks == 254);

    thunder->script = ultra_complete;
    thunder->timer_q8 = 0;
    advance_fighter_script(&game.combat, &hooks, simulation, 0, &input);
    assert(game.combat.announcer.ultra_mode == 2);
    assert(simulation->stage_turn_ticks == 254);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));

    /* Captured frame 350 of each arcade replay. Native depth follows arcade Z. */
    check_turn(125636, -29620, 139931, -41589, 321, 196, -164, 243, -75);
    check_turn(-34240, -54638, -19880, -66531, 321, 197, -163, 124, -223);
    check_turn(-34240, -24638, -19880, -36531, 321, 197, -163, 124, -223);
    check_ultra_turn_timer();
    puts("STORM_TURN_AXIS_PASS");
}
