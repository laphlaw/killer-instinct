/* The record screens' dimmed backdrop and the record save notice. */

static void records_notice(surface_t *fb) {
    static uint64_t eeprom_notice_until;
    const char *notice;
    if (frontend.records_initialized &&
        frontend.records_store.state == KI_N64_RECORDS_UNAVAILABLE && frontend.records.dirty) {
        const uint64_t now = get_ticks();
        if (!eeprom_notice_until) {
            eeprom_notice_until = now + 3 * TICKS_PER_SECOND;
        }
        if (now >= eeprom_notice_until) {
            return;
        }
        notice = "RECORDS NEED EEPROM 16K";
    } else {
        eeprom_notice_until = 0;
        if (!frontend.records_initialized ||
            frontend.records_store.state != KI_N64_RECORDS_IO_ERROR) {
            return;
        }
        notice = "RECORDS SAVE FAILED";
    }
    data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
    graphics_set_color(graphics_make_color(255, 255, 255, 255), 0);
    graphics_draw_text(fb, 12, 229, notice);
}

/* Recompose the outgoing canonical owner even when it was not presented.
 * The records helper dims this exact full RGBA scene once, before releasing it. */
static bool records_scene(surface_t *fb, const KiGame *g, void *context) {
    KiN64ArenaRenderer *r = context;
    assertf(r->loaded, "Records capture needs outgoing stage owner");
    ki_n64_arena_prepare(r, ki_n64_arena_camera_scroll(r->arena, g->simulation.camera_x_q8));
    if (!ki_n64_arena_compose(r, fb, g)) {
        if (ki_arena_spec(r->arena)) {
            flat_display_restore_edges(fb, camera_rows(&g->simulation));
        }
        ki_n64_arena_back(r, fb, g);
        ki_fighters_tint(fb, &g->combat.finishing, g->combat.announcer.danger_dialog);
        ki_fighters_present(g);
        ki_hit_effects_draw_state(fb, &g->simulation, &g->effects);
        ki_n64_arena_front(r, fb, g);
        ki_fighters_finish(fb, &g->combat.finishing);
    }
    ki_chicago_rooftop_finish_monitor(r->chicago_rooftop);
    ki_n64_hud_compose(fb, &g->combat.announcer, &g->hud, g->combat.round_ticks);
    ki_n64_arena_finish(r, fb);
    rspq_wait();
    return true;
}

static void sync_records_backdrop(KiN64ArenaRenderer *stage, KiSessionPhase old_phase,
                                  unsigned old_ticks) {
    bool old_backdrop = ki_n64_frontend_backdrop_screen(&frontend.session, old_phase);
    bool use_backdrop = ki_n64_frontend_backdrop_screen(&frontend.session, frontend.session.phase);
    if (!old_backdrop && use_backdrop) {
        /* The outgoing stage still owns all its scratch planes.
         * Render into a leased display, then dim-copy to the image
         * plane before closing the stage. No extra full-frame heap. */
        surface_t *capture = NULL;
        if (old_phase != KI_SESSION_VICTORY_MOVIE && old_phase != KI_SESSION_CREDITS) {
            flat_display_select(false);
            capture = display_get();
            frontend.records_capture = CachedAddr(capture->buffer);
        }
        if (!ki_n64_records_frontend_capture(&frontend, old_phase, old_ticks, &game, records_scene,
                                             stage)) {
            ki_n64_fatal("Original records backdrop capture failed");
        }
        /* The backdrop borrows the arena image plane. Publish its pixels
         * before flat stage teardown invalidates the plane's cache lines. */
        data_cache_hit_writeback(frontend.records_backdrop, 320 * 240 * sizeof(uint16_t));
        frontend.records_capture = NULL;
        if (capture) {
            flat_display_submit(capture);
        }
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("RECORDS_BACKDROP old_phase=%u old_tick=%u owned=%u bytes=153600 heap_free=%d\n",
               old_phase, old_ticks, frontend.records_backdrop_owned, heap.free);
    }
    if (old_backdrop && !use_backdrop) {
        ki_n64_records_frontend_release(&frontend);
    }
}
