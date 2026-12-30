/* The temporary fight used by Watch and Try. Practice settings and its saved
 * position still belong to the fight that opened the catalog. */

/* The transport is used only inside a challenge. Keep its code small so
 * both the game and the larger diagnostic layouts can reserve their caches. */
#pragma GCC push_options
#pragma GCC optimize("Os")

static void combo_invalidate(GameLoop *loop) {
    ki_n64_arena_invalidate_live_scene(&loop->stage);
    loop->stage.flat.frame = loop->stage.flat.scroll = -1;
    ki_n64_chicago_rooftop_inputs_changed(&loop->stage);
    loop->last_audio_tick = simulation->tick;
}

static void combo_bind(GameLoop *loop, unsigned next_arena, const unsigned fighters[2],
                       StageLoadKind kind) {
    if (next_arena != arena) {
        close_stage(loop);
        arena = next_arena;
        open_match_stage(loop, NULL, kind);
    }
    memcpy(characters, fighters, sizeof characters);
    reset_arena_fight(&loop->stage, 0);
    combo_invalidate(loop);
}

static void combo_audio_reset(void) {
    if (audio_enabled) {
        ki_n64_audio_restart_practice(ki_n64_arena_spec(arena)->music);
    }
}

static void combo_clear_rewind(LoopCombo *combo) {
    for (unsigned i = 0; i < COMBO_REWIND_SLOTS; ++i) {
        practice_checkpoint_clear(&combo->rewind[i].game);
    }
}

static void combo_reset(GameLoop *loop, bool watching) {
    LoopCombo *combo = &loop->combo;
    combo_clear_rewind(combo);
    const KiComboChallenge *challenge = combo->replay.challenge;
    const unsigned fighters[2] = {challenge->fighters[0], challenge->fighters[1]};
    combo_bind(loop, challenge->stage, fighters, STAGE_LOAD_COMBO);
    ki_combo_replay_reset(&combo->replay, &game, challenge, watching, true,
                          ki_n64_audio_2013_announcer() ? ki_n64_ultra_combo_ticks() : 196);
    combo->tick = 0;
    combo_invalidate(loop);
}

static bool combo_watch(GameLoop *loop) {
    LoopCombo *combo = &loop->combo;
    KiN64PlayerMenu *menu = &loop->player_menu;
    /* From the catalog over a challenge, Practice is already saved. The return
     * binds its arena again before restoring the saved fight. */
    if (!combo->browsing &&
        !practice_checkpoint_save_mode(&combo->practice, &game, menu->practice.match_clock, true)) {
        menu->notice = "Replay unavailable";
        return false;
    }
    combo->browsing = false;
    /* The renderer's selection colors belong to the Practice fighters. */
    ki_n64_frontend_clear_palettes();
    combo->option = menu->row;
    combo->row = ki_combo_challenge_index(menu->combo_fighter_row, combo->option);
    combo->replay.challenge = &ki_combo_challenges[combo->row];
    ki_n64_audio_end_pause_cue();
    combo_reset(loop, true);
    combo_audio_reset();
    ki_n64_player_menu_open(menu, KI_PLAYER_CLOSED, false);
    if (!loop->usb_log) {
        debugf("COMBO_WATCH route=%u stage=%u target=%u setup=%u\n", combo->row, arena,
               combo->replay.challenge->hits, combo->replay.setup);
    }
    return true;
}

/* Restore the Practice fight, refreshing its backdrop if still paused. */
static void combo_return(GameLoop *loop) {
    LoopCombo *combo = &loop->combo;
    ki_n64_audio_end_pause_cue();
    combo_clear_rewind(combo);
    combo_bind(loop, combo->practice.arena, loop->player_menu.practice.fighters, STAGE_LOAD_NORMAL);
    ki_n64_frontend_apply_palettes(&frontend, &game);
    assertf(practice_checkpoint_restore(&combo->practice, &game), "Could not restore Practice");
    combo_invalidate(loop);
    practice_checkpoint_clear(&combo->practice);
    *combo = (LoopCombo){0};
    combo_audio_reset();
    flat_display_end_pause();
    loop->pause_redraw = loop->player_menu.page != KI_PLAYER_CLOSED;
    if (audio_enabled && loop->pause_redraw) {
        ki_n64_audio_begin_pause_cue();
    }
    if (!loop->usb_log) {
        debugf("COMBO_BACK stage=%u tick=%u\n", arena, (unsigned)simulation->tick);
    }
}

/* Start or B in a challenge opens the Combo Challenges list over it at once,
 * on the fighter just played. Practice's stage loads again only when the
 * player goes back to it. */
