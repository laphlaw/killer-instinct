#pragma once

#include "platform/n64/src/audio/audio.h"
#include "platform/n64/tools/background_half_domain.h"
#include <assert.h>
#include <string.h>

enum { KI_STAGE_LOAD_SCAN_BYTES = 16384 };

static inline KiN64BackgroundHalfDomain ki_stage_load_key_domain(const uint16_t *keys, size_t count,
                                                                 uint64_t *alpha) {
    assert(count % 4 == 0);
    const bool service = ki_n64_audio_load_yields();
    const size_t chunk = KI_STAGE_LOAD_SCAN_BYTES / sizeof *keys;
    KiN64BackgroundHalfDomain domain = {0, 0};
    *alpha = UINT64_MAX;
    for (size_t first = 0; first < count;) {
        size_t words = count - first;
        if (words > chunk) {
            words = chunk;
        }
        /* Test four RGBA5551 pixels in the same pass as the alpha check.
         * A full component has five consecutive ones starting at bit 1, 6
         * or 11 in its lane. Only count individual pixels on a failed group. */
        domain.examined += words;
        for (size_t i = 0; i < words; i += 4) {
            uint64_t value;
            memcpy(&value, keys + first + i, sizeof value);
            *alpha &= value;
            uint64_t pairs = value & (value >> 1);
            uint64_t full = pairs & (pairs >> 2) & (value >> 4);
            if (full & UINT64_C(0x0842084208420842)) {
                domain.violations += ki_n64_background_half_domain(keys + first + i, 4).violations;
            }
        }
        first += words;
        if (service) {
            ki_n64_audio_load_service();
        }
    }
    return domain;
}

static inline uint32_t ki_stage_load_bank_fingerprint(const void *data, size_t bytes) {
    const bool service = ki_n64_audio_load_yields();
    const uint8_t *p = data;
    uint32_t hash = 2166136261u;
    while (bytes) {
        size_t count = bytes > KI_STAGE_LOAD_SCAN_BYTES ? KI_STAGE_LOAD_SCAN_BYTES : bytes;
        for (size_t i = 0; i < count; ++i) {
            hash = (hash ^ p[i]) * 16777619u;
        }
        p += count;
        bytes -= count;
        if (service) {
            ki_n64_audio_load_service();
        }
    }
    return hash;
}

/* Packing removes key pixels unreachable from any camera in these two banks.
 * Only the two verified complete alternate banks may use their original renderer. */
static inline bool ki_stage_load_matches_fingerprint(uint32_t actual, uint32_t original) {
    return actual == original ||
           (original == 0x5c7fc041u && actual == 0x5bd5cbc7u) || /* Castle Entrance */
           (original == 0x881d55c2u && actual == 0x886f2a58u);   /* Skull Chamber */
}
