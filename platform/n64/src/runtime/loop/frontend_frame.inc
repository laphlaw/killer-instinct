/* A frame of the front end: menus, movies, still pictures and the ladder. */

static bool same_picture(const OpeningPicture *a, const OpeningPicture *b) {
    return a->active && b->active && a->versus == b->versus && a->cycle == b->cycle &&
           a->scene == b->scene && a->picture == b->picture;
}

/* Victory sounds are authored on picture boundaries. If PCM is queued, use the rest of this
 * held picture to finish more pages before the next cue. */
static void preload_after_victory(const LoopClock *clock, uint64_t prefetch_limit) {
    const unsigned ticks_to_picture =
        KI_MOVIE_VICTORY_FRAME_TICKS - frontend.session.phase_ticks % KI_MOVIE_VICTORY_FRAME_TICKS;
    const uint64_t picture_limit =
        prefetch_limit + (ticks_to_picture - 1) * clock->tick_denominator;
    while (clock_due(clock) < (!audio_enabled || ki_n64_audio_pending_us() >= 40000
                                   ? picture_limit
                                   : prefetch_limit) &&
           ki_n64_frontend_preload_after_victory(&frontend)) {
        pump_audio();
    }
}

/* Leave the current tick's portraits and audio first claim on CPU time.
 * The ladder uses only backdrop zero. The remaining flash images stay idle
 * until the match takes over the bank or a challenger reloads selection. */
static void preload_ladder_stage(const LoopClock *clock) {
    /* Reserve the last two milliseconds for the final pose and audio. */
    const uint64_t limit = clock->tick_denominator - TICKS_FROM_MS(2) * TICK_RATE_UHZ;
    const KiSession *session = &frontend.session;
    if (session->mode != KI_SESSION_ARCADE || !frontend.ui || options_open ||
        (session->phase != KI_SESSION_LADDER && session->phase != KI_SESSION_VERSUS_MOVIE) ||
        clock_due(clock) >= limit) {
        return;
    }
    if (!frontend.stage_preload_attempted) {
        uint32_t draw = ki_session_next_ladder_random(session);
        unsigned target =
            session->fixed_arena ? session->arena : ki_session_arena(session->characters[1], draw);
        if (!session->fixed_arena && ki_n64_ladder_alternate_stages() && (draw & 1u)) {
            target = ki_n64_ladder_alternate(target);
        }
        frontend.stage_preload_attempted = true;
        frontend.preload_arena = target;
        size_t offset = (ki_selection_flash_offset(&frontend.selection) + 15) & ~(size_t)15;
        size_t end = (uint8_t *)frontend.art - (uint8_t *)frontend.ui;
        const KiArenaSpec *spec = ki_n64_arena_spec(target);
        if (spec && spec->path && offset && offset < end) {
            frontend.stage_preload =
                ki_n64_stage_preload_begin(spec->path, (uint8_t *)frontend.ui + offset,
                                           end - offset, &frontend.selection_flash_borrowed);
        }
    }
    while (frontend.stage_preload && clock_due(clock) < limit &&
           ki_n64_stage_preload_step(frontend.stage_preload)) {
        pump_audio();
    }
}

/* The picture on screen stays until the next tick: read ahead meanwhile. */
static void hold_picture(const LoopClock *clock, const OpeningPicture *opening) {
    if (opening->prepare) {
        ki_n64_opening_prepare(opening->prepare - 1, frontend.media);
        pump_audio();
    }
    const uint64_t prefetch_limit = clock->tick_denominator - TICKS_FROM_MS(3) * TICK_RATE_UHZ;
    if (frontend.session.phase == KI_SESSION_VICTORY_MOVIE) {
        preload_after_victory(clock, prefetch_limit);
    }
    while (opening->scene != CART_CREDITS_PICTURE &&
           !(frontend.extras_playing && frontend.extras_transport.paused) &&
           clock_due(clock) < prefetch_limit) {
        const bool portraits = opening->versus || opening->scene == CART_LADDER_HOLD_PICTURE;
        const unsigned *shown = opening->scene == CART_EXTRAS_VERSUS_PICTURE
                                    ? (const unsigned[2]){opening->cycle, opening->cycle}
                                    : frontend.session.characters;
        bool prefetched = portraits ? ki_n64_cart64_versus_prefetch(frontend.frames, shown)
                                    : ki_n64_cart64_movie_prefetch(frontend.media);
        if (!prefetched) {
            break;
        }
        pump_audio();
    }
    preload_ladder_stage(clock);
    while (clock_due(clock) < clock->tick_denominator) {
        pump_audio();
    }
}

