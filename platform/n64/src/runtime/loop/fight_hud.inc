/* The fight's HUD, prompts, FPS counter and debug menu. */

static bool flat_combo_hud_spans(const KiAnnouncerState *combo) {
    for (unsigned side = 0; side < 2; ++side) {
        const unsigned count = combo->count[side], timer = combo->timer[side];
        /* The prepared high-scale flight poses cover the 121–135 keys and
         * their adjacent even timers. The painter checks the exact pose. */
        if ((count == 99 && timer > 48) ||
            (count >= 3 && count < 99 && timer >= 120 && timer <= 135)) {
            return true;
        }
    }
    return false;
}

static void draw_frame_hud(surface_t *fb, bool composed, const KiPractice *practice) {
    KiAnnouncerState practice_result;
    const KiAnnouncerState *combo_hud = ki_practice_combo_hud(practice, &game, &practice_result);
    unsigned ready_remaining = frontend.active && frontend.session.phase == KI_SESSION_READY
                                   ? KI_SESSION_READY_TICKS - frontend.session.phase_ticks
                                   : game.combat.round_ticks;
    const bool packed_hud = !options_open && frontend.active &&
                            frontend.session.phase == KI_SESSION_FIGHT && !KI_SURFACE_BGR(fb);
    const bool prior_hud = ki_n64_hud_set_flat(packed_hud);
    const bool hide_cpu_score = frontend.active && frontend.session.mode == KI_SESSION_ARCADE &&
                                game.combat.cpu_mask &&
                                frontend.session.phase != KI_SESSION_ATTRACT_DEMO;
    if (hide_cpu_score) {
        const bool show_prompt =
            (frontend.session.ticks & 31) >= 13 &&
            ki_session_can_join(&frontend.session, frontend.session.input_player, 3);
        ki_n64_hud_set_cpu_score(show_prompt ? KI_N64_HUD_CPU_PRESS_START : KI_N64_HUD_CPU_BLANK,
                                 game.combat.cpu_mask == 2);
    }
    if (packed_hud && composed && ki_n64_layered_hud_matches(CachedAddr(fb->buffer))) {
        ki_n64_hud_compose_owned(fb, combo_hud, &game.hud, ready_remaining);
        /* Coliseum publishes the HUD with its border in ki_n64_arena_finish. */
        if (arena != KI1_STAGE_COLISEUM) {
            data_cache_writeback_invalidate_all();
        }
    } else if (packed_hud && !ready_remaining && !ki_feedback_region_mode &&
               ((composed && arena >= KI1_STAGE_CANYON && arena <= KI1_STAGE_SKY_PLATFORM) ||
                (ki_arena_spec(arena) && flat_combo_hud_spans(combo_hud)))) {
        ki_n64_hud_compose_with_spans(fb, combo_hud, &game.hud, ready_remaining);
    } else {
        ki_n64_hud_compose(fb, combo_hud, &game.hud, ready_remaining);
    }
    if (hide_cpu_score) {
        ki_n64_hud_set_cpu_score(KI_N64_HUD_CPU_SCORE, 0);
    }
    ki_n64_hud_set_flat(prior_hud);
    const KiSession *session = frontend.active && !practice->active ? &frontend.session : NULL;
    if (ki_session_timeout_banner_visible(session, &game)) {
        ki_hud_timeout_draw(fb);
    }
    if (cpu_p2 && (!frontend.active || frontend.session.mode == KI_SESSION_VERSUS)) {
        data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
        graphics_set_color(graphics_make_color(255, 255, 0, 255), 0);
        graphics_draw_text(fb, 120, 229, "ARCADE CPU");
    }
    bool renderer_notice =
        arena == KI1_STAGE_CANYON && !options_open && get_ticks() < canyon_renderer_notice_until;
    if (show_fps || options_open || renderer_notice) {
        /* Preserve full-frame publication before uncached SDK text. The
         * index operation visits resident cache lines instead of every
         * framebuffer address. Menu drawing retains its original path. */
        if (options_open || !fps_cache_fast) {
            data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
        } else {
            data_cache_writeback_invalidate_all();
        }
        graphics_set_color(graphics_make_color(255, 255, 255, 255),
                           graphics_make_color(0, 0, 0, 255));
        if (show_fps) {
            char fps_text[32];
            snprintf(fps_text, sizeof fps_text, "FPS %u.%u", fps.tenths / 10, fps.tenths % 10);
            graphics_draw_text(fb, 8, 30, fps_text);
        }
        if (renderer_notice) {
            graphics_draw_text(fb, 104, 30, canyon_renderer_notice);
        }
        if (options_open) {
            ki_n64_optimization_menu_draw(fb, options_page, options_row, opt_shortcuts_revealed,
                                          opt_value, opt_notice);
        }
    }
}

static void draw_session_prompt(surface_t *fb) {
    const char *prompt = NULL;
    switch (frontend.session.phase) {
    case KI_SESSION_CONTINUE:
        prompt = "CONTINUE?  START TO RETRY  L TO END";
        break;
    case KI_SESSION_GAME_OVER:
        prompt = "GAME OVER  START FOR TITLE";
        break;
    case KI_SESSION_RESULT:
        if (frontend.session.mode == KI_SESSION_VERSUS && frontend.session.winner == 2) {
            prompt = "START REMATCH  L SELECTION";
        }
        break;
    default:
        break;
    }
    if (prompt) {
        data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
        graphics_set_color(graphics_make_color(255, 255, 255, 255), 0);
        graphics_draw_text(fb, 12, 210, prompt);
    }
}
