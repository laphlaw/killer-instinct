#pragma once
#include <stddef.h>
#include <stdint.h>
#include "core/render/projected_fall.h"

/* Disposable immutable-asset decode cache; all progression lives in KiGame. */
typedef struct {
    const uint8_t *packet;
    size_t bytes;
    uint16_t palette[128];
    uint32_t group, frames;
    uint16_t first[320 * 480], second[320 * (6 + 240 + 25)];
    unsigned stage;
} KiFallAsset;

/* Small immutable metadata snapshot for predecoded presentation caches. It
 * retains the original packet/group/palette; it contains no gameplay owner. */
typedef struct {
    const uint8_t *packet;
    size_t bytes;
    uint16_t palette[128];
    uint32_t group, frames;
    unsigned stage;
} KiFallMetadata;

/* Validates the original envelope/offsets/all overlay RLE and both image headers,
 * without entropy-decoding images. Clears out on failure. The caller must bind
 * exact cached pixels to the unchanged packet and keep that packet alive. */
int ki_fall_metadata_open(KiFallMetadata *, const void *, size_t, unsigned stage);
/* Restores metadata/header/palette after cache expansion; preserves every image
 * word. Both complete first/second arrays must already contain qualified pixels. */
int ki_fall_metadata_apply(KiFallAsset *, const KiFallMetadata *);
int ki_fall_open(KiFallAsset *, const void *, size_t, unsigned stage);
int ki_fall_open_with_service(KiFallAsset *, const void *, size_t, unsigned stage,
                              void (*service)(void));
const uint16_t *ki_fall_background_pixels(const KiFallAsset *, const KiProjectedFallScene *);
int ki_fall_background(uint16_t *, const KiFallAsset *, const KiProjectedFallScene *);
int ki_fall_overlay(uint16_t *, const KiFallAsset *, const KiProjectedFallScene *);
int ki_fall_overlay_rgba(uint16_t *, const KiFallAsset *, const KiProjectedFallScene *);
