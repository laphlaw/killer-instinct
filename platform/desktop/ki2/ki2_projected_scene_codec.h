#pragma once
#include "ki2_projected_scene.h"

/* K2PS v1 (ordinary) / v2 (high-launch pitch), explicit little-endian fields with byte-packed
 * flags. Every owned object slot is retained, including inactive slots preserved by source loads.
 * Camera pitch is derived from actor_rig on load; no wire-size change.
 * Asset bytes/constants and KiGame are outside this presentation-only codec. */
enum { KI2_PROJECTED_SCENE_STATE_BYTES = 7390 };

size_t ki2_projected_scene_state_size(void);
size_t ki2_projected_scene_save(const Ki2ProjectedScene *, const Ki2ProjectedAsset *, void *,
                                size_t);
/* Checks source identity/object count against an already opened asset.
 * Failure leaves the destination scene unchanged. */
int ki2_projected_scene_load(Ki2ProjectedScene *, const Ki2ProjectedAsset *, const void *, size_t);