/* Decode in slices and leave the previous frame on screen if the next audio tick comes due
 * before this picture is ready. */
static bool prepare_ending_picture(const LoopClock *clock, const OpeningPicture *opening) {
    const unsigned clip = ki_ending_clip_index(opening->scene);
    uint64_t limit = clock->tick_denominator;
    if (clip < 6 && !opening->picture) {
        /* Opening the decoder can consume the last tick of Eyedol's first
         * picture. Finish it while queued audio covers one more tick. The
         * next update still runs every elapsed session and audio tick. */
        unsigned local;
        const KiEndingSceneInfo *scene = ki_n64_frontend_ending_scene(&frontend, &local);
        if (scene && local + 1 == scene->cadence &&
            (!audio_enabled || ki_n64_audio_pending_us() >= 40000)) {
            limit += clock->tick_denominator;
        }
    }
    bool ready;
    do {
        ready = ki_n64_cart64_ending_prepare(frontend.media, clip, opening->picture,
                                             frontend.extras_playing);
        pump_audio();
    } while (!ready && clock_due(clock) < limit);
    return ready;
}

/* Returns how long the drawing took, in microseconds. */
static unsigned draw_frontend(GameLoop *loop, const GameFrame *frame, surface_t *fb) {
    LoopUi *ui = &loop->ui;
    uint64_t draw_start = get_ticks();
    if (frame->skipped_ladder && audio_enabled) {
        ki_n64_audio_load_begin();
    }
    bool hash_ui = ui->capture && (frame->hash_edge || loop->frame_count % 30 == 0 ||
                                   ui->phase != (unsigned)frontend.session.phase);
    if (ui->capture && frontend.session.phase == KI_SESSION_SELECT &&
        ui->backdrop != frontend.selection_lightning.frame) {
        hash_ui = true;
    }
    ui->backdrop = frontend.selection_lightning.frame;
    ki_n64_frontend_draw(&frontend, fb, hash_ui);
    if (frame->skipped_ladder) {
        /* The final portraits decode through the skipped frames.
         * Keep that loading interval outside the session clock. */
        if (audio_enabled) {
            ki_n64_audio_load_end();
        }
        loop->clock.previous += get_ticks() - draw_start;
    }
    ui->phase = frontend.session.phase;
    return TIMER_MICROS(get_ticks() - draw_start);
}

static void report_frontend(const GameLoop *loop, const GameFrame *frame, unsigned draw_us) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("UI_STATE frame=%u tick=%u phase=%u phase_tick=%u character1=%u "
           "character2=%u palette1=%u palette2=%u confirmed1=%u confirmed2=%u "
           "heap_free=%d heap_fragmented=%d draw_us=%u interval_us=%u mode=%u bout=%u "
           "ladder_scroll=%d\n",
           loop->frame_count, frontend.session.ticks, frontend.session.phase,
           frontend.session.phase_ticks, frontend.session.characters[0],
           frontend.session.characters[1], frontend.session.palettes[0],
           frontend.session.palettes[1], frontend.session.confirmed[0],
           frontend.session.confirmed[1], heap.free, heap.fragmented, draw_us, frame->interval_us,
           frontend.session.mode, frontend.session.bout, frontend.session.ladder_scroll);
}

