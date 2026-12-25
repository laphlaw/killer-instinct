/* The screen-space records (sky, panning layers) of the rooftop stages. */

#ifndef KI_PROJECTED_SCREEN_H
#define KI_PROJECTED_SCREEN_H
#include <stdint.h>

/* 1882c/16504/1662c: Desert Rooftop's screen records. These descriptor values
 * are checked against the stage's asset bundle when it is opened. The state
 * can be copied; drawing reads it without advancing it. */
typedef struct {
    int32_t x[3], center[3], y[3], vertical_shift, pan;
} KiProjectedScreen8;

static inline void ki_projected_screen8_init(KiProjectedScreen8 *s) {
    *s = (KiProjectedScreen8){.x = {160, 680, 320}};
}

static inline void ki_projected_screen8_tick(KiProjectedScreen8 *s, int32_t yaw, int32_t pitch,
                                             int32_t skew, int32_t shake) {
    s->vertical_shift = -(pitch / 286) + (shake >> 1);
    s->pan = (yaw + skew) / 286;
    for (unsigned i = 0; i < 3; ++i) {
        int32_t camera = (yaw + skew) / 186;
        while (camera < 0) {
            camera += 960;
        }
        while (camera >= 960) {
            camera -= 960;
        }
        s->center[i] = s->x[i] - camera;
        if (s->center[i] < -320) {
            s->center[i] += 960;
        }
        s->y[i] = (i == 2 ? 80 : 75) + s->vertical_shift;
        if (++s->x[i] >= 960) {
            s->x[i] -= 960;
        }
    }
}

/* Castle Rooftop's kind 2 screen effect. 162c8 advances the descriptor clocks
 * before drawing but picks the previous frame. A paused tick moves X and
 * clears the flash latch. flash_request lasts one tick and drives the
 * stage flash. */
typedef struct {
    int32_t x, elapsed, frame, delay, center, y, draw_frame, draw_enabled;
    int32_t vertical_shift, pan[2], flash_latch, flash_request;
} KiProjectedScreen6;

static inline void ki_projected_screen6_init(KiProjectedScreen6 *s) {
    *s = (KiProjectedScreen6){.x = 180};
}

static inline void ki_projected_screen6_tick(KiProjectedScreen6 *s, int32_t yaw, int32_t pitch,
                                             int32_t skew, int32_t shake) {
    s->vertical_shift = -(pitch / 286) + (shake >> 1);
    s->pan[0] = yaw / 428;
    s->pan[1] = (yaw + skew) / 286;
    s->draw_frame = s->frame;
    s->draw_enabled = 0;
    s->flash_request = 0;
    if (s->delay) {
        s->x += 13;
        if (s->x >= 960) {
            s->x -= 960;
        }
        --s->delay;
        s->flash_latch = 0;
        return;
    }
    s->draw_enabled = 1;
    if (++s->elapsed >= 3) {
        s->elapsed = 0;
        if (++s->frame >= 3) {
            s->frame = 0;
            s->delay = 250;
        }
    }
    int32_t camera = (yaw + skew) / 286;
    while (camera < 0) {
        camera += 960;
    }
    while (camera >= 960) {
        camera -= 960;
    }
    s->center = s->x - camera;
    if (s->center < -320) {
        s->center += 960;
    }
    s->y = 35 + s->vertical_shift;
    if (s->center >= -30 && s->center < 350 && !s->flash_latch) {
        s->flash_latch = 10;
        s->flash_request = 10;
    }
}

/* Variant7: six two-frame lights (opaque body then red additive glow), followed
 * by two packed overlays. Only these four descriptor words advance in162c8;
 * positions/frame clocks belong to simulation, never the renderer. */
typedef struct {
    int32_t x[8], elapsed[8], frame[8], delay[8], center[8], y[8], draw_frame[8];
    int32_t vertical_shift, pan[2];
} KiProjectedScreen7;

static inline void ki_projected_screen7_init(KiProjectedScreen7 *s) {
    *s = (KiProjectedScreen7){.x = {360, 380, 67, 770, 790, 480, 360, 680}};
}

static inline void ki_projected_screen7_tick(KiProjectedScreen7 *s, int32_t yaw, int32_t pitch,
                                             int32_t skew, int32_t shake) {
    static const int32_t duration[6] = {20, 15, 30, 20, 19, 19},
                         height[8] = {75, 75, 62, 100, 100, 119, 75, 75};
    s->vertical_shift = -(pitch / 286) + (shake >> 1);
    s->pan[0] = yaw / 428;
    s->pan[1] = (yaw + skew) / 286;
    for (unsigned i = 0; i < 8; ++i) {
        s->draw_frame[i] = s->frame[i];
        if (s->delay[i]) {
            if (s->x[i] >= 960) {
                s->x[i] -= 960;
            }
            --s->delay[i];
            continue;
        }
        if (i < 6) {
            if (++s->elapsed[i] >= duration[i]) {
                s->elapsed[i] = 0;
                if (++s->frame[i] >= 2) {
                    s->frame[i] = 0;
                }
            }
        } else {
            s->elapsed[i] = 0;
            s->frame[i] = 0;
        }
        int32_t camera = (yaw + skew) / (i < 6 ? 286 : 186);
        while (camera < 0) {
            camera += 960;
        }
        while (camera >= 960) {
            camera -= 960;
        }
        s->center[i] = s->x[i] - camera;
        if (s->center[i] < -320) {
            s->center[i] += 960;
        }
        s->y[i] = height[i] + s->vertical_shift;
        if (i >= 6) {
            if (++s->x[i] >= 960) {
                s->x[i] -= 960;
            }
        }
    }
}
#endif
