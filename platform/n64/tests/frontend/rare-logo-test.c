/* Standalone test ROM: the real-time Rareware badge performing attract
 * scene 77, 126 pictures at two 58.981182643489 Hz ticks each, a short hold,
 * black, and it loops. RARE_LOGO_CAPTURE=1 holds each picture for a
 * screenshot instead. */
#include <libdragon.h>
#include "rare_logo3d.h"

#ifndef RARE_LOGO_CAPTURE
#define RARE_LOGO_CAPTURE 0
#endif

enum {
    HOLD_TICKS = 30,
    SCENE_TICKS = KI_RARE_PICTURES * 2 + HOLD_TICKS,
    LOOP_TICKS = SCENE_TICKS + 60
};

static void video_smooth(void) {
    /* As the opening draws its logos: the video chip's edge anti-aliasing. */
    vi_write_begin();
    vi_set_aa_mode(VI_AA_MODE_RESAMPLE_FETCH_NEEDED);
    vi_set_divot(true);
    vi_write_end();
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE_ANTIALIAS);
    rdpq_init();
    video_smooth();
    debugf("RARE_BOOT capture=%d\n", RARE_LOGO_CAPTURE);
    const uint64_t start = get_ticks();
    unsigned last = ~0u, shown = 0, hold = 0, peak_us = 0;
#if !RARE_LOGO_CAPTURE
    unsigned loop = 0;
#endif
    (void)start;
    for (;;) {
        unsigned picture;
        bool black = false;
#if RARE_LOGO_CAPTURE
        picture = shown;
#else
        const double seconds = (double)(get_ticks() - start) / TICKS_PER_SECOND;
        const uint64_t ticks = (uint64_t)(seconds * 58.981182643489);
        const unsigned tick = (unsigned)(ticks % LOOP_TICKS);
        black = tick >= SCENE_TICKS;
        picture = tick / 2 < KI_RARE_PICTURES ? tick / 2 : KI_RARE_PICTURES - 1;
        if ((unsigned)(ticks / LOOP_TICKS) != loop) {
            debugf("RARE_LOOP n=%u peak_us=%u\n", loop, peak_us);
            loop = (unsigned)(ticks / LOOP_TICKS);
            peak_us = 0;
        }
#endif
        surface_t *fb = display_get();
        const uint64_t t0 = get_ticks();
        if (black) {
            rdpq_attach_clear(fb, NULL);
            rdpq_detach_wait();
        } else {
            ki_n64_rare_draw(fb, picture);
        }
        const unsigned draw_us = TIMER_MICROS(get_ticks() - t0);
        display_show(fb);
        if (!black && picture != last) {
            debugf("RARE picture=%u draw_us=%u\n", picture, draw_us);
            if (last != ~0u && draw_us > peak_us) {
                peak_us = draw_us;
            }
            last = picture;
        }
#if RARE_LOGO_CAPTURE
        if (++hold == 3) {
            debugf("RARE_SHOW picture=%u\n", picture);
        }
        if (hold >= 20) {
            hold = 0;
            if (++shown >= KI_RARE_PICTURES) {
                shown = 0;
            }
        }
#else
        (void)hold;
        (void)shown;
#endif
    }
}
