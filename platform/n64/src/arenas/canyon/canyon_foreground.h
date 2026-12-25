#pragma once

#include "platform/n64/src/render/sprites/scaled_sprite_rows.h"

static const uint8_t *canyon_foreground_bundle;
static KiScaledSpriteFrame canyon_shapes[3][32];

static void ki_canyon_foreground_bind(const uint8_t *bundle) {
    canyon_foreground_bundle = bundle;
    memset(canyon_shapes, 0, sizeof canyon_shapes);
}

static bool ki_canyon_draw_foreground_sprite(uint16_t *pixels, const KiLayeredAsset *asset,
                                             const KiHitEffectVisual *view, const uint8_t *raw,
                                             unsigned bytes, const uint16_t *palette,
                                             unsigned group, unsigned frame) {
    int sx = view->scale_x, sy = view->scale_y, facing = view->facing;
    if (asset->bundle != canyon_foreground_bundle || ki_feedback_region_mode || bytes < 8 ||
        sx <= 0 || sy <= 0 || sx > 32768 || sy > 32768 || group >= 3 || frame >= 32) {
        return false;
    }
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    int y = ((view->screen_y_q16 >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * sy) >> 12;
    int rows = height * sy >> 12;
    // The arcade's wrapped edge blends can reach the row above or below.
    if (!rows || y < -1 || y - rows + 1 > 240) {
        return true;
    }

    KiScaledSpriteFrame *shape = &canyon_shapes[group][frame];
    if (width > 256 || !ki_scaled_sprite_frame_valid(raw, bytes, width, height, shape)) {
        return false;
    }
    int xq = (view->screen_x_q16 >> 8) * 16 + 2048 - facing * (int16_t)ki_fx_le16(raw) * sx;
    int x = xq >> 12;
    unsigned phase = (xq & 4095) ^ (facing < 0 ? 4095 : 0);
    int end = x + facing * (int)((phase + width * sx) >> 12);
    if ((x < -1 && end < -1) || (x > 321 && end > 321)) {
        return true;
    }

    return ki_draw_scaled_sprite_interior(pixels, view, raw, bytes, palette, 0, 320, 240, shape);
}
