#pragma once
#include "runtime/layered_stage.h"

enum { KI_N64_LAYERED_OBJECT_CACHE_BYTES = 4 * 320 * 51 * sizeof(uint16_t) };

static inline size_t ki_n64_layered_object_cache_offset(size_t bank_bytes) {
    return (bank_bytes + 15) & ~(size_t)15;
}

void ki_n64_layered_object_source_bind(const uint8_t *bundle, void *workspace, unsigned bytes);
const uint64_t *ki_n64_layered_object_source_words(const KiLayeredAsset *, const uint8_t *raw,
                                                   size_t bytes);
void ki_n64_layered_object_source_stats(unsigned out[4]);
