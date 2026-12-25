/* Loop the entire Ultra 64 shot. Start pauses, left/right step through
 * pictures, A replays and holding Z shows the motion at 1/4 speed. */
#include <dlfcn.h>
#include <libdragon.h>
#include "ultra64hd_logo3d.h"

/* Count refreshes like the game loop. Polling for one specific scanline
 * can miss it during an interrupt and hold the picture an extra refresh. */
static volatile unsigned vi_count;

static void vi(void) {
    ++vi_count;
}

int main(void) {
    debug_init_isviewer();
    joypad_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    asset_init_compression(2);
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE_ANTIALIAS);
    rdpq_init();
    vi_write_begin();
    vi_set_aa_mode(VI_AA_MODE_RESAMPLE_FETCH_NEEDED);
    vi_set_divot(true);
    vi_write_end();

    void *logo = dlopen("rom:/opening/ultra.dso", RTLD_LOCAL);
    assertf(logo, "Cannot load Ultra 64: %s", dlerror());
    void (*draw)(surface_t *, unsigned) = dlsym(logo, "ki_n64_ultra64hd_draw");
    assertf(draw, "Missing Ultra 64 renderer");
    unsigned picture = 0, last = ~0u;
    bool paused = false;
    /* Advance in quarter pictures. NTSC holds each for two refreshes,
     * PAL alternates holds to keep the same playback speed. */
    const unsigned refresh_rate = get_tv_type() == TV_PAL ? 50 : 60;
    unsigned phase = 0;
    register_VI_handler(vi);
    while (!vi_count) {
    }
    const uint64_t epoch = get_ticks();
    for (;;) {
        const unsigned refresh = vi_count;
        joypad_poll();
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        const bool slow = joypad_get_buttons_held(JOYPAD_PORT_1).z;
        const uint64_t now = get_ticks();
        if (pressed.a) {
            picture = 0;
            paused = false;
            phase = 0;
        } else if (pressed.d_left || pressed.d_right) {
            picture = (picture + (pressed.d_left ? KI_ULTRA64HD_PICTURES - 1 : 1)) %
                      KI_ULTRA64HD_PICTURES;
            paused = true;
        } else if (pressed.start) {
            paused = !paused;
            phase = 0;
            debugf("ULTRA_PAUSE picture=%u paused=%u\n", picture, paused);
        } else if (!paused && last != ~0u) {
            phase += slow ? 30 : 120;
            if (phase >= 4 * refresh_rate) {
                phase -= 4 * refresh_rate;
                picture = (picture + 1) % KI_ULTRA64HD_PICTURES;
            }
        }
        if (picture != last) {
            surface_t *fb = display_get();
            const uint64_t start = get_ticks();
            draw(fb, picture);
            const unsigned us = TIMER_MICROS(get_ticks() - start);
            display_show(fb);
            debugf("ULTRA picture=%u draw_us=%u paused=%u slow=%u ms=%u\n", picture, us, paused,
                   slow, (unsigned)TIMER_MICROS(now - epoch) / 1000);
            last = picture;
        }
        while (vi_count == refresh) {
        }
    }
}
