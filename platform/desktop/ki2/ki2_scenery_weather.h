#pragma once
#include "ki2_scenery_props.h"

typedef struct Ki2SceneryWeatherAsset {
    const uint8_t *templates, *sequences;
    Ki2StageAsset art;
    unsigned template_bytes;
} Ki2SceneryWeatherAsset;

int ki2_scenery_weather_asset_open(Ki2SceneryWeatherAsset *, const uint8_t *, size_t);
/* Original13450: source frame/intro/rate inputs and random words are explicit.
 * A saturated40-slot pool's original spill lies outside the represented pool;
 * return0 instead of inventing replacement/drop behavior. */
int ki2_scenery_weather_emit(Ki2SceneryProps *, const Ki2SceneryPropAsset *,
                             const Ki2SceneryWeatherAsset *, unsigned parent, uint32_t frame,
                             unsigned intro, uint32_t rate, Ki2SceneryRandom, void *);
