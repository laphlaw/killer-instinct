/* Developer shortcuts. Practice handles its own Z bindings in update_player_menu. */

#define Z_PRESSED(frame, button)                                                                   \
    (((frame)->held[0].z && (frame)->edge[0].button) ||                                            \
     ((frame)->held[1].z && (frame)->edge[1].button))
#define Z_PRESSED_WITH(frame, button, modifier)                                                    \
    (((frame)->held[0].z && (frame)->edge[0].button && (frame)->held[0].modifier) ||               \
     ((frame)->held[1].z && (frame)->edge[1].button && (frame)->held[1].modifier))

static void go_to_frontend(GameLoop *loop, bool title) {
    loop->player_menu.practice.active = false;
    ki_n64_boxing_gym_audio_leave();
    if (frontend.active && !title) {
        loop->input.menu_back = true;
        return;
    }
    close_stage(loop);
    if (!frontend.active) {
        manual_arena = arena;
    }
    if (title) {
        ki_n64_frontend_title(&frontend, characters);
    } else {
        ki_n64_frontend_start(&frontend, characters);
    }
    loop->debug.demo = 0;
    loop->ui.capture = false;
    loop->clock.accumulator = 0;
    loop->clock.previous = get_ticks();
    debugf("UI_ENTER stage=%u original_cpu=%u\n", arena, cpu_p2);
}

static void toggle_deck_renderer(const GameLoop *loop, GameFrame *frame) {
    bool toggle = false;
    if (loop->stage_loaded && arena == KI1_STAGE_CANYON) {
        for (unsigned p = 0; p < 2; ++p) {
            if (frame->held[p].z && frame->edge[p].r && !frame->held[p].d_left &&
                !frame->held[p].d_right) {
                frame->edge[p].r = false;
                toggle = true;
            }
        }
    }
    if (toggle) {
        opt_toggle_canyon_renderer(true, "shortcut");
    }
}

static void toggle_extras(const GameLoop *loop) {
    if (loop->stage_loaded && arena == KI1_STAGE_CHICAGO_ROOFTOP) {
        ki_n64_effects_set_extras(1);
        debugf("FX_OPTIONS extras=1 stage=7 feedback_full=1\n");
    } else {
        ki_n64_effects_set_extras(!ki_n64_effects_extras());
    }
    debugf("FX_OPTIONS extras=%u projectiles_visible=1 simulation_unchanged=1\n",
           ki_n64_effects_extras());
}

static void toggle_audio(GameLoop *loop) {
    LoopClock *clock = &loop->clock;
    ki_n64_boxing_gym_audio_leave();
    audio_enabled = !audio_enabled;
    if (audio_enabled && !options_open) {
        uint64_t restart_begin = get_ticks();
        ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
        /* A synchronous decoder restart is setup time, like stage I/O.
         * Keep already-due simulation debt, but do not turn reset wall
         * time into thousands of catch-up ticks on the next frame. */
        uint64_t restart_end = get_ticks();
        clock->previous += restart_end - restart_begin;
        clock->last_frame_start += restart_end - restart_begin;
        debugf("AUDIO_RESTART_PAUSE us=%u debt_ticks=%llu\n",
               TIMER_MICROS(restart_end - restart_begin),
               (unsigned long long)(clock->accumulator / clock->tick_denominator));
    }
    debugf("AUDIO_MODE enabled=%u frame=%u tick=%u\n", audio_enabled, loop->frame_count,
           (unsigned)simulation->tick);
}

/* Returns whether player 2 changed hands. */
static bool toggle_second_cpu(void) {
    if (!cpu_p2 && !ki_arcade_ai_stage_supported(arena)) {
        opt_note("STAGE UNAVAILABLE WITH ARCADE CPU");
        debugf("CPU_STAGE_REFUSED arena=%u source=shortcut\n", arena);
        return false;
    }
    cpu_p2 = !cpu_p2;
    return true;
}

static bool change_fighters(const GameFrame *frame) {
    bool changed = false;
    for (unsigned p = 0; p < 2; ++p) {
        if (frame->held[p].z && (frame->edge[p].d_down || frame->edge[p].d_up)) {
            characters[p] = (characters[p] + (frame->edge[p].d_down ? 1 : KI_CHARACTER_COUNT - 1)) %
                            KI_CHARACTER_COUNT;
            changed = true;
        }
    }
    return changed;
}

static unsigned next_arena(const GameFrame *frame) {
    static const unsigned arena_cycle[] = {
        KI1_STAGE_BOXING_GYM,      KI1_STAGE_MOUNTAIN_TEMPLE, KI1_STAGE_INDUSTRIAL_WAREHOUSE,
        KI1_STAGE_TIGER_SHRINE,    KI1_STAGE_ALTAR,           KI1_STAGE_LAVA_BRIDGE,
        KI1_STAGE_CASTLE_INTERIOR, KI1_STAGE_MOUNTAIN_SHRINE, KI1_STAGE_CASTLE_ENTRANCE,
        KI1_STAGE_SKULL_CHAMBER,   KI1_STAGE_CHICAGO_ALLEY};
    if (Z_PRESSED_WITH(frame, start, d_right)) {
        return KI1_STAGE_INDUSTRIAL_WAREHOUSE;
    }
    if (Z_PRESSED_WITH(frame, start, d_left)) {
        for (unsigned i = 0; i < sizeof arena_cycle / sizeof *arena_cycle; ++i) {
            if (arena_cycle[i] == arena) {
                return arena_cycle[(i + 1) % (sizeof arena_cycle / sizeof *arena_cycle)];
            }
        }
    }
    return arena == KI1_STAGE_MOUNTAIN_TEMPLE ? KI1_STAGE_BOXING_GYM : KI1_STAGE_MOUNTAIN_TEMPLE;
}

