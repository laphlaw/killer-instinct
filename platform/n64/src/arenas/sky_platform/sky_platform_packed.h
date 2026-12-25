#pragma once

#include <surface.h>
#include "runtime/projected_draw.h"

int ki_sky_platform_decode_packed(uint16_t *pixels, const KiProjectedAsset *asset, unsigned frame);
int ki_sky_platform_decode_packed_rgba(uint16_t *pixels, const KiProjectedAsset *asset,
                                       unsigned frame);
// Queues the indexed background and leaves target attached on success.
bool ki_sky_platform_attach_indexed_rgba(surface_t *target, uint16_t *pixels,
                                         const KiProjectedAsset *asset, unsigned frame);

void ki_sky_platform_release_indexed_block(void);
