#include <inttypes.h>

/* Full fights use the shipping in-memory capture and SD chunk writer. */
static void explore_full_finish(unsigned frame) {
    const ExploreCase *c = &explore_cases[explore_case_index];
    const KiSession *session = &frontend.session;
    const bool reached_result = session->phase == KI_SESSION_RESULT;
    assertf(explore_failed || (reached_result && perf_capture->pending),
            "Full bout ended without a captured result");
    const PerfBout bout = perf_capture->bout;
    const unsigned defeated =
        (game.combat.vitals[0].defeated ? 1 : 0) | (game.combat.vitals[1].defeated ? 2 : 0);
#if EXPLORE_SCANOUT
    explore_scan_report();
#endif
    ki_n64_audio_report(frame, (unsigned)game.simulation.tick);
    /* Ares has no writable SD. Keep the original reservation for the next bout. */
    const bool saved = reached_result && perf_save(true);
    if (!reached_result) {
        perf_release();
    }
    debugf("FULL_BOUT case=%u stage=%u p1=%u p2=%u seed=%u mask=%u phase=%u "
           "winner=%u defeated=%u fight_ticks=%u clock=%u tick=%u frames=%" PRIu32 " "
           "intervals=%" PRIu32 " elapsed_us=%" PRIu32 " late=%" PRIu32 " peak_us=%" PRIu32 " "
           "events=%" PRIu32 " omitted=%" PRIu32 " state=%08" PRIx32 " sound=%08" PRIx32 " "
           "sounds=%u hits=%u failed=%u saved=%u file=%s\n",
           explore_case_index, c->stage, c->p1, c->p2, c->seed, game.combat.cpu_mask,
           session->phase, session->winner, defeated, session->fight_ticks, session->clock_ticks,
           (unsigned)game.simulation.tick, bout.frames, bout.intervals, bout.elapsed_us, bout.late,
           bout.peak_us, bout.events, bout.omitted_events, explore_state, explore_sound,
           explore_sounds, explore_hits, explore_failed, saved, perf_path);
}

static bool explore_full_submit(unsigned cpu_us, unsigned draw_us, unsigned sprite_us,
                                unsigned hud_us) {
    const unsigned input[2] = {
        original_cpu.published[0] | (original_cpu.published[1] << 8),
        original_cpu.published[4] | (original_cpu.published[5] << 8),
    };
    perf_submit(&game, &frontend.session, input, cpu_us, draw_us, sprite_us, hud_us);
    return true;
}
