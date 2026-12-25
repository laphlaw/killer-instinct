/* Audio service for each simulation tick. Some arenas generate it after their RDP work
 * is queued, so the CPU mixes while the RDP draws. */

enum {
    DEFERRED_AUDIO_NONE,
    DEFERRED_AUDIO_STANDARD,
    DEFERRED_AUDIO_EXACT,
    DEFERRED_AUDIO_COLISEUM,
    DEFERRED_AUDIO_CANYON
};

static unsigned deferred_audio;
static bool warehouse_mix_pending;

static bool mix_while_scrolling(const GameLoop *loop, const GameFrame *frame) {
    if (frame->pause_update || !frontend.active || frontend.session.phase != KI_SESSION_FIGHT ||
        !screen_effects_idle() || freeze_background || ki_feedback_region_mode ||
        camera_rows(simulation) != 0) {
        return false;
    }
    unsigned scroll =
        background_coarse_scroll(arena, ki_n64_arena_camera_scroll(arena, simulation->camera_x_q8));
    const KiStage *flat = &loop->stage.flat;
    return (scroll & 7) && flat->frame == (int)(scroll >> 3) && flat->scroll != (int)scroll;
}

static void mix_warehouse_audio(void) {
    if (warehouse_mix_pending) {
        warehouse_mix_pending = false;
        ki_n64_audio_tick_flat();
    }
}

static void finish_deferred_audio(void) {
    if (!deferred_audio) {
        return;
    }
    const unsigned route = deferred_audio;
    deferred_audio = DEFERRED_AUDIO_NONE;
    ki_desert_rooftop_rdp_after_submit(NULL);
    ki_n64_coliseum_after_rdp_submit(NULL);
    if (route == DEFERRED_AUDIO_COLISEUM) {
        ki_n64_audio_tick_coliseum();
    } else if (route == DEFERRED_AUDIO_CANYON) {
        ki_n64_canyon_after_sky_submit(NULL);
        ki_n64_boxing_gym_audio_leave();
        ki_n64_audio_tick_flat();
    } else if (route == DEFERRED_AUDIO_EXACT) {
        ki_n64_audio_tick_flat();
    } else {
        ki_n64_audio_tick();
    }
}

static bool fight_presentation_active(bool practice_active) {
    if (frontend.active) {
        return frontend.session.phase == KI_SESSION_FIGHT;
    }
    return practice_active;
}

/* Keep movies and the screens after a fight on their own clock. Returns false in a fight. */
static bool service_frontend_audio(void) {
    unsigned credits_tick;
    const bool credits = ki_n64_frontend_credits_tick(&frontend, &credits_tick);
    if (credits && !credits_tick && ki_n64_audio_pending_us() > 100000) {
        /* Drain excess PCM inherited from the preceding reel before the cue.
         * Once credits are underway, service every tick due on the wall clock. */
        const uint64_t deadline = get_ticks() + TICKS_FROM_MS(400);
        do {
            ki_n64_audio_pump();
        } while (ki_n64_audio_pending_us() > 100000 && get_ticks() < deadline);
    }
    unsigned ending_tick;
    const bool ending = ki_n64_frontend_ending_scene(&frontend, &ending_tick) != NULL;
    if (!(credits || ending || cart_home_attract(&frontend) ||
          (frontend.active && (frontend.session.phase == KI_SESSION_LADDER ||
                               frontend.session.phase == KI_SESSION_VICTORY_MOVIE ||
                               frontend.session.phase == KI_SESSION_INITIALS ||
                               frontend.session.phase == KI_SESSION_VERSUS_MOVIE)))) {
        return false;
    }
    ki_n64_audio_tick_flat();
    if ((credits ? credits_tick : ending ? ending_tick : frontend.session.phase_ticks) % 240 == 0) {
        ki_n64_audio_report(0, frontend.session.ticks);
    }
    return true;
}