static void restart_fight(GameLoop *loop, const GameFrame *frame, bool demo,
                          unsigned requested_arena) {
    loop->player_menu.practice.active = false;
    if (requested_arena != arena) {
        ki_n64_arena_close(&loop->stage);
        arena = requested_arena;
        load_reserved_stage(&loop->stage, arena);
        ki_n64_arena_serial_profile(&loop->stage, loop->debug.profile);
    }
    manual_arena = arena;
    reset_arena_fight(&loop->stage, cpu_p2 ? 2 : 0);
    simulation->stage = arena;
    loop->clock.accumulator = 0;
    loop->last_audio_tick = (unsigned)simulation->tick;
    memset(&original_cpu, 0, sizeof original_cpu);
    cpu_difficulty = (KiCpuAiDifficultyState){0};
    begin_original_cpu(false, 0);
    effective_held[0] = effective_held[1] = 0;
    drop_fight_input(&loop->input);
    loop->debug.demo = demo ? ((frame->held[0].d_left || frame->held[1].d_left) ? 1 : 2) : 0;
    if (audio_enabled) {
        ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
    }
    loop->clock.previous = get_ticks();
    ki_io_pause_ticks = 0;
    debugf("RESET demo=%u vi=%u character1=%u character2=%u stage=%u original_cpu=%u "
           "cpu_mask=%u\n",
           loop->debug.demo, vi_count, characters[0], characters[1], arena, cpu_p2,
           game.combat.cpu_mask);
}

static void toggle_renderer_profile(GameLoop *loop) {
    if (loop->stage_loaded && arena == KI1_STAGE_CANYON) {
        opt_toggle_rock_quality();
    } else if (loop->stage_loaded && arena == KI1_STAGE_SKY_PLATFORM && !frontend.active) {
        debugf("SKY_RDP_TOGGLE enabled=%u tick=%u\n", ki_projected_rdp_toggle(),
               (unsigned)simulation->tick);
    } else {
        loop->debug.profile = !loop->debug.profile;
        if (loop->stage_loaded) {
            ki_n64_arena_serial_profile(&loop->stage, loop->debug.profile);
        }
    }
}

/* Shortcuts that start another fight: the demo, the fighters, the arena and the CPU. */
static void run_fight_shortcuts(GameLoop *loop, const GameFrame *frame, bool demo) {
    const bool cpu = Z_PRESSED(frame, c_up) && toggle_second_cpu();
    const bool roster = change_fighters(frame);
    const bool change_arena = Z_PRESSED(frame, start);
    unsigned requested_arena = frontend.active ? manual_arena : arena;
    if (change_arena) {
        requested_arena = next_arena(frame);
    }
    /* Retained replay always starts from its original TJ/Fulgore arena. */
    if (demo) {
        characters[0] = KI_CHARACTER_COMBO;
        characters[1] = KI_CHARACTER_FULGORE;
        cpu_p2 = false;
        if (!Z_PRESSED_WITH(frame, r, d_right)) {
            requested_arena = KI1_STAGE_MOUNTAIN_TEMPLE;
        }
    }
    const bool leave_ui = frontend.active && (demo || roster || cpu || change_arena);
    if (leave_ui) {
        ki_n64_boxing_gym_audio_leave();
        ki_n64_frontend_stop(&frontend);
        if (!loop->stage_loaded) {
            arena = requested_arena;
            load_reserved_stage(&loop->stage, arena);
            loop->stage_loaded = true;
        }
    }
    if (!frontend.active &&
        (frame->edge[0].start || frame->edge[1].start || demo || roster || cpu || leave_ui)) {
        restart_fight(loop, frame, demo, requested_arena);
    }
}

static void run_debug_shortcuts(GameLoop *loop, GameFrame *frame) {
    /* Z+Start has already been handled. Never interpret unbound Practice chords
     * on either controller as developer commands. */
    if (frame->audio_toggle) {
        toggle_audio(loop);
    }
    if (loop->player_menu.practice.active) {
        return;
    }
    const bool title = Z_PRESSED(frame, c_left);
    if (title || Z_PRESSED(frame, c_down)) {
        go_to_frontend(loop, title);
    }
    toggle_deck_renderer(loop, frame);
    const bool demo = Z_PRESSED(frame, r);
    frame->hash_edge = Z_PRESSED(frame, a);
    if (frame->hash_edge && frontend.active) {
        loop->ui.capture = !loop->ui.capture;
        debugf("UI_CAPTURE enabled=%u\n", loop->ui.capture);
    }
    if (Z_PRESSED(frame, c_right)) {
        toggle_extras(loop);
        toggle_audio(loop);
    }
    run_fight_shortcuts(loop, frame, demo);
    if (Z_PRESSED(frame, l)) {
        toggle_renderer_profile(loop);
    }
    if (Z_PRESSED(frame, b)) {
        loop->debug.boxes = !loop->debug.boxes;
    }
}