static void combo_browse(GameLoop *loop) {
    LoopCombo *combo = &loop->combo;
    KiN64PlayerMenu *menu = &loop->player_menu;
    combo->browsing = true;
    combo->paused = false;
    combo_clear_rewind(combo);
    ki_n64_player_menu_open(menu, KI_PLAYER_COMBO_CHALLENGES, false);
    menu->row = menu->combo_fighter_row;
    loop->pause_hud_rows = ki_n64_crt_hud_rows();
    if (audio_enabled) {
        ki_n64_audio_begin_pause_cue();
    }
    flat_display_capture_pause(&vi_count);
    if (!loop->usb_log) {
        debugf("COMBO_BROWSE route=%u stage=%u\n", combo->row, arena);
        debugf("PLAYER_MENU page=%u practice=%u action=%u row=%u stage=%u\n", menu->page,
               menu->practice.active, KI_PLAYER_STAY, menu->row, menu->practice_stage);
    }
}

static void combo_browse_update(GameLoop *loop, const GameFrame *frame) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    const unsigned old_row = menu->row;
    const KiN64PlayerPage old_page = menu->page;
    const KiN64PlayerIntent intent = ki_n64_player_menu_update(menu, frame->player_edge);
    if (intent == KI_PLAYER_WATCH_COMBO) {
        combo_watch(loop);
    } else if (menu->page != KI_PLAYER_COMBO_CHALLENGES && menu->page != KI_PLAYER_FIGHTER_COMBOS) {
        combo_return(loop);
    }
    if ((old_page != menu->page || old_row != menu->row) && !loop->usb_log) {
        debugf("PLAYER_MENU page=%u practice=%u action=%u row=%u stage=%u\n", menu->page,
               menu->practice.active, intent, menu->row, menu->practice_stage);
    }
    drop_fight_input(&loop->input);
    drop_menu_input(&loop->input);
}

static void combo_cache_frame(LoopCombo *combo) {
    if (combo->tick % COMBO_REWIND_INTERVAL) {
        return;
    }
    LoopComboCheckpoint *slot =
        &combo->rewind[combo->tick / COMBO_REWIND_INTERVAL % COMBO_REWIND_SLOTS];
    if (slot->game.data && slot->tick == combo->tick) {
        return;
    }
    practice_checkpoint_clear(&slot->game);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    const size_t bytes = practice_checkpoint_pack((const uint8_t *)&game, sizeof game, NULL);
    const int contiguous = heap.free - heap.fragmented;
    if (contiguous > 16384 && bytes < (unsigned)contiguous - 16384 &&
        practice_checkpoint_save(&slot->game, &game, 0)) {
        slot->replay = combo->replay;
        slot->tick = combo->tick;
    }
}

static void combo_step(GameLoop *loop, KiTickInput input, bool seeking) {
    LoopCombo *combo = &loop->combo;
    KiComboReplay *replay = &combo->replay;
    if (replay->complete || replay->failed) {
        return;
    }
    const bool setup = replay->setup, result = replay->result;
    const unsigned end = replay->end;
    assertf(ki_combo_replay_step(replay, &game, ki_hit_effects_bank(), input,
                                 audio_enabled && !seeking ? ki_n64_audio_event : NULL, NULL),
            "Invalid Combo Challenge input");
    ++combo->tick;
    if (seeking) {
        return;
    }
    if (setup != replay->setup) {
        if (!loop->usb_log) {
            debugf("COMBO_SETUP flight=%u watching=%u\n", replay->flight, replay->watching);
        }
        combo_invalidate(loop);
    }
    if (!result && replay->result) {
        if (!replay->watching) {
            const KiComboChallenge *challenge = replay->challenge;
            ki_n64_combo_record(challenge->fighters[challenge->seat], challenge->kind,
                                challenge->hits);
        }
        if (!loop->usb_log) {
            debugf("COMBO_RESULT route=%u hits=%u watching=%u frame=%u\n", combo->row,
                   game.combat.announcer.count[replay->challenge->seat], replay->watching,
                   combo->tick);
        }
    }
    if (!loop->usb_log && end != replay->end && replay->end) {
        debugf("COMBO_VOICE tick=%u end=%u\n", replay->tick, replay->end);
    }
    if (replay->watching) {
        combo_cache_frame(combo);
    }
}

static void combo_step_back(GameLoop *loop) {
    LoopCombo *combo = &loop->combo;
    if (!combo->tick) {
        return;
    }
    const unsigned target = combo->tick - 1;
    const LoopComboCheckpoint *best = NULL;
    for (unsigned i = 0; i < COMBO_REWIND_SLOTS; ++i) {
        const LoopComboCheckpoint *slot = &combo->rewind[i];
        if (slot->game.data && slot->tick <= target && (!best || slot->tick > best->tick)) {
            best = slot;
        }
    }
    if (best && practice_checkpoint_restore(&best->game, &game)) {
        combo->replay = best->replay;
        combo->tick = best->tick;
    } else {
        combo_reset(loop, true);
    }
    while (combo->tick < target && !combo->replay.failed && !combo->replay.complete) {
        combo_step(loop, (KiTickInput){0}, true);
    }
    combo_invalidate(loop);
    combo->rewound = true;
}