/* Whether the arena keeps the RDP busy long enough to mix this tick behind it. */
static bool arena_mixes_behind_rdp(bool exact_stage_audio) {
    switch (arena) {
    case KI1_STAGE_DESERT_ROOFTOP:
        return ki_desert_rooftop_rdp && ki_desert_rooftop_compact_geometry &&
               ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_GEOMETRY);
    case KI1_STAGE_CANYON:
        return exact_stage_audio && ki_n64_canyon_horizon_rdp && ki_n64_canyon_quality == 4 &&
               !ki_feedback_region_mode &&
               ki_canyon_layer_enabled(ki_n64_canyon_layers, KI_CANYON_HORIZON) &&
               screen_effects_idle();
    case KI1_STAGE_COLISEUM:
        return exact_stage_audio && ki_n64_coliseum_rdp;
    case KI1_STAGE_CASTLE_ROOFTOP:
        return ki_castle_rooftop_rdp && ki_castle_rooftop_fast &&
               ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY) &&
               game.projected_flash.draw_level < 10;
    case KI1_STAGE_SKY_PLATFORM:
        return ki_projected_rdp_enabled() && ki_sky_platform_layer(KI_SKY_PLATFORM_IMAGE);
    case KI1_STAGE_CHICAGO_ROOFTOP:
        return ki_chicago_rooftop_rdp_fast &&
               ki_chicago_rooftop_layer(KI_CHICAGO_ROOFTOP_GEOMETRY) &&
               !ki_chicago_rooftop_layer(KI_CHICAGO_ROOFTOP_MONITOR);
    default:
        return false;
    }
}

static void service_tick_audio(const GameLoop *loop, const GameFrame *frame, bool advance) {
    warehouse_shake_phase = advance && arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE &&
                                    simulation->shake_active && !options_open &&
                                    !simulation->stage_fall_scene.disabled &&
                                    fight_presentation_active(loop->player_menu.practice.active)
                                ? simulation->shake_index + 1
                                : 0;
    if (frame->handoff_present_pending) {
        ki_n64_audio_load_service();
        return;
    }
    if (!audio_enabled || service_frontend_audio()) {
        return;
    }
    const bool fight_active = fight_presentation_active(loop->player_menu.practice.active);
    const bool exact_stage_audio =
        loop->stage_loaded && !options_open && fight_active &&
        !simulation->stage_fall_scene.disabled &&
        ((arena >= KI1_STAGE_CANYON && arena <= KI1_STAGE_SKY_PLATFORM) ||
         arena == KI1_STAGE_COLISEUM);
    /* Mix the last tick behind the Warehouse backdrop. Earlier catch-up ticks
     * service audio immediately. */
    if (advance && fight_active && loop->stage_loaded && !options_open &&
        arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE &&
        (simulation->shake_active || mix_while_scrolling(loop, frame)) &&
        !simulation->stage_fall_scene.disabled && !ki_n64_frontend_ui(&frontend) &&
        last_due_tick(&loop->clock)) {
        ki_n64_boxing_gym_audio_set_active(false);
        assert(!warehouse_mix_pending);
        warehouse_mix_pending = true;
        return;
    }
    if (advance && loop->stage_loaded && !options_open && !ki_n64_frontend_ui(&frontend) &&
        !simulation->stage_fall_scene.disabled && arena_mixes_behind_rdp(exact_stage_audio) &&
        last_due_tick(&loop->clock) && (unsigned)simulation->tick - loop->last_audio_tick < 60) {
        deferred_audio = DEFERRED_AUDIO_STANDARD;
        if (exact_stage_audio) {
            deferred_audio = arena == KI1_STAGE_COLISEUM ? DEFERRED_AUDIO_COLISEUM
                             : arena == KI1_STAGE_CANYON ? DEFERRED_AUDIO_CANYON
                                                         : DEFERRED_AUDIO_EXACT;
        }
    } else if (fight_active && ki_arena_spec(arena)) {
        ki_n64_boxing_gym_audio_set_active(
            (arena == KI1_STAGE_BOXING_GYM || arena == KI1_STAGE_TIGER_SHRINE) &&
            loop->stage_loaded && !options_open);
        ki_n64_audio_tick_flat();
    } else {
        ki_n64_boxing_gym_audio_leave();
        if (exact_stage_audio && arena == KI1_STAGE_COLISEUM) {
            ki_n64_audio_tick_coliseum();
        } else if (exact_stage_audio) {
            ki_n64_audio_tick_flat();
        } else {
            ki_n64_audio_tick();
        }
    }
}
