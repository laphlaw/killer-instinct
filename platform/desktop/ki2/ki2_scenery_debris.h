#pragma once
#include "ki2_scenery_props.h"

enum { KI2_SCENERY_DEBRIS_ASSET_BYTES = 312 };

typedef struct Ki2SceneryDebrisAsset {
    Ki2StageAsset templates;
    const uint8_t *sine;
} Ki2SceneryDebrisAsset;

int ki2_scenery_debris_asset_open(Ki2SceneryDebrisAsset *, const uint8_t *, size_t);
/* Original14ef0: signed angle branches are intentional, including negative
 * Castle angles. Rotation returns source a3/t0, before16-bit actor stores. */
void ki2_scenery_debris_rotate(const Ki2SceneryDebrisAsset *, int32_t angle, int32_t forward,
                               int32_t sideways, int32_t out[2]);
/* Original07e60, including first-free allocation, per-piece random calls and
 * original sequence setup. Returns0 for invalid inputs or a full represented
 * pool: original allocator's unrepresented slot40 spill remains explicit. */
int ki2_scenery_debris_spawn(Ki2SceneryProps *, const Ki2SceneryPropAsset *,
                             const Ki2SceneryDebrisAsset *, unsigned parent,
                             uint32_t template_address, int count, int32_t elevation_offset,
                             int32_t angle_offset, uint32_t rate, Ki2SceneryRandom, void *);
void ki2_scenery_debris_vertical(uint8_t actor[256]);
/* Original05ffc. The two source7030/7034 outputs are retained if no motion. */
void ki2_scenery_debris_horizontal(uint8_t actor[256], int32_t delta[2]);
