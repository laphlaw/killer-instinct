#include <libdragon.h>
#include "core/render/hud.h"

static uint16_t rgba(unsigned p) {
    return ((p & 31) << 11) | ((p & 992) << 1) | ((p >> 9) & 62) | 1;
}

static uint32_t hash(const void *buffer) {
    const uint8_t *p = CachedAddr(buffer);
    data_cache_hit_invalidate((void *)p, 320 * 240 * 2);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < 320 * 240 * 2; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_DISABLED);
    ki_hud_init();
    const unsigned life[] = {30720, 15360, 8193, 8192, 127, 1, 0, 256};
    const unsigned timer[] = {98, 7, 777, 100, 0, 4, 5, 10};
    for (unsigned n = 0; n < 16; ++n) {
        surface_t *f = display_get();
        uint16_t *p = CachedAddr(f->buffer);
        for (unsigned i = 0; i < 320 * 240; ++i) {
            p[i] = rgba((i * 73 + n * 997) & 32767);
        }
        data_cache_hit_writeback(p, 320 * 240 * 2);
        KiHudState s = {
            .tick = 221 + n, .timer = timer[n % 8], .timer_fraction = n * 5, .timer_visible = 1};
        for (unsigned k = 0; k < 2; ++k) {
            s.players[k] = (KiHudPlayer){.life_q8 = life[(n + k) % 8],
                                         .display_q8 = life[(n + k + 1) % 8],
                                         .second_bar = (n + k) & 1,
                                         .flash_tip = (n >> 1) & 1,
                                         .danger_tip = (n >> 2) & 1,
                                         .score = 123456 + n * 1123 + k * 87654};
        }
        uint32_t start = get_ticks();
        ki_hud_draw(f, &s);
        uint32_t us = TICKS_TO_US(get_ticks() - start);
        debugf("KI HUD CHECK case=%u hash=%08lx hud_us=%lu bytes=%u\n", n, hash(f->buffer), us,
               ki_hud_bytes);
        display_show(f);
    }
    debugf("KI HUD CHECK COMPLETE cases=16\n");
    for (;;) {
    }
}
