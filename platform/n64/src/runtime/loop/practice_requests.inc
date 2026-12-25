/* What Practice and the menus can ask of a fight: new rounds, other stages, health, saved
 * positions, and leaving it. */

/* What the menus, the shortcuts and the fight ask of Practice this frame. */
typedef struct {
    KiN64PlayerIntent intent;
    bool practice_selected; /* both Practice fighters are chosen */
    bool timeout, ultra_refill, refresh_round;
    bool start_practice, leave_fight, select_fighters, change_stage;
    bool health, danger, ending, reset_practice;
    bool keep_audio;
} PracticeRequest;

static void refresh_practice(GameLoop *loop, PracticeRequest *request) {
    KiPractice *practice = &loop->player_menu.practice;
    const KiPracticeRefresh refresh =
        (!options_open && loop->player_menu.page == KI_PLAYER_CLOSED &&
         request->intent == KI_PLAYER_STAY)
            ? ki_practice_health_refresh(practice, &game)
            : KI_PRACTICE_KEEP_HEALTH;
    if (refresh == KI_PRACTICE_REFRESH_HEALTH) {
        ki_practice_apply_health(practice, &game);
        debugf("PRACTICE_REFRESH round=0 bar=%u life=%u tick=%u\n",
               game.combat.vitals[1].second_bar, game.combat.vitals[1].life_q8,
               (unsigned)simulation->tick);
    }
    request->timeout = game.combat.result_mode != KI_RESULT_ORDINARY;
    request->ultra_refill = refresh == KI_PRACTICE_REFRESH_ROUND && !request->timeout &&
                            ki_practice_ultra_ready(practice);
    const bool refill_in_place = request->ultra_refill && !simulation->stage_fall_ticks &&
                                 !simulation->stage_fall_scene.disabled;
    if (refill_in_place) {
        refill_practice_in_place(practice, false);
    }
    request->refresh_round = refresh == KI_PRACTICE_REFRESH_ROUND && !refill_in_place;
}

static void read_player_menu(GameLoop *loop, const GameFrame *frame, KiN64PlayerPage old_page,
                             PracticeRequest *request) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    const bool was_open = old_page != KI_PLAYER_CLOSED;
    joypad_buttons_t menu_pad = frame->player_edge;
    if (menu->page == KI_PLAYER_PRACTICE_STAGE) {
        menu_pad = (frame->connected_mask & 1) && !frame->held[0].z ? frame->edge[0]
                                                                    : (joypad_buttons_t){0};
        menu_pad.start = frame->player_edge.start;
    }
    if (request->practice_selected) {
        request->intent = KI_PLAYER_START_PRACTICE;
    }
    const KiPracticeClock old_clock = menu->practice.match_clock;
    if (was_open) {
        request->intent = ki_n64_player_menu_update(menu, menu_pad);
    }
    if (old_page == KI_PLAYER_BUG_FIXES) {
        game.combat.bug_fixes = ki_n64_bug_fixes();
    }
    if (old_page == KI_PLAYER_GAMEPLAY) {
        game.combat.easy_combo_breakers = ki_n64_easy_combo_breakers();
        if (!menu->home) {
            const uint8_t frequency = ki_n64_cpu_breaker_frequency();
            if (game.combat.cpu_breaker_frequency != frequency) {
                game.combat.cpu_breaker_frequency = frequency;
                memset(game.combat.cpu_breaker_delay, 0, sizeof game.combat.cpu_breaker_delay);
            }
        }
    }
    if (old_clock != menu->practice.match_clock) {
        ki_practice_reset_clock(&menu->practice, &game);
    }
    if (old_page == KI_PLAYER_PRACTICE_STAGE && menu->page != KI_PLAYER_PRACTICE_STAGE &&
        request->intent != KI_PLAYER_CHANGE_STAGE) {
        menu->practice_stage = arena;
    }
    const KiN64PlayerIntent intent = request->intent;
    request->start_practice = intent == KI_PLAYER_START_PRACTICE;
    request->select_fighters = intent == KI_PLAYER_SELECT_PRACTICE_FIGHTERS;
    request->leave_fight = intent == KI_PLAYER_HOME || request->select_fighters;
    request->change_stage = intent == KI_PLAYER_CHANGE_STAGE && menu->practice_stage != arena;
    request->danger = intent == KI_PLAYER_PRACTICE_DANGER;
    request->health = intent >= KI_PLAYER_FIRST_BAR && intent <= KI_PLAYER_PRACTICE_DANGER;
    request->ending = game.combat.finish_committed || game.combat.vitals[0].defeated ||
                      game.combat.vitals[1].defeated || simulation->stage_fall_ticks ||
                      simulation->stage_fall_scene.disabled;
    request->reset_practice =
        request->refresh_round || request->start_practice || request->change_stage ||
        intent == KI_PLAYER_RESTART_PRACTICE || request->danger ||
        (request->health && (request->ending || game.combat.vitals[1].danger));
    if (was_open && !menu->home &&
        (menu->page == KI_PLAYER_CLOSED || request->leave_fight || request->reset_practice)) {
        ki_n64_audio_end_pause_cue();
    }
}

