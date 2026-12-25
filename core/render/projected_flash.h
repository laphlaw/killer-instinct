/* The screen flash on the projected stages. */

#pragma once
#include <assert.h>
#include <stdint.h>

/* 14398/18948/18994/18a64; separate from the finishing-move flash. level is
 * the level the next draw will use; draw_level is this tick's. Drawing
 * changes nothing; the timer, decay and delayed sound are game state. */
typedef struct {
    int32_t level, draw_level, sound_timer;
} KiProjectedFlash;

static inline int ki_projected_flash_valid(const KiProjectedFlash *s) {
    return s->level >= 0 && s->level <= 10 && s->draw_level >= 0 && s->draw_level <= 10 &&
           s->sound_timer >= 0 && s->sound_timer <= 40;
}

static inline unsigned ki_projected_flash_tick(KiProjectedFlash *s, int request, int disabled,
                                               int mute) {
    assert(ki_projected_flash_valid(s) && (request == 0 || request == 10));
    if (request) {
        s->level = request;
    }
    s->draw_level = disabled ? 0 : s->level;
    if (disabled) {
        return 0;
    }
    if (s->level == 10) {
        --s->level;
        return 0;
    } /* White bypass skips normal sound tail. */
    if (s->level) {
        --s->level;
        s->sound_timer = 40;
    }
    if (s->sound_timer > 0 && --s->sound_timer == 1 && !mute) {
        return 5482;
    }
    return 0;
}
