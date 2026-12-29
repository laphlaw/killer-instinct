#pragma once

/* Press Start at the front end only. Leave the ladder and VS movies untouched. */
static void ladder_controls(joypad_buttons_t held[2], joypad_buttons_t edge[2],
                            unsigned *connected) {
    static unsigned prior_phase = UINT32_MAX, phase_frames;
    const KiSession *session = &frontend.session;
    if (prior_phase != session->phase) {
        prior_phase = session->phase;
        phase_frames = 0;
    }
    ++phase_frames;
    memset(held, 0, 2 * sizeof *held);
    memset(edge, 0, 2 * sizeof *edge);
    *connected = 1;
    if ((session->phase == KI_SESSION_TITLE || session->phase == KI_SESSION_SELECT ||
         session->phase == KI_SESSION_ATTRACT_MOVIE) &&
        phase_frames % 12 == 0) {
        held[0].start = edge[0].start = 1;
    }
}

/* Give the regular fight 30 ticks, then force a timeout win. Keep the normal
 * result, victory, stage load and next opponent transitions. */
static void ladder_shorten_fight(void) {
    static unsigned shortened;
    KiSession *session = &frontend.session;
    if (session->phase != KI_SESSION_FIGHT || session->fight_ticks < 30 ||
        session->bout != shortened) {
        return;
    }
    ki_practice_set_dummy_health(&game, KI_P2_SECOND_BAR, (unsigned[]){100, 5});
    session->clock_ticks = KI_SESSION_TIME * KI_SESSION_SECOND;
    game.match_clock = 0;
    ++shortened;
    debugf("QA_LADDER_SHORTEN bout=%u fight_ticks=%u\n", session->bout, session->fight_ticks);
}
