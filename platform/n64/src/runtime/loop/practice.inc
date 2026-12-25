/* Practice: muted cues and refills that keep the fight running. */

static void optional_audio_event(void *context, const KiSoundEvent *event) {
    const KiPractice *practice = context;
    if (practice && practice->active && event->direct &&
        (event->source == 0x880029f0 || event->source == 0x88006fa4 ||
         event->source == 0x8800abd0)) {
        debugf("PRACTICE_AUDIO_MUTED tick=%u source=%08lx command=%u\n", (unsigned)event->tick,
               (unsigned long)event->source, event->value);
        return;
    }
    if (practice && ki_practice_ultra_ready(practice) && event->direct && event->side == 1 &&
        event->source == 0x880031cc) {
        debugf("PRACTICE_AUDIO_MUTED tick=%u source=%08lx command=%u\n", (unsigned)event->tick,
               (unsigned long)event->source, event->value);
        return;
    }
    if (audio_enabled) {
        ki_n64_audio_event(NULL, event);
    }
    KI_SESSION_SOUND(event);
}

static void refill_practice_in_place(KiPractice *practice, bool skip_pose) {
    const unsigned owner = game.combat.finishing.result_owner;
    const unsigned result_ticks = game.combat.finishing.result_ticks;
    const unsigned ultra = game.combat.announcer.ultra_mode;
    const bool cinematic_finisher = game.combat.finishing.type != 0;
    const bool ultra_ready = ki_practice_ultra_ready(practice);
    ki_practice_keep_combo_result(practice, &game.combat.announcer, game.hud.tick);
    ki_game_reset_fight_in_place(&game, characters[0], characters[1]);
    ki_n64_frontend_apply_palettes(&frontend, &game);
    ki_practice_apply_health(practice, &game);
    if (ultra_ready) {
        game.combat.announcer.music_flags |= 1u << 1;
    }
    /* The cinematic can silence the stage track before the in-place refill. */
    if (audio_enabled && cinematic_finisher) {
        ki_n64_audio_stage_music(ki_n64_arena_spec(arena)->music, game.simulation.tick);
    }
    debugf("PRACTICE_REFRESH round=1 in_place=1 bar=%u life=%u owner=%u result_ticks=%u ultra=%u "
           "tick=%u p1x=%ld p2x=%ld skip_pose=%u ultra_hits=%u\n",
           game.combat.vitals[1].second_bar, game.combat.vitals[1].life_q8, owner, result_ticks,
           ultra, (unsigned)game.simulation.tick, (long)game.simulation.fighters[0].x_q8,
           (long)game.simulation.fighters[1].x_q8, skip_pose,
           skip_pose ? practice->combo_result_count : 0);
}
