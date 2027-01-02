#include "platform/n64/src/render/display/frame_acquire.h"
#include "platform/n64/src/render/controls/cpu_render_controls_internal.h"
/* Compile the unchanged shared HUD through a platform cache adapter. Individual
 * entry points keep their original barriers. Only compose() owns a whole batch. */
#include "ki_platform.h"
#include "hud_batch.h"
#include <stdbool.h>
static unsigned hud_offset;

void ki_n64_hud_set_offset(unsigned rows) {
    hud_offset = rows;
}

static bool batch;
static bool combo_announcements = true;

void ki_n64_hud_set_combo_announcements(bool enabled) {
    combo_announcements = enabled;
}

static unsigned batches;

static void hud_read(void *p, size_t n) {
    if (!batch) {
        data_cache_hit_invalidate(p, n);
    }
}

static void hud_write(void *p, size_t n) {
    if (!batch) {
        data_cache_hit_writeback(p, n);
    }
}

#undef ki_cpu_read_begin
#undef ki_cpu_write_end
#define ki_cpu_read_begin hud_read
#define ki_cpu_write_end hud_write
#include "core/effects/hit_effects_render.h"
_Static_assert(!KI_FX_BGR_SURFACE && !KI_FX_BGR15_SURFACE,
               "HUD pair blend needs RGBA5551 framebuffer");
#include "hud_flying_exact.h"
#include "hud_settled_label.h"
#include "hud_combo_flight_spans.h"
#include "hud_combo_flight_rsp.h"

void ki_n64_hud_release_overlay(void) {
    if (!combo_flight_rsp_overlay) {
        return;
    }
    rspq_wait();
    rspq_overlay_unregister(combo_flight_rsp_overlay);
    combo_flight_rsp_overlay = 0;
}

#define ki_hit_effect_draw_raw hud_additive_flying
static bool ki_n64_flat_hud_active;

bool ki_n64_hud_set_flat(bool enabled) {
    const bool previous = ki_n64_flat_hud_active;
    ki_n64_flat_hud_active = enabled;
    return previous;
}

#include "hud_painter.c"
#undef ki_hit_effect_draw_raw
#include "hud_combo_rows.h"

static inline void hud_compose_painters(KiSurface *frame, const KiAnnouncerState *a,
                                        const KiHudState *h, unsigned remaining,
                                        bool use_combo_flight_spans) {
    if (combo_announcements) {
        /* A second announcement or a READY glyph may paint the same rows. */
        combo_flight_can_overlap_hud =
            batch && !remaining &&
            (a->timer[0] <= 48 || a->count[0] < 3 || a->timer[1] <= 48 || a->count[1] < 3);
        combo_flight_spans_enabled = use_combo_flight_spans;
        ki_hud_combo_draw(frame, a, h->tick);
        combo_flight_spans_enabled = false;
        combo_flight_can_overlap_hud = false;
    }
    ki_hud_draw_shifted(frame, h, hud_offset);
    if (combo_flight_rsp_pending) {
        rspq_wait();
        combo_flight_rsp_pending = false;
    }
    ki_hud_ready_draw(frame, remaining);
}

void ki_n64_hud_compose_owned(KiSurface *frame, const KiAnnouncerState *a, const KiHudState *h,
                              unsigned remaining) {
    assert(!batch);
    batch = true;
    hud_compose_painters(frame, a, h, remaining, true);
    batch = false;
}

static void hud_compose(KiSurface *frame, const KiAnnouncerState *a, const KiHudState *h,
                        unsigned remaining, bool use_combo_flight_spans) {
    assert(!batch);
    bool combo =
        combo_announcements && !((a->timer[0] <= 48 || a->count[0] < 3 || a->count[0] > 99) &&
                                 (a->timer[1] <= 48 || a->count[1] < 3 || a->count[1] > 99));
    bool ready = remaining > 0 && remaining < 111;
    uint16_t *p = CachedAddr(frame->buffer);
    unsigned small = combo && !ready ? combo_hud_rows(frame, a, h->tick) : 0;
    bool bottom = small && combo_hud_timer_bottom(h);
    const unsigned owned_bytes = small ? small * 640 : 153600;
    if (combo || ready) {
        /* READY owns the full frame after the actors have published it.
         * Use the same whole-frame cache protocol as those painters. */
        if (ready) {
            ki_n64_frame_acquire(p, owned_bytes);
        } else {
            data_cache_hit_invalidate(p, owned_bytes);
        }
        if (bottom) {
            data_cache_hit_invalidate(p + 239 * 320, 640);
        }
        batch = true;
    }
    hud_compose_painters(frame, a, h, remaining, use_combo_flight_spans);
    if (batch) {
        batch = false;
        if (ready) {
            ki_n64_cpu_frame_publish(p, owned_bytes);
        } else {
            data_cache_hit_writeback(p, owned_bytes);
        }
        if (bottom) {
            data_cache_hit_writeback(p + 239 * 320, 640);
        }
        if (++batches == 1) {
            debugf("HUD_BATCH active=1 shared_painters=1\n");
        }
    }
}

void ki_n64_hud_compose(KiSurface *frame, const KiAnnouncerState *a, const KiHudState *h,
                        unsigned remaining) {
    hud_compose(frame, a, h, remaining, false);
}

void ki_n64_hud_compose_with_spans(KiSurface *frame, const KiAnnouncerState *a, const KiHudState *h,
                                   unsigned remaining) {
    hud_compose(frame, a, h, remaining, true);
}
