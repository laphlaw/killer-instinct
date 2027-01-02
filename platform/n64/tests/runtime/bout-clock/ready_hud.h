#pragma once
#include "platform/n64/src/render/controls/cpu_render_controls.h"

/* After closing the old stage, reuse its two frontend scratch surfaces.
 * Compare the normal batched path to three individually fenced scalar
 * draws. Purge the CPU cache before comparing to check DMA visibility. */
static void check_ready_hud(void) {
    enum { size = 320 * 240 * 2 };

    if (!frontend.records_scratch || !frontend.media_scratch ||
        frontend.media_scratch_bytes < size) {
        ki_n64_fatal("HUD test needs frontend scratch");
    }
    uint16_t *a = frontend.records_scratch, *b = frontend.media_scratch;
    surface_t left = surface_make(a, FMT_RGBA16, 320, 240, 640);
    surface_t right = surface_make(b, FMT_RGBA16, 320, 240, 640);
    unsigned fast = ki_n64_cpu_hud_fast_get();
    bool flat = ki_n64_hud_set_flat(false);
    ki_n64_hud_set_combo_announcements(true);
    for (unsigned i = 0; i <= 112; ++i) {
        unsigned shift = i % 3 == 1 ? KI_HUD_OFFSET_MAX : 0;
        ki_n64_hud_set_offset(shift);
        ki_n64_hud_set_flat(i & 1);
        KiHudState h = {
            .tick = i, .timer_visible = 1, .timer = i & 1 ? 77 : 60, .timer_fraction = i % 60};
        h.players[0].life_q8 = h.players[0].display_q8 = 30720;
        h.players[1].life_q8 = h.players[1].display_q8 = 15360;
        KiAnnouncerState c = {0};
        if (i % 5 == 2) {
            c.count[1] = 5;
            c.timer[1] = 90;
        }
        for (unsigned j = 0; j < size / 2; ++j) {
            a[j] = b[j] = (j * 73 + i * 997) | 1;
        }
        data_cache_writeback_invalidate_all();
        ki_n64_cpu_hud_fast_set(false);
        ki_n64_cpu_render_commit();
        ki_hud_combo_draw(&left, &c, i);
        ki_hud_draw_shifted(&left, &h, shift);
        ki_hud_ready_draw(&left, i);
        ki_n64_cpu_hud_fast_set(true);
        ki_n64_cpu_render_commit();
        ki_n64_hud_compose(&right, &c, &h, i);
        data_cache_hit_invalidate(a, size);
        data_cache_hit_invalidate(b, size);
        if (memcmp(a, b, size)) {
            debugf("HUD_DIFF remaining=%u\n", i);
            ki_n64_fatal("READY pixels differ");
        }
    }
    ki_n64_hud_set_flat(flat);
    ki_n64_hud_set_offset(ki_n64_crt_hud_rows());
    ki_n64_hud_set_combo_announcements(show_combo_announcements);
    ki_n64_cpu_hud_fast_set(fast);
    ki_n64_cpu_render_commit();
    debugf("HUD_MATCH cases=113 bytes=%d\n", size);
}
