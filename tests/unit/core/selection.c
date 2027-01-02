#include "runtime/session.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tick(KiSession *session, unsigned p1, unsigned p2, unsigned attacks) {
    static KiGame game;
    unsigned held[] = {p1, p2}, pressed[] = {attacks, 0}, output[2];
    assert(!ki_session_step(session, &game, held, pressed, false, false, output));
}

static unsigned spin(unsigned seed, unsigned previous) {
    KiSession session;
    ki_session_init(&session, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE);
    session.mode = KI_SESSION_VERSUS;
    session.rng = seed;
    session.previous_pick[0] = previous;
    ki_session_cabinet_input(&session, 0, 1);
    tick(&session, 4, 0, 0);
    unsigned duration = session.spin[0].duration;
    assert(duration >= 77 && duration <= 115);
    /* Release Up and try to interrupt the spin. P2 can still pick normally. */
    ki_session_cabinet_input(&session, 0, 3);
    tick(&session, 0, 0, 16);
    assert(!session.confirmed[0] && session.confirmed[1]);
    unsigned changes = 0;
    for (unsigned t = 2; t < duration; ++t) {
        unsigned before = session.characters[0];
        assert(session.phase == KI_SESSION_SELECT && !session.confirmed[0]);
        tick(&session, 0, 0, 0);
        changes += before != session.characters[0];
    }
    assert(changes >= 2 * KI_CHARACTER_COUNT);
    assert(session.phase == KI_SESSION_CONFIRM && session.confirmed[0]);
    assert(session.palettes[0] == 0 && session.characters[1] == KI_CHARACTER_FULGORE);
    assert(session.previous_pick[0] == session.characters[0] + 1);
    return session.characters[0];
}

static void start_at_idle_timeout(void) {
    KiSession session;
    ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
    session.home_attract = true;
    session.attract_media_available = true;
    session.idle_ticks = KI_SESSION_ATTRACT_IDLE_TICKS - 1;
    KiSession idle = session;
    tick(&idle, 0, 0, 0);
    assert(ki_session_attract(&idle));

    ki_session_cabinet_input(&session, 0, 1);
    tick(&session, 0, 0, 0);
    assert(session.phase == KI_SESSION_CONFIRM && session.confirmed[0]);
    assert(session.idle_ticks == 0);
}

static void cabinet_continue(unsigned owner, unsigned player) {
    KiSession session;
    ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
    session.cabinet = true;
    session.cabinet_freeplay = true;
    session.input_player = owner;
    session.phase = KI_SESSION_CONTINUE;
    session.bout = 4;
    memcpy(session.ladder_initials, "ABC", 4);
    ki_session_cabinet_input(&session, 0, 1u << player);
    tick(&session, 0, 0, 0);
    assert(session.phase == KI_SESSION_SELECT && session.continuing && session.bout == 4);
    assert(session.input_player == player);
    assert(!strcmp(session.ladder_initials, owner == player ? "ABC" : ""));
}

static void speed_selection(void) {
    KiSession s;
    for (unsigned ports = 0; ports < 4; ++ports) {
        ki_session_init_arcade(&s, KI_CHARACTER_COMBO);
        s.phase = KI_SESSION_VERSUS_MOVIE;
        tick(&s, ports & 1 ? 0x72 : 0x73, 0x70, 0);
        tick(&s, 0, 0, 0);
        tick(&s, 0xf2, ports & 2 ? 0x72 : 0x71, 0);
        s.portrait_starts = 3;
        tick(&s, 0, 0, 0);
        tick(&s, ports & 2 ? 8 : 24, ports & 1 ? 8 : 10, 0);
        assert(s.breaker_ports == ((ports >> 1) | ((ports & 1) << 1)));
        s.portrait_starts = 0;
        while (s.phase == KI_SESSION_VERSUS_MOVIE) {
            tick(&s, 0, 0, 0);
        }
        assert(s.phase == KI_SESSION_MATCH_LOAD && s.speed_ports == ports);
        s.phase = KI_SESSION_CONFIRM;
        s.phase_ticks = KI_SESSION_CONFIRM_TICKS - 1;
        tick(&s, 0, 0, 0);
        assert(s.phase == KI_SESSION_LADDER && !s.speed_ports && !s.breaker_ports);
        tick(&s, 0x72, 0x72, 0x70);
        assert(s.phase == KI_SESSION_MATCH_LOAD && !s.speed_ports);
    }
    ki_session_init(&s, KI_CHARACTER_JAGO, KI_CHARACTER_COMBO);
    s.mode = KI_SESSION_VERSUS;
    s.phase = KI_SESSION_VERSUS_MOVIE;
    tick(&s, 0x72, 0x72, 0);
    assert(!s.speed_ports);
}

