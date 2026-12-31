#include "runtime/session.h"
#include "runtime/attract.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static KiSession s;
static KiGame g;
static unsigned held[2], pressed[2], out[2];

static bool step(bool enter, bool back) {
    return ki_session_step(&s, &g, held, pressed, enter, back, out);
}

static void init(void) {
    memset(&g, 0, sizeof(g));
    memset(held, 0, sizeof(held));
    memset(pressed, 0, sizeof(pressed));
    ki_session_init(&s, 1, 3);
}

static void idle(void) {
    for (unsigned i = 0; i < KI_SESSION_ATTRACT_IDLE_TICKS; ++i) {
        assert(!step(false, false));
        assert(out[0] == 0 && out[1] == 0);
        if (i + 1 < KI_SESSION_ATTRACT_IDLE_TICKS) {
            assert(s.phase == KI_SESSION_SELECT);
        }
    }
    assert(s.phase == KI_SESSION_ATTRACT_MOVIE);
}

static void check_movie_timing(void) {
    /* Default v1.5d cold boot, measured in vblanks from the first scene. */
    static const unsigned motion[] = {253, 442, 226, 246, 291, 238, 228, 183, 243, 300};
    assert(ki_attract_arcade_demo_tick(0, 0) == 4300);
    assert(ki_attract_scene_frame_tick(3, 209) == 449);
    assert(ki_attract_scene_frame_tick(5, 91) == 200); /* Title sound cue. */
    for (unsigned scene = 0; scene < KI_ATTRACT_SCENES; ++scene) {
        unsigned frames = ki_attract_scenes[scene].frames;
        if (scene >= 6) {
            unsigned span = motion[scene - 6];
            assert(ki_attract_story_step(scene, span - 1) == frames - 1);
            assert(ki_attract_story_step(scene, span) == frames);
            assert(ki_attract_story_step(scene, span + 2) == frames + 1);
        }
        for (unsigned frame = 0; frame < frames; ++frame) {
            unsigned tick = ki_attract_scene_frame_tick(scene, frame);
            assert(ki_attract_scene_frame(scene, tick) == frame + 1);
            if (frame) {
                assert(ki_attract_scene_frame(scene, tick - 1) == frame);
            }
        }
        unsigned last = ki_attract_arcade_scene_ticks(0, scene) - 1;
        assert(ki_attract_scene_frame(scene, last) == frames);
    }
}

int main(void) {
    check_movie_timing();
    init();
    ki_session_start_attract(&s);
    assert(s.phase == KI_SESSION_ATTRACT_MOVIE && s.phase_ticks == 0 && s.attract_cycle == 0 &&
           s.idle_ticks == 0);
    assert(s.attract_saved_characters[0] == 1 && s.attract_saved_characters[1] == 3 &&
           s.attract_saved_palettes[1] == 1);
    assert(!step(false, false) && s.phase == KI_SESSION_ATTRACT_MOVIE && s.phase_ticks == 1 &&
           !g.simulation.tick);
    held[0] = pressed[0] = 16;
    assert(!step(false, false) && s.phase == KI_SESSION_SELECT && !s.confirmed[0]);
    pressed[0] = 0;
    for (unsigned i = 0; i < 60; ++i) {
        step(false, false);
        assert(s.phase == KI_SESSION_SELECT && !s.confirmed[0]);
    }
    held[0] = 0;
    step(false, false);
    held[0] = pressed[0] = 16;
    step(false, false);
    assert(s.phase == KI_SESSION_CONFIRM);
    init();
    held[1] = 4;
    for (unsigned i = 0; i < 2000; ++i) {
        step(false, false);
    }
    assert(s.phase == KI_SESSION_SELECT && s.idle_ticks == 0);
    held[1] = 0;
    step(false, false);
    for (unsigned i = 0; i < 1000; ++i) {
        step(false, false);
    }
    ki_session_activity(&s);
    assert(!s.idle_ticks);
    init();
    s.mode = KI_SESSION_VERSUS;
    pressed[0] = held[0] = 16;
    step(false, false);
    pressed[0] = held[0] = 0;
    for (unsigned i = 0; i < 3000; ++i) {
        step(false, false);
    }
    assert(s.phase == KI_SESSION_SELECT && s.confirmed[0] && !s.confirmed[1]);
    init();
    s.mode = KI_SESSION_VERSUS;
    s.palettes[0] = 4;
    s.palettes[1] = 5;
    s.bout = 7;
    s.score[0] = 123;
    s.score[1] = 456;
    idle();
    assert(ki_session_cpu_mask(&s) == 0);
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
        for (unsigned i = 0; i < ki_attract_media_ticks(cycle); ++i) {
            assert(!step(false, false));
            assert(!out[0] && !out[1]);
        }
        assert(s.phase == KI_SESSION_ATTRACT_MOVIE && s.attract_cycle == cycle + 1 &&
               !s.reset_match);
    }
    /* Wake on P2 directional + attack, preserve menu state, consume until release. */
    held[1] = pressed[1] = 8 | 16;
    assert(!step(false, false) && s.phase == KI_SESSION_SELECT && s.reset_match);
    assert(s.mode == KI_SESSION_VERSUS && s.characters[0] == 1 && s.characters[1] == 3 &&
           s.palettes[0] == 4 && s.palettes[1] == 5 && s.bout == 7 && s.score[0] == 123 &&
           s.score[1] == 456 && s.rng == 0x4b494d56);
    pressed[1] = 0;
    for (unsigned i = 0; i < 2000; ++i) {
        step(false, false);
        assert(s.phase == KI_SESSION_SELECT && !s.idle_ticks);
    }
    held[1] = 0;
    step(false, false);
    assert(!s.confirmed[0] && !s.confirmed[1] && s.palettes[1] == 5);
    pressed[1] = held[1] = 16;
    step(false, false);
    assert(!s.confirmed[0] && s.confirmed[1]);
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned bit = 0; bit < 10; ++bit) {
            init();
            idle();
            held[p] = pressed[p] = 1u << bit;
            assert(!step(false, false) && s.phase == KI_SESSION_SELECT && !s.confirmed[0] &&
                   !s.confirmed[1]);
        }
    }
    init();
    idle();
    assert(!step(true, false) && s.phase == KI_SESSION_SELECT && !s.confirmed[0]);
    init();
    idle();
    assert(!step(false, true) && s.phase == KI_SESSION_SELECT);
    init();
    s.phase = KI_SESSION_TITLE;
    s.confirmed[0] = s.confirmed[1] = 1;
    for (unsigned i = 0; i < KI_SESSION_ATTRACT_IDLE_TICKS; ++i) {
        step(false, false);
    }
    assert(s.phase == KI_SESSION_ATTRACT_MOVIE);
    puts("ATTRACT_SESSION boot_without_idle boot_wake_repress idle_boundary held_activity "
         "menu_activity partial_lock media_repeat no_session_cpu_generator both_ports_all_controls "
         "wake_consumed selection_preserved title_idle passed");
}
