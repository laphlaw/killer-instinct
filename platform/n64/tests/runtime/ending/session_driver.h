#pragma once

static void ending_start(void) {
    ki_n64_frontend_debug_eyedol(&frontend, KI_CHARACTER_JAGO, 0);
    frontend.session.fixed_arena = true;
    frontend.session.arena = KI1_STAGE_LAVA_BRIDGE;
}

static void ending_input(KiTickInput *input) {
    if (frontend.session.phase != KI_SESSION_FIGHT) {
        return;
    }
    static unsigned tick;
    input->held[0] = input->held[1] = 0;
    input->pressed[0] = input->pressed[1] = 0;
    if (tick++ == 0) {
        /* One point left in Danger. Jago's light punch must trigger the real
         * boss knockout, result and movie sequence. */
        game.simulation.fighters[0].x_q8 = 242 * 256;
        game.simulation.fighters[1].x_q8 = 286 * 256;
        game.simulation.separation_distance_q8 = 44 * 256;
        ki_simulation_project(&game.simulation);
        game.combat.vitals[1].second_bar = game.hud.players[1].second_bar = 1;
        game.combat.vitals[1].life_q8 = game.hud.players[1].life_q8 =
            game.hud.players[1].display_q8 = 256;
        game.combat.vitals[1].danger = 43;
        game.combat.vitals[1].danger_ticks = 500;
        input->held[0] = 1u << 4;
    }
    if (game.combat.boss_death_ticks == 1) {
        debugf("ENDING_KO tick=%u victim=%u kind=%u\n", tick, game.combat.boss_death_player,
               game.combat.boss_death_kind);
    }
}

static void ending_observe(GameLoop *loop) {
    if (!loop->frame_count) {
        loop->clock.accumulator = loop->clock.tick_denominator;
    }
    const OpeningPicture *shown = &loop->ui.opening;
    static unsigned last_scene;
    if ((shown->ending || shown->scene == CART_CREDITS_PICTURE) && shown->scene != last_scene &&
        shown->picture > 0) {
        last_scene = shown->scene;
        debugf("ENDING_SHOWN scene=%u picture=%u winner=%u bout=%u\n", shown->scene, shown->picture,
               frontend.session.winner, frontend.session.bout);
    }
}