static bool combo_controls(GameLoop *loop, GameFrame *frame) {
    LoopCombo *combo = &loop->combo;
    KiComboReplay *replay = &combo->replay;
    const joypad_buttons_t edge = frame->edge[0], held = frame->held[0];
    if ((replay->watching && edge.b) || edge.start) {
        combo_browse(loop);
        restart_clock(&loop->clock);
        return false;
    }
    if (!replay->watching) {
        const bool reset = !held.z && combo->reset_on_release;
        combo->reset_on_release = held.z;
        if (!reset) {
            return true;
        }
        combo_reset(loop, false);
    } else if (edge.a) {
        combo_reset(loop, false);
        combo->paused = false;
        if (!loop->usb_log) {
            debugf("COMBO_TRY route=%u stage=%u setup=%u\n", combo->row, arena, replay->setup);
        }
    } else if (edge.d_down || (!combo->paused && replay->complete)) {
        combo_reset(loop, true);
        if (!loop->usb_log) {
            debugf("COMBO_RESTART route=%u\n", combo->row);
        }
    } else {
        if (edge.d_up) {
            combo->paused = !combo->paused;
            restart_clock(&loop->clock);
        }
        if (replay->failed) {
            combo->paused = true;
        }
        const int direction = held.d_right - held.d_left;
        if (combo->paused && direction) {
            const unsigned hold = combo->step_hold++;
            if (!hold || (hold >= 12 && hold % 3 == 0)) {
                if (direction < 0) {
                    combo_step_back(loop);
                } else {
                    combo_step(loop, (KiTickInput){0}, true);
                    combo->rewound = true;
                }
                if (!loop->usb_log) {
                    debugf("COMBO_STEP direction=%d frame=%u\n", direction, combo->tick);
                }
            }
        } else {
            combo->step_hold = 0;
        }
        if (combo->paused) {
            loop->clock.accumulator = 0;
        } else if (combo->rewound) {
            combo_clear_rewind(combo);
            combo_audio_reset();
            combo->rewound = false;
        }
        return true;
    }
    combo->rewound = false;
    combo_audio_reset();
    drop_fight_input(&loop->input);
    loop->input.resume_blocked[0] = true;
    memset(frame->held, 0, sizeof frame->held);
    memset(frame->edge, 0, sizeof frame->edge);
    restart_clock(&loop->clock);
    return true;
}

static void draw_combo_inputs(surface_t *fb, const uint16_t *inputs, unsigned count, unsigned y,
                              unsigned highlighted) {
    const uint32_t white = graphics_make_color(255, 255, 255, 255);
    const uint32_t highlight = graphics_make_color(255, 221, 100, 255);
    unsigned x = 12;
    for (unsigned i = 0; i < count; ++i) {
        char label[24];
        ki_combo_input_label(inputs[i], label);
        const unsigned width = strlen(label) * 7 + 12;
        if (x + width >= 316) {
            break;
        }
        ki_n64_menu_text(fb, label, x, y, i == highlighted ? highlight : white);
        x += width;
    }
}

static void draw_combo_challenge(surface_t *fb, const LoopCombo *combo) {
    const KiComboReplay *replay = &combo->replay;
    rspq_wait();
    surface_t ui = *fb;
    ui.buffer = CachedAddr(fb->buffer);
    uint8_t *rows = (uint8_t *)ui.buffer + 184 * ui.stride;
    data_cache_hit_writeback_invalidate(rows, 47 * ui.stride);
    const uint32_t white = graphics_make_color(255, 255, 255, 255);
    char title[36];
    const unsigned hits = replay->result ? replay->challenge->hits
                                         : game.combat.commands[replay->challenge->seat].hits;
    snprintf(title, sizeof title, "%s  %u/%u hits",
             replay->setup      ? "Slow fireball"
             : combo->paused    ? "Paused"
             : replay->watching ? "Replay"
                                : "Try",
             hits, replay->challenge->hits);
    ki_n64_menu_text(&ui, title, 12, 184, white);
    const char *controls =
        replay->watching ? "A Try   Up Pause   Left/Right Step" : "Z Reset   Start Menu";
    ki_n64_menu_text(&ui, controls, 12, 196, white);
    uint16_t inputs[KI_COMBO_INPUT_HISTORY];
    const unsigned count = ki_combo_replay_inputs(replay, inputs);
    if (replay->watching) {
        ki_n64_menu_text(&ui, "Down Restart   Start/B Menu", 12, 208, white);
        draw_combo_inputs(&ui, inputs, count, 221, count - 1);
    } else {
        draw_combo_inputs(&ui, inputs, count, 208, 0);
        draw_combo_inputs(&ui, replay->history, replay->history_count, 221,
                          replay->history_count - 1);
    }
    data_cache_hit_writeback_invalidate(rows, 47 * ui.stride);
}

#pragma GCC pop_options