static void clear_practice_checkpoint(GameLoop *loop) {
    practice_checkpoint_clear(&loop->practice.checkpoint);
    loop->player_menu.practice_saved = false;
}

static void leave_fight(GameLoop *loop, bool select_fighters) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    clear_practice_checkpoint(loop);
    ki_n64_boxing_gym_audio_leave();
    close_stage(loop);
    if (audio_enabled) {
        ki_n64_audio_leave_fight();
    }
    if (select_fighters) {
        ki_n64_frontend_start_practice(&frontend, menu->practice.fighters);
    } else {
        ki_n64_frontend_title(&frontend, characters);
    }
    menu->practice.active = false;
    menu->page = KI_PLAYER_CLOSED;
}

static void take_practice_selection(KiN64PlayerMenu *menu, bool first_practice) {
    memcpy(menu->practice.fighters, frontend.session.characters, sizeof menu->practice.fighters);
    ki_n64_frontend_capture_palettes(&frontend);
    ki_n64_frontend_stop(&frontend);
    if (first_practice) {
        const uint64_t seed = get_ticks();
        menu->practice_stage = ki_n64_practice_random_stage((uint32_t)(seed ^ (seed >> 32)));
        debugf("PRACTICE_RANDOM_STAGE stage=%u\n", menu->practice_stage);
    }
}

static void load_practice_stage(GameLoop *loop, bool start_practice) {
    loop->practice.notice = NULL;
    clear_practice_checkpoint(loop);
    if (loop->stage_loaded) {
        ki_n64_arena_close(&loop->stage);
    }
    arena = loop->player_menu.practice_stage;
    open_stage(loop);
    if (start_practice && audio_enabled) {
        ki_n64_audio_load_service();
    }
}

static void reset_practice_audio(const PracticeRequest *request) {
    if (audio_enabled && !request->start_practice && !request->keep_audio) {
        const uint8_t *music = ki_n64_arena_spec(arena)->music;
        if (request->refresh_round || request->change_stage) {
            ki_n64_audio_restart_practice(music);
        } else {
            ki_n64_audio_reset(music);
        }
    }
}

/* Start Practice, or a new round of it. */
static void reset_practice(GameLoop *loop, const PracticeRequest *request) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    KiPractice *practice = &menu->practice;
    /* The arena load stops session ticks after the name cue.
     * Keep the selection decoder and DAC running through it. */
    if (request->start_practice) {
        loop->practice.first_frame = true;
        if (audio_enabled) {
            loop->practice.load_gaps = ki_n64_audio_gap_count();
            ki_n64_audio_load_begin();
        }
    }
    const unsigned result_ticks = game.combat.finishing.result_ticks;
    const unsigned result_owner = game.combat.finishing.result_owner;
    const KiAnnouncerState combo_result = game.combat.announcer;
    const bool first_practice = request->start_practice && !loop->practice.started;
    if (request->start_practice) {
        take_practice_selection(menu, first_practice);
    }
    if (request->start_practice || request->change_stage) {
        load_practice_stage(loop, request->start_practice);
    }
    memcpy(characters, practice->fighters, sizeof characters);
    reset_arena_fight(&loop->stage, 0);
    simulation->stage = arena;
    const bool layered = ki_arena_is_layered(arena);
    const bool projected = ki_arena_is_projected(arena);
    if (request->intent == KI_PLAYER_RESTART_PRACTICE && (layered || projected)) {
        ki_game_snap_camera(&game);
    }
    ki_n64_frontend_apply_palettes(&frontend, &game);
    practice->combo_result_count = 0;
    if (request->refresh_round && !request->timeout) {
        ki_practice_keep_combo_result(practice, &combo_result, game.hud.tick);
    }
    ki_practice_reset_clock(practice, &game);
    if (first_practice) {
        ki_practice_remember_health(practice, &game);
        loop->practice.started = true;
    } else if ((request->start_practice || practice->auto_refresh || request->timeout) &&
               !request->health) {
        ki_practice_apply_health(practice, &game);
    }
    if (request->ultra_refill) {
        game.combat.announcer.music_flags |= 1u << 1;
    }
    original_cpu.initialized = false;
    cpu_p2 = false;
    practice->active = true;
    menu->page = KI_PLAYER_CLOSED;
    loop->last_audio_tick = (unsigned)simulation->tick;
    reset_practice_audio(request);
    const long camera_distance = layered     ? simulation->stage_camera.camera.value[3]
                                 : projected ? simulation->projected_motion.camera.value[3]
                                             : 0;
    debugf("PRACTICE_RESET fighter=%u dummy=%u stage=%u palette1=%u palette2=%u "
           "cpu_mask=%u auto_refill=%u camera_distance=%ld\n",
           characters[0], characters[1], arena, frontend.palette_ids[0], frontend.palette_ids[1],
           game.combat.cpu_mask, practice->auto_refresh, camera_distance);
    if (request->refresh_round) {
        debugf("PRACTICE_REFRESH round=1 bar=%u life=%u owner=%u result_ticks=%u "
               "ultra=%u\n",
               game.combat.vitals[1].second_bar, game.combat.vitals[1].life_q8, result_owner,
               result_ticks, combo_result.ultra_mode);
    }
}

