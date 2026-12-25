/* The original unscaled, right-facing DDA visits one encoded row per
 * destination row. The admitted glyphs are wholly in the frame, including
 * run fringes. Fractional and clipped paths use their existing rasterizer. */
static _Alignas(4) uint16_t settled_rgba_palette[128];

static void settled_edge(uint16_t *dst, unsigned packed, unsigned alpha) {
    *dst = ki_fx_rgba(ki_fx_blend(packed, ki_fx_bgr(*dst), alpha));
}

static bool settled_label_draw(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                               const uint16_t *palette) {
    if (!ki_cpu_hud_fast_applied || ki_feedback_region_mode || v->additive || v->facing != 1 ||
        v->scale_x != 4096 || v->scale_y != 4096 || (v->screen_x_q16 & 65535) ||
        (v->screen_y_q16 & 65535)) {
        return false;
    }
    const int x_start = (v->screen_x_q16 >> 16) - (int16_t)ki_fx_le16(raw);
    const int y_start = (v->screen_y_q16 >> 16) + (int16_t)ki_fx_le16(raw + 2);
    const unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    if (x_start < 1 || x_start + (int)width >= 320 || (unsigned)y_start >= 240 ||
        (int)height > y_start + 1) {
        return false;
    }

    const uint8_t *next = raw + 8;
    for (unsigned row = 0; row < height; ++row) {
        const uint8_t *p = next + 1;
        next += *next;
        uint16_t *dst = pixels + (y_start - (int)row) * 320 + x_start;
        while (p < next) {
            const unsigned flags = p[0], count = p[2];
            dst += p[1];
            p += 3;
            if (!count) {
                continue;
            }
            const unsigned near_alpha = (flags >> 1) & 3, far_alpha = (flags >> 4) & 3;
            if (near_alpha) {
                settled_edge(dst - 1, palette[p[0] >> 1], near_alpha);
            }
            unsigned consumed = 0;
            if ((uintptr_t)dst & 2) {
                *dst++ = settled_rgba_palette[p[0] >> 1];
                ++consumed;
            }
            for (; consumed + 1 < count; consumed += 2, dst += 2) {
                const uint32_t c0 = settled_rgba_palette[p[consumed] >> 1];
                const uint32_t c1 = settled_rgba_palette[p[consumed + 1] >> 1];
                *(HudAliasPair *)dst = (c0 << 16) | c1;
            }
            if (consumed < count) {
                *dst++ = settled_rgba_palette[p[consumed] >> 1];
            }
            if (far_alpha) {
                settled_edge(dst, palette[p[count - 1] >> 1], far_alpha);
            }
            p += count;
        }
    }
    return true;
}
