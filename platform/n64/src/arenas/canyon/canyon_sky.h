#pragma once
#include <stdbool.h>
#include <surface.h>
#include "runtime/layered_stage.h"

enum {
    KI_CANYON_ORIGINAL_BANK_BYTES = 336 + 4020 * 512,
    KI_CANYON_SKY_PALETTE_REGIONS = 9,
    KI_CANYON_SKY_PALETTE_BYTES = (KI_CANYON_SKY_PALETTE_REGIONS + 1) * 512,
    KI_CANYON_PANORAMA_WIDTH = 500,
    KI_CANYON_PANORAMA_TOP = 97,
    KI_CANYON_PANORAMA_ROWS = 143,
    KI_CANYON_HORIZON_TOP = 60,
    KI_CANYON_HORIZON_ROWS = 37,
    KI_CANYON_HORIZON_BAND_ROWS = 2,
    KI_CANYON_HORIZON_BANDS = (KI_CANYON_HORIZON_ROWS + 1) / KI_CANYON_HORIZON_BAND_ROWS,
};

typedef struct {
    struct {
        uint16_t width, offset;
    } bands[KI_CANYON_HORIZON_BANDS];

    _Alignas(16) uint32_t pixels[38400 / 4];
} KiCanyonHorizon;

bool ki_n64_canyon_sky_bind(const uint8_t *bank, size_t bytes, uint16_t *palette_cache);
void ki_n64_canyon_sky_unbind(void);
bool ki_n64_canyon_sky_bound(const KiLayeredAsset *);
bool ki_n64_canyon_sky_draw(uint16_t *pixels, const KiLayeredAsset *, const KiLayeredView *);
bool ki_n64_canyon_sky_draw_rgba(uint16_t *pixels, const KiLayeredAsset *, const KiLayeredView *,
                                 const uint16_t *panorama, unsigned shift,
                                 uint16_t *palette_scratch, unsigned layers,
                                 const KiCanyonHorizon *horizon);
void ki_n64_canyon_sky_draw_low(surface_t *, const KiLayeredView *, const uint16_t *panorama,
                                unsigned shift, unsigned layers, const KiCanyonHorizon *,
                                unsigned quality);

void ki_n64_canyon_after_sky_submit(void (*work)(void));

extern unsigned ki_trial_danger;
void ki_trial_combiner(void);
void ki_trial_copy(void);