static void clear_scores(KiN64PlayerMenu *menu) {
    KiRecords blank = {0};
    ki_records_init(&blank);
    blank.arcade_clears = frontend.records.arcade_clears;
    blank.dirty = true;
    if (frontend.records_initialized && ki_n64_records_save(&frontend.records_store, &blank)) {
        frontend.records = blank;
    } else {
        menu->notice = "EEPROM busy or unavailable";
    }
}

static void set_practice_health(GameLoop *loop, const PracticeRequest *request) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    const KiPracticeHealth health = request->intent - KI_PLAYER_FIRST_BAR;
    ki_practice_set_dummy_health(&game, health, menu->practice_health);
    ki_practice_remember_health(&menu->practice, &game);
    loop->practice.notice = ki_practice_health_name(health);
    loop->practice.notice_until = get_ticks() + TICKS_PER_SECOND;
    debugf("PRACTICE_HEALTH action=%u bar=%u life=%u tick=%u\n", request->intent,
           game.combat.vitals[1].second_bar, game.combat.vitals[1].life_q8,
           (unsigned)simulation->tick);
}

static bool restore_practice_position(GameLoop *loop) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    rspq_wait();
    if (!practice_checkpoint_restore(&loop->practice.checkpoint, &game)) {
        loop->practice.notice = "Position unavailable";
        return false;
    }
    ki_n64_arena_invalidate_live_scene(&loop->stage);
    loop->practice.notice = "Position restored";
    game.combat.easy_combo_breakers = ki_n64_easy_combo_breakers();
    game.combat.bug_fixes = ki_n64_bug_fixes();
    if (loop->practice.checkpoint.clock != menu->practice.match_clock) {
        ki_practice_reset_clock(&menu->practice, &game);
    }
    menu->practice.combo_result_count = 0;
    loop->stage.flat.frame = loop->stage.flat.scroll = -1;
    ki_n64_chicago_rooftop_inputs_changed(&loop->stage);
    loop->last_audio_tick = (unsigned)simulation->tick;
    return true;
}

static void save_or_restore_position(GameLoop *loop, const PracticeRequest *request) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    LoopPractice *practice = &loop->practice;
    const bool saving = request->intent == KI_PLAYER_SAVE_POSITION;
    bool success = false;
    if (saving) {
        success = !request->ending && !request->timeout &&
                  practice_checkpoint_save_mode(&practice->checkpoint, &game,
                                                menu->practice.match_clock, true);
        menu->practice_saved = practice->checkpoint.data != NULL;
        practice->notice = success ? "Position saved" : "Position unavailable";
    } else if (!menu->practice_saved) {
        practice->notice = "No saved position";
    } else if (arena == KI1_STAGE_SKY_PLATFORM && loop->stage.sky_platform->mode != 1) {
        practice->notice = "Reset Practice before restoring";
    } else {
        success = restore_practice_position(loop);
    }
    practice->notice_until = get_ticks() + TICKS_PER_SECOND;
    debugf("PRACTICE_POSITION save=%u ok=%u bytes=%u tick=%u p1x=%ld p2x=%ld life2=%u "
           "bar2=%u\n",
           saving, success, (unsigned)practice->checkpoint.bytes, (unsigned)simulation->tick,
           (long)simulation->fighters[0].x_q8, (long)simulation->fighters[1].x_q8,
           game.combat.vitals[1].life_q8, game.combat.vitals[1].second_bar);
}

static void apply_practice_request(GameLoop *loop, const PracticeRequest *request) {
    if (request->leave_fight) {
        leave_fight(loop, request->select_fighters);
    } else if (request->reset_practice) {
        reset_practice(loop, request);
    } else if (request->intent == KI_PLAYER_CLEAR_SCORES) {
        clear_scores(&loop->player_menu);
    }
    if (request->health) {
        set_practice_health(loop, request);
    }
    if (request->intent == KI_PLAYER_SAVE_POSITION ||
        request->intent == KI_PLAYER_RESTORE_POSITION) {
        save_or_restore_position(loop, request);
    }
    if (request->leave_fight || request->reset_practice) {
        loop->debug.demo = 0;
        loop->ui.capture = false;
        original_cpu.arcade_run = false;
    }
}
