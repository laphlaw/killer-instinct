/* All combo sprites face right. Their output scanlines descend from the
 * DDA's starting row. Bounds use the loaded art and the same scale rules
 * as ki_hud_combo_draw_labels; no renderer or blend decisions change. */
static unsigned combo_rows_cover(unsigned rows, const KiComboGlyph *glyph, int y_q8, int scale) {
    const uint8_t *raw = combo_art + glyph->offset;
    const int origin = (int16_t)ki_fx_le16(raw + 2);
    const int extent = ((y_q8 * 16 + 2048 + origin * scale) >> 12) + 1;
    return extent > (int)rows ? (unsigned)extent : rows;
}

static unsigned combo_hud_rows(const KiSurface *frame, const KiAnnouncerState *a, unsigned tick) {
    if (!combo_art || ki_feedback_region_mode || !frame->buffer ||
        ((uintptr_t)frame->buffer & 15) || frame->width != 320 || frame->height != 240 ||
        frame->stride != 640 || surface_get_format(frame) != FMT_RGBA16 || KI_SURFACE_BGR(frame)) {
        return 0;
    }
    const unsigned offset = hud_offset <= KI_HUD_OFFSET_MAX ? hud_offset : KI_HUD_OFFSET_MAX;
    unsigned rows = 24 + offset;
    for (unsigned side = 0; side < 2; ++side) {
        const unsigned timer = a->timer[side], count = a->count[side];
        const bool ultimate = count >= 100;
        const bool breaker = count == 99;
        const unsigned hits = ultimate ? count - 100 : count;
        if (timer <= 48 || timer >= 160 || hits < 3 || hits > 99) {
            continue;
        }
        const unsigned index = (159 - timer) & 0xfe, id = ki_combo_flight[index + 1];
        const int scale = ki_combo_flight[index] * 32;
        if (id < KI_COMBO_FLYING_COUNT) {
            const unsigned age = 160 - timer;
            const int n = age < 28 ? (int)age : 28;
            const int y = 1280 * n - 28 * n * (n - 1);
            rows = combo_rows_cover(rows, &ki_combo_flying[id], y, scale);
        }
        if (timer < 132) {
            const unsigned rating = ultimate        ? 17
                                    : breaker       ? 14
                                    : count < 13    ? ki_combo_rating_ids[count - 3]
                                    : a->ultra_mode ? 12
                                                    : ki_combo_rating_ids[9];
            int rating_scale = id == 16 ? scale : 4096;
            if (breaker && !(tick & 4)) {
                rating_scale -= rating_scale >> 3;
            }
            rows = combo_rows_cover(rows, &ki_combo_rating[rating], 58 * 256, rating_scale);
        }
        if (timer < 113 && !breaker) {
            rows = combo_rows_cover(rows, &ki_combo_digits[10], 72 * 256, 4096);
            rows = combo_rows_cover(rows, &ki_combo_digits[hits % 10], 72 * 256, 4096);
            if (hits >= 10) {
                rows = combo_rows_cover(rows, &ki_combo_digits[hits / 10], 72 * 256, 4096);
            }
        }
    }
    return rows < 240 ? rows : 0;
}

static bool combo_hud_timer_bottom(const KiHudState *h) {
    const unsigned timer = h->timer > 999 ? 999 : h->timer;
    return !hud_offset && h->timer_visible &&
           (timer % 10 == 7 || (timer / 10) % 10 == 7 || timer / 100 == 7);
}
