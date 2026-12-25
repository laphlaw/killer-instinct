#pragma once

static void versus_script(joypad_buttons_t held[2], joypad_buttons_t edge[2], unsigned *connected,
                          unsigned frame, unsigned tick) {
    /* Diagnostic ROM only. Feed the normal controller path without
     * editing session phases, timers, audio state, or fighter choices. */
    static unsigned qa_phase = UINT32_MAX, qa_frames, qa_menu_edges, qa_finish, qa_gaps;
    const unsigned page = KI_CRASH_CONTEXT_ADDRESS + KI_CRASH_CART_BYTES + 64;
    if (qa_phase == UINT32_MAX && ki_crash_cart_ready) {
        io_write(page, 0);
    }
    const unsigned phase = frontend.session.phase;
    if (qa_phase != phase) {
        qa_phase = phase;
        qa_frames = 0;
    }
    ++qa_frames;
    memset(held, 0, 2 * sizeof *held);
    memset(edge, 0, 2 * sizeof *edge);
    *connected = 1;
    if (phase == KI_SESSION_ATTRACT_MOVIE && frontend.session.phase_ticks >= 720) {
        edge[0].start = held[0].start = 1;
    }
    if ((phase == KI_SESSION_TITLE || phase == KI_SESSION_SELECT) && qa_frames == 12) {
        edge[0].start = held[0].start = 1;
    }
    if (phase == KI_SESSION_FIGHT && qa_frames == 1) {
        qa_gaps = ki_n64_audio_gap_count();
    }
    if (phase == KI_SESSION_FIGHT && qa_frames > 20 && qa_frames % 24 == 0 && qa_menu_edges < 6) {
        edge[0].start = held[0].start = 1;
        ++qa_menu_edges;
    }
    if (qa_menu_edges == 6 && !options_open && ++qa_finish == 24) {
        if (ki_crash_cart_ready) {
            const KiN64AudioHandoff audio = ki_n64_audio_handoff_snapshot();
            io_write(page + 4, frontend.versus_frames);
            io_write(page + 8, frontend.versus_max_interval_us);
            io_write(page + 12, qa_menu_edges);
            io_write(page + 16, tick);
            io_write(page + 20, audio.scan_confirmed);
            io_write(page + 24, audio.scan_to_music_us);
            io_write(page + 28, audio.load_us);
            io_write(page + 32, audio.queued_pcm_us);
            io_write(page + 36, audio.music_tick);
            io_write(page + 40, audio.fight_cue_tick);
            io_write(page + 44, audio.fight_tick);
            io_write(page + 48, qa_gaps);
            io_write(page, 0x4b495632); /* KIV2 */
        }
        ki_n64_audio_handoff_report();
        ki_n64_audio_report(frame, frontend.session.ticks);
        debugf("QA_CART_VERSUS_COMPLETE menu_edges=%u game_tick=%u\n", qa_menu_edges, tick);
    }
}
