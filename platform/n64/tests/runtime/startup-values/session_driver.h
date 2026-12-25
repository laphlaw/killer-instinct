#pragma once

/* Reads each expression of tests/startup_values.json from the running game. */

static unsigned startup_cpu_render(unsigned field) {
    unsigned state[6];
    ki_n64_cpu_render_state(state);
    return state[field];
}

static unsigned startup_glow(void) {
    unsigned stats[5];
    ki_n64_glow_stats(stats);
    return stats[0];
}

static unsigned startup_embers(void) {
    unsigned stats[8];
    ki_n64_ember_density_stats(stats);
    return stats[0];
}

#define STARTUP_VALUES(V)                                                                          \
    V(ki_n64_blood_mode_get())                                                                     \
    V(ki_n64_fighter_shadows_get())                                                                \
    V(fighter_draw_mode)                                                                           \
    V(ki_n64_bg_controls_get(KI_BG_HALF_MODE))                                                     \
    V(ki_n64_bg_controls_get(KI_BG_PIPELINE))                                                      \
    V(ki_n64_bg_controls_get(KI_BG_DIRECT))                                                        \
    V(ki_n64_bg_controls_get(KI_BG_SKULL_CHAMBER))                                                 \
    V(ki_n64_bg_controls_raw_allocated())                                                          \
    V(bg_sample_fast)                                                                              \
    V(background_coarse)                                                                           \
    V(freeze_background)                                                                           \
    V(ki_n64_cpu_hud_fast_get())                                                                   \
    V(startup_cpu_render(1))                                                                       \
    V(ki_n64_cpu_cache_read_get())                                                                 \
    V(startup_cpu_render(3))                                                                       \
    V(ki_n64_cpu_cache_write_get())                                                                \
    V(startup_cpu_render(5))                                                                       \
    V(fps_cache_fast)                                                                              \
    V(show_fps)                                                                                    \
    V(ki_n64_fighter_group_slots_get())                                                            \
    V(ki_n64_audio_cache_pages_get())                                                              \
    V(ki_n64_audio_catalogue_get())                                                                \
    V(ki_n64_audio_quality_get())                                                                  \
    V(ki_n64_sabrewulf_bats)                                                                       \
    V(ki_n64_glacius_frost)                                                                        \
    V(glacius_glow_on)                                                                             \
    V(startup_glow())                                                                              \
    V(cinder_ambient_half)                                                                         \
    V(startup_embers())                                                                            \
    V(show_combo_announcements)                                                                    \
    V(audio_enabled)                                                                               \
    V(ki_n64_effects_extras())                                                                     \
    V(perf_capture != NULL)                                                                        \
    V(ki_castle_rooftop_layers)                                                                    \
    V(ki_castle_rooftop_rdp)                                                                       \
    V(ki_castle_rooftop_fast)                                                                      \
    V(ki_castle_rooftop_floor_bilinear)                                                            \
    V(ki_desert_rooftop_layers)                                                                    \
    V(ki_desert_rooftop_rdp)                                                                       \
    V(ki_desert_rooftop_compact_geometry)                                                          \
    V(ki_desert_rooftop_shaped_walls)                                                              \
    V(ki_desert_rooftop_original_walls)                                                            \
    V(ki_chicago_rooftop_layers)                                                                   \
    V(ki_chicago_rooftop_rdp_fast)                                                                 \
    V(ki_chicago_rooftop_fast_fighters)                                                            \
    V(ki_chicago_rooftop_grate_bilinear)                                                           \
    V(ki_sky_platform_layers)                                                                      \
    V(ki_projected_rdp_enabled())                                                                  \
    V(ki_n64_coliseum_layers)                                                                      \
    V(ki_n64_coliseum_rdp)                                                                         \
    V(ki_n64_canyon_layers)                                                                        \
    V(ki_n64_canyon_anchors_rdp)                                                                   \
    V(ki_n64_canyon_rock_half)                                                                     \
    V(ki_n64_canyon_deck_rdp)                                                                      \
    V(ki_n64_canyon_horizon_rdp)                                                                   \
    V(ki_n64_canyon_quality)                                                                       \
    V(ki_n64_canyon_deck_tile_fit)                                                                 \
    V(ki_n64_canyon_ground_shadows)

