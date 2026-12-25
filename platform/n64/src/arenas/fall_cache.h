#pragma once
#include "runtime/fall_scene.h"
#include <stdbool.h>

enum { KI_N64_FALL_CACHE_HEADER_BYTES = 64, KI_N64_FALL_CACHE_RAW_BYTES = 480640 };

/* Borrowed immutable cache/packet; both must survive normal→fall. Descriptor
 * validation belongs to normal load; decoding uses the existing reserved bank. */
typedef struct {
    KiFallMetadata metadata;
    const uint8_t *compressed;
    size_t compressed_bytes, output_capacity, input_offset;
    uint32_t raw_hash, binding;
} KiN64FallCache;

/* KIFC v2. Validates complete extents, header/source/record checksums, exact
 * SDK32KiB record parameters and original fall metadata. Failure clears cache. */
int ki_n64_fall_cache_bind(KiN64FallCache *, const void *cache, size_t cache_bytes,
                           const void *packet, size_t packet_bytes, unsigned stage);
/* out must be16-byte aligned/disjoint from both retained inputs and descriptor.
 * capacity_from_out covers offsetof(first)+cache.output_capacity, including
 * SDK overrun margin AFTER the image arrays. Place actor view after that extent.
 * verify_raw is true for diagnostics; shipping may disable it only after exact
 * builder/target qualification. No file I/O/allocation/source hash at the cut.
 * Success restores metadata and publishes all original pixels; failure is0. */
int ki_n64_fall_cache_decode(const KiN64FallCache *, KiFallAsset *out, size_t capacity_from_out,
                             bool verify_raw);