static void run_frontend_frame(GameLoop *loop, const GameFrame *frame) {
    LoopUi *ui = &loop->ui;
    const OpeningPicture opening = opening_picture(&frontend);
    const bool picture_unchanged = same_picture(&ui->opening, &opening);
    const bool transport_changed = frontend.extras_revision != ui->extras_revision;
    if (picture_unchanged && !ui->capture && !options_open && !transport_changed) {
        hold_picture(&loop->clock, &opening);
        return;
    }
    /* Cartridge movies render directly to the framebuffer in the viewer.
     * Retain the finished pictures in the borrowed menu planes so a step
     * can present one while the decoder stays at its furthest picture.
     * Credits use a menu plane as their own raster cache. */
    uint16_t *const history[] = {frontend.media_scratch, frontend.records_scratch};
    const bool cache_movie = frontend.extras_playing && opening.active &&
                             opening.scene != CART_CREDITS_PICTURE && !ui->capture && history[0] &&
                             history[1];
    uint16_t *cached = NULL;
    if (cache_movie) {
        for (unsigned i = 0; i < sizeof history / sizeof *history; ++i) {
            if (same_picture(&ui->extras_history[i], &opening)) {
                cached = history[i];
                break;
            }
        }
    }
    if (!cached && opening.ending && !prepare_ending_picture(&loop->clock, &opening)) {
        return;
    }
    const bool ladder_scrolling =
        frontend.session.phase == KI_SESSION_LADDER && frontend.session.ladder_scroll > 0;
    /* Reserve a free draw surface while the next scroll step waits
     * for scanout. Keep duplicate steps out of the display queue. */
    if (ladder_scrolling && !ui->capture && ui->ladder_scroll == frontend.session.ladder_scroll) {
        return;
    }
    flat_display_select(opening.active || ladder_scrolling);
    /* Keep advancing audio when the VI queue is full. Keep the last
     * submitted key until a new draw succeeds. */
    const bool movie_clock = opening.ending || opening.scene == CART_CREDITS_PICTURE;
    const bool sound_test = ki_n64_sound_test_playing(&frontend);
    const bool storm_title = frontend.session.phase == KI_SESSION_TITLE &&
                             frontend.title_storm_loaded && !frontend.extras_playing &&
                             !options_open;
    const bool nonblocking = opening.attract || movie_clock || sound_test || storm_title;
    surface_t *fb = nonblocking ? display_try_get() : display_get();
    if (!fb) {
        if (movie_clock || sound_test || storm_title) {
            pump_audio();
        }
        return;
    }
    ui->opening = opening;
    ui->extras_revision = frontend.extras_revision;
    if (loop->usb_log && frontend.session.phase == KI_SESSION_SELECT && !options_open &&
        !ui->capture && !frame->held[0].z && !frame->held[1].z) {
        quiet_usb_log = true;
    }
    unsigned draw_us = 0;
    uint16_t *pixels = CachedAddr(fb->buffer);
    if (cached) {
        if (!stage_decode_rsp_copy_frame(cached, pixels)) {
            memcpy(pixels, cached, 320 * 240 * sizeof *pixels);
            data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
        }
    } else {
        draw_us = draw_frontend(loop, frame, fb);
        if (cache_movie) {
            const unsigned slot = ui->extras_history_next;
            if (!stage_decode_rsp_copy_frame(pixels, history[slot])) {
                memcpy(history[slot], pixels, 320 * 240 * sizeof *pixels);
            }
            ui->extras_history[slot] = opening;
            ui->extras_history_next = (slot + 1) % (sizeof history / sizeof *history);
        }
    }
    ui->ladder_scroll = ladder_scrolling ? frontend.session.ladder_scroll : -1;
    records_notice(fb);
    flat_display_submit(fb);
    if (opening.scene == CART_VICTORY_PICTURE) {
        const bool continuous =
            !options_open &&
            (!frontend.extras_playing || (!frontend.extras_transport.paused && !transport_changed));
        ki_n64_cart64_victory_submitted(frontend.media, !picture_unchanged, continuous);
    }
    ++loop->frame_count;
    pump_game_audio();
    if (frontend.session.phase == KI_SESSION_VERSUS_MOVIE ||
        frontend.session.phase == KI_SESSION_MATCH_LOAD) {
        ki_n64_audio_handoff_portraits(frontend.session.phase == KI_SESSION_VERSUS_MOVIE);
    }
    if (!opening.active || ui->capture) {
        report_frontend(loop, frame, draw_us);
    }
    if (KI_SESSION_TELEMETRY(loop->frame_count % 60 == 0)) {
        ki_n64_audio_report(loop->frame_count, frontend.session.ticks);
    }
    if (frontend.session.phase == KI_SESSION_VERSUS_MOVIE) {
        /* Prefetch during the remainder of the presentation tick as well as
         * the following held tick, with audio serviced between decoder slices. */
        hold_picture(&loop->clock, &opening);
    } else if (ladder_scrolling) {
        preload_ladder_stage(&loop->clock);
    }
}
