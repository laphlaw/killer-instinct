#pragma once

#include "core/effects/hit_effects_render.h"
#include <stdbool.h>

/* Foreground drawing a platform may replace. N64 builds use
 * platform/n64/src/policy/game/runtime/layered_stage/foreground.h instead. */
enum { KI_LAYERED_ANCHORS, KI_LAYERED_DECK, KI_LAYERED_ALL };

static inline bool ki_layered_foreground_enabled(unsigned layers, unsigned layer) {
    (void)layers;
    (void)layer;
    return true;
}

/* A bank was opened. */
static inline void ki_layered_foreground_bind(const uint8_t *bundle) {
    (void)bundle;
}

/* False leaves the sprite to the caller. */
static inline bool ki_layered_foreground_sprite(uint16_t *pixels, const KiLayeredAsset *asset,
                                                const KiHitEffectVisual *view, const uint8_t *raw,
                                                unsigned bytes, const uint16_t *palette,
                                                unsigned group, unsigned frame) {
    (void)pixels;
    (void)asset;
    (void)view;
    (void)raw;
    (void)bytes;
    (void)palette;
    (void)group;
    (void)frame;
    return false;
}