#define STARTUP_PRINT(expression)                                                                  \
    debugf("STARTUP_VALUE %u %s\n", (unsigned)(expression), #expression);

/* Arenas without a flat background first, so that the first flat one is also
 * the first to ask for RAW. */
static const uint8_t startup_arenas[] = {5, 6, 7, 8, 9, 20, 3, 0, 1, 2, 4, 10, 11, 12, 13, 14, 15};

enum { STARTUP_ARENAS = sizeof startup_arenas, STARTUP_TICKS = 120 };

static unsigned startup_index;

static void startup_report(const char *at) {
    debugf("STARTUP_AT %s\n", at);
    STARTUP_VALUES(STARTUP_PRINT)
}

static void startup_boot(bool usb_log) {
    if (usb_log) {
        /* Give the host time to attach after a cold boot. */
        uint64_t deadline = get_ticks() + 20u * TICKS_PER_SECOND;
        while (get_ticks() < deadline) {
            ki_n64_sc64_reload_poll();
        }
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("STARTUP_RAW requested=%u menu=%u refused=%u heap_free=%d\n",
           ki_n64_bg_controls_get(KI_BG_RAW), opt_raw_target, ki_n64_bg_controls_error(),
           heap.free);
    startup_report("boot");
}

static void startup_arena(KiN64ArenaRenderer *stage, bool *stage_loaded) {
    arena = manual_arena = startup_arenas[startup_index];
    ki_n64_frontend_stop(&frontend);
    if (*stage_loaded) {
        ki_n64_arena_close(stage);
    }
    load_reserved_stage(stage, arena);
    *stage_loaded = true;
    ki_n64_arena_reset(stage, &game, characters[0], characters[1], 0);
    ki_session_init(&frontend.session, characters[0], characters[1]);
    frontend.session.phase = KI_SESSION_FIGHT;
    frontend.session.mode = KI_SESSION_VERSUS;
    frontend.session.arena = arena;
    frontend.session.records = &frontend.records;
    frontend.active = true;
    ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
}

/* Both fighters walk the same way, so the background scrolls through
 * fractional positions. */
static void startup_walk(KiTickInput *record) {
    record->held[0] = record->held[1] = game.simulation.tick < STARTUP_TICKS / 3 ? 1 : 2;
    record->pressed[0] = record->pressed[1] = 0;
}

static bool startup_between_bouts(KiN64ArenaRenderer *stage, bool *stage_loaded,
                                  KiSessionClocks clocks) {
    static bool started;
    if (startup_index == STARTUP_ARENAS) {
        ki_n64_audio_pump();
        return true;
    }
    if (started && game.simulation.tick < STARTUP_TICKS) {
        return false;
    }
    if (started) {
        char at[16];
        snprintf(at, sizeof at, "arena%u", arena);
        debugf("STARTUP_DRAWN arena=%u flat=%u raw=%u refused=%u half=%u pipeline=%u nearest=%u "
               "command=%u\n",
               arena, ki_arena_spec(arena) != NULL, ki_n64_bg_controls_get(KI_BG_RAW),
               ki_n64_bg_controls_error(), ki_n64_bg_controls_actual(0),
               ki_n64_bg_controls_actual(1), ki_n64_bg_controls_actual(2),
               ki_n64_bg_controls_actual(3));
        startup_report(at);
        if (++startup_index == STARTUP_ARENAS) {
            debugf("STARTUP_DONE arenas=%u\n", startup_index);
            return true;
        }
    }
    started = true;
    startup_arena(stage, stage_loaded);
    *clocks.audio_tick = *clocks.vi = 0;
    *clocks.previous = *clocks.frame_start = get_ticks();
    *clocks.accumulator = 0;
    ki_io_pause_ticks = 0;
    return false;
}
