#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"

DEFINE_RSP_UCODE(rsp_hud_combo_flight);

typedef struct {
    int16_t x;
    uint16_t y, width, source_quad;
} HudFlightRow;

typedef struct {
    unsigned glyph;
    int32_t scale;
    unsigned yq, cut, count;
    const HudFlightRow *rows;
    const uint8_t *pixels;
} HudFlightPose;

_Static_assert(sizeof(HudFlightRow) == 8, "split HUD row ABI");
#include "storm_hud_peak_data.h"

static uint32_t combo_flight_rsp_overlay;
static bool combo_flight_can_overlap_hud, combo_flight_rsp_pending;

static const HudFlightPose *combo_flight_find_rsp_pose(unsigned glyph, const KiHitEffectVisual *v) {
    if (v->facing != 1 || !v->additive || v->scale_x != v->scale_y ||
        (v->screen_x_q16 != (80 * 65536) && v->screen_x_q16 != (240 * 65536)) ||
        (v->screen_y_q16 & 255)) {
        return NULL;
    }
    const unsigned count = sizeof flight_plans / sizeof flight_plans[0];
    for (unsigned k = 0; k < count; ++k) {
        const HudFlightPose *p = &flight_plans[k];
        if (glyph == p->glyph && v->scale_x == p->scale &&
            (unsigned)(v->screen_y_q16 >> 8) == p->yq) {
            return p;
        }
    }
    return NULL;
}

static bool combo_flight_draw_rsp(uint16_t *pixels, unsigned glyph, const KiHitEffectVisual *v,
                                  const uint16_t *palette) {
    if ((uintptr_t)pixels & 15) {
        return false;
    }
    const HudFlightPose *p = combo_flight_find_rsp_pose(glyph, v);
    if (!p) {
        return false;
    }
    if (!combo_flight_rsp_overlay) {
        if (!ki_n64_rsp_overlay_slot_available()) {
            return false;
        }
        combo_flight_rsp_overlay = rspq_overlay_register(&rsp_hud_combo_flight);
    }
    const unsigned side = v->screen_x_q16 == 240 * 65536 ? 160 : 0;
    /* The retained rows descend in screen order. Moving the last few back to the
     * CPU keeps both processors busy without changing either painter's pixels. */
    const unsigned count = p->count - p->count / 12;
    const unsigned cut = count == p->count ? p->cut : p->rows[count - 1].y;
    data_cache_writeback_invalidate_all();
    rspq_write(combo_flight_rsp_overlay, 0, PhysicalAddr(p->rows), PhysicalAddr(pixels),
               PhysicalAddr(p->pixels), (count << 16) | side);
    rspq_flush();
    combo_flight_draw_span_rows(pixels, glyph, v, palette, cut);
    /* The normal HUD touches the top 24 shifted rows and an isolated timer
     * pixel on row 239. Each row starts on its own cache line. */
    if (combo_flight_can_overlap_hud && cut >= 24 + KI_HUD_OFFSET_MAX && p->rows[0].y < 239) {
        combo_flight_rsp_pending = true;
    } else {
        rspq_wait();
    }
    return true;
}