static void opening_portraits(void) {
    KiSession s;
    for (unsigned opponent = 0; opponent < KI_CHARACTER_COUNT; ++opponent) {
        for (unsigned owner = 0; owner < 2; ++owner) {
            ki_session_init(&s, KI_CHARACTER_COMBO, opponent);
            s.phase = KI_SESSION_LADDER;
            s.ladder_hold = 1;
            s.input_player = owner;
            tick(&s, 0, 0, 0);
            assert(s.phase == KI_SESSION_VERSUS_MOVIE);
            bool timed = opponent == KI_CHARACTER_SABREWULF && !owner;
            assert(!!s.portrait_long == timed);
            unsigned duration = timed ? 97 : 94;
            for (unsigned t = 0; t < duration; t++) {
                assert(s.phase == KI_SESSION_VERSUS_MOVIE);
                unsigned picture = timed && t >= 88 ? 44 + (t - 88) / 3 : t / 2;
                assert(ki_session_portrait_tick(&s) / 2 == picture);
                unsigned logo = timed ? (picture < 4 ? 0 : (picture - 3) * 2) : 2 * (picture + 1);
                assert(ki_session_portrait_logo(&s) == (logo < 41 ? logo : 41));
                assert(ki_session_portrait_logo_start(&s) == (timed && t == 8));
                if (timed) {
                    /* The first two presses miss the option read by one tick.
                     * Then each player confirms at a different poll. */
                    tick(&s, t == 89 || t == 93 ? 0x72 : 0, t == 92 || t == 96 ? 0x72 : 0, 0);
                    assert(s.speed_ports == ((t >= 93) | ((t >= 96) << 1)));
                } else {
                    tick(&s, 0, 0, 0);
                }
            }
            assert(s.phase == KI_SESSION_MATCH_LOAD);
        }
    }
}

int main(void) {
    opening_portraits();
    speed_selection();
    start_at_idle_timeout();
    for (unsigned owner = 0; owner < 2; ++owner) {
        cabinet_continue(owner, owner);
        cabinet_continue(owner, owner ^ 1);
    }
    unsigned seen = 0;
    for (unsigned seed = 1; seed <= 32; ++seed) {
        unsigned fighter = spin(seed, 0);
        assert(fighter < KI_CHARACTER_COUNT);
        seen |= 1u << fighter;
    }
    assert(seen == (1u << KI_CHARACTER_COUNT) - 1);
    unsigned first = spin(1, 0);
    assert(spin(1, first + 1) != first);

    KiSession session;
    ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
    session.cabinet = true;
    session.input_player = 1;
    ki_session_cabinet_input(&session, 0, 2);
    tick(&session, 0, 4, 0);
    assert(session.spin[0].duration && !session.confirmed[0]);
    for (unsigned i = 0; i < 115 && session.phase == KI_SESSION_SELECT; ++i) {
        tick(&session, 0, 0, 0);
    }
    assert(session.phase == KI_SESSION_CONFIRM);
    assert(session.previous_pick[1] == session.characters[0] + 1);

    ki_session_init_arcade(&session, KI_CHARACTER_JAGO);
    tick(&session, 4, 0, 16);
    assert(session.phase == KI_SESSION_CONFIRM && session.characters[0] == KI_CHARACTER_JAGO);
    puts("Random selection passed for both sides and all eleven fighters");
}
