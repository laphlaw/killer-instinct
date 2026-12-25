typedef uint32_t HudAliasPair __attribute__((may_alias));

static inline uint16_t hud_add_one(unsigned c, uint16_t pixel) {
    unsigned d = ki_fx_bgr(pixel), sum = c + d, carry = ((c ^ d) ^ sum) & 0x8420;
    return ki_fx_rgba((sum | (carry - (carry >> 5))) & 0x7fff);
}

/* Two RGBA5551 pixels in one word. Mask source bit15: the original blend
 * discards it during final conversion, and omitting it prevents a carry
 * crossing the 16-bit lanes. Each lane retains the arcade carry behavior. */
static inline uint32_t hud_add_prepacked(unsigned source, uint32_t pair) {
    uint32_t d =
        ((pair >> 11) & 0x001f001fu) | ((pair >> 1) & 0x03e003e0u) | ((pair & 0x003e003eu) << 9);
    uint32_t sum = d + source;
    uint32_t carry = ((source ^ d) ^ sum) & 0x84208420u;
    uint32_t out = (sum | (carry - (carry >> 5))) & 0x7fff7fffu;
    return ((out & 0x001f001fu) << 11) | ((out & 0x03e003e0u) << 1) | ((out >> 9) & 0x003e003eu) |
           0x00010001u;
}

static inline uint16_t hud_green_one(unsigned pixel) {
    return (pixel & 0x07c0u) == 0x07c0u ? hud_add_one(32, pixel) : (pixel + 0x0040u) | 1u;
}

static inline uint32_t hud_green_two(uint32_t pair) {
    /* A saturated green channel must retain the original BGR carry. */
    const uint32_t g = pair & 0x07c007c0u;
    if ((g + 0x00400040u) & 0x08000800u) {
        return hud_add_prepacked(0x00200020u, pair);
    }
    return (pair + 0x00400040u) | 0x00010001u;
}

/* The flying combo letters always face right and use the additive source
 * format. Keep the arcade DDA and color arithmetic, but clip an entire run
 * once instead of checking the same row and bounds for every output pixel. */
static void hud_additive_flying(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                                const uint16_t *palette) {
    /* Scalar mode is the original195 correct320 painter, with unchanged source
     * alpha/DDA/ROI/order. It never hides letters or reinstates129 HUD mapping. */
    if (!ki_cpu_hud_fast_applied) {
        ++ki_cpu_render_counts_raw[5];
        ki_hit_effect_draw_raw(pixels, v, raw, palette);
        return;
    }

    if (!v->additive || v->facing != 1) {
        ++ki_cpu_render_counts_raw[5];
        ki_hit_effect_draw_raw(pixels, v, raw, palette);
        return;
    }
    ++ki_cpu_render_counts_raw[4];
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    int height = ki_fx_le16(raw + 6);
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int y = yq >> 12;
    unsigned lane_colors[32];
    for (unsigned i = 0; i < 32; ++i) {
        lane_colors[i] = (palette[i] & 0x7fffu) * 0x10001u;
    }
    int rows = height * v->scale_y >> 12, phase_y = (yq & 4095) ^ 4095;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    phase_y += 4096;
    for (int output = 0; output < rows; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                phase_y += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= 4095);
        }
        if ((unsigned)y >= 240 || !ki_feedback_region_row(y)) {
            continue;
        }
        uint16_t *dst = pixels + y * 320;
        /* A single Q12 endpoint keeps the DDA advance through clipped runs. */
        int x = xq;
        const uint8_t *p = row;
        while (p < end) {
            x += *p++ * v->scale_x;
            while (p < end) {
                unsigned code = *p++;
                if (!code) {
                    break;
                }
                int left = x >> 12;
                const unsigned source_index = code >> 3;
                const unsigned match_color = palette[source_index] & 0x7fff;
                /* Contiguous equal-source runs cover precisely the same pixels. */
                int length = (code & 7) + 1;
                while (p < end) {
                    const unsigned following = *p;
                    if (!following || (palette[following >> 3] & 0x7fff) != match_color) {
                        break;
                    }
                    length += (following & 7) + 1;
                    ++p;
                }
                x += length * v->scale_x;
                int right = x >> 12;
                if (left < 0) {
                    left = 0;
                }
                if (right > 320) {
                    right = 320;
                }
                if (left >= right) {
                    continue;
                }
                unsigned packed = lane_colors[code >> 3], c = packed & 0x7fff;
                if (c == 32) {
                    if (left & 1) {
                        dst[left] = hud_green_one(dst[left]);
                        ++left;
                    }
                    for (; left + 1 < right; left += 2) {
                        HudAliasPair *pair = (HudAliasPair *)(dst + left);
                        *pair = hud_green_two(*pair);
                    }
                    if (left < right) {
                        dst[left] = hud_green_one(dst[left]);
                    }
                    continue;
                }
                if (left & 1) {
                    dst[left] = hud_add_one(c, dst[left]);
                    ++left;
                }
                for (; left + 1 < right; left += 2) {
                    HudAliasPair *pair = (HudAliasPair *)(dst + left);
                    *pair = hud_add_prepacked(packed, *pair);
                }
                if (left < right) {
                    dst[left] = hud_add_one(c, dst[left]);
                }
            }
        }
    }
}
