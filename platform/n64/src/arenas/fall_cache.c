#include "fall_cache.h"
#include "core/stages.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/audio/audio.h"
/* Pinned SDK level1 memory decoder; the public fd loader uses this same entry.
 * Its documented inplace margin/alignment is reproduced below, without I/O. */
extern int decompress_lz4_full_inplace(const unsigned char *, size_t, unsigned char *, size_t);
#else
/* Host checks link the pinned SDK's own safe LZ4 C decoder. */
extern int LZ4_decompress_safe(const char *, char *, int, int);
#endif
_Static_assert(offsetof(KiFallAsset, second) ==
                   offsetof(KiFallAsset, first) + sizeof(((KiFallAsset *)0)->first),
               "Fall images must be contiguous");
_Static_assert(sizeof(((KiFallAsset *)0)->first) + sizeof(((KiFallAsset *)0)->second) ==
                   KI_N64_FALL_CACHE_RAW_BYTES,
               "Complete fall image bytes");
#ifdef N64
_Static_assert(!(offsetof(KiFallAsset, first) & 15), "Native SDK image output alignment");
#endif
enum { BOUND = 0x4b494643 };

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t hash(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
#ifdef N64
    if (ki_n64_audio_load_yields()) {
        while (n > 16384) {
            for (unsigned i = 0; i < 16384; ++i) {
                h = (h ^ *p++) * 16777619u;
            }
            n -= 16384;
            ki_n64_audio_load_service();
        }
    }
#endif
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static int variable(const uint8_t *p, size_t n, size_t *at, uint32_t *out) {
    uint32_t v = 0;
    for (unsigned shift = 0; shift <= 28; shift += 7) {
        if (*at >= n) {
            return 0;
        }
        unsigned b = p[(*at)++];
        if (shift == 28 && (b & 0xf0)) {
            return 0;
        }
        v |= (uint32_t)(b & 127) << shift;
        if (!(b & 128)) {
            *out = v;
            return 1;
        }
    }
    return 0;
}

static uintptr_t address(const void *p) {
#ifdef N64
    return PhysicalAddr(p);
#else
    return (uintptr_t)p;
#endif
}

static int overlaps(const void *a, size_t na, const void *b, size_t nb) {
    uintptr_t x = address(a), y = address(b);
    return x <= y ? y - x < na : x - y < nb;
}

int ki_n64_fall_cache_bind(KiN64FallCache *c, const void *blob, size_t bytes, const void *packet,
                           size_t packet_bytes, unsigned stage) {
    if (!c) {
        return 0;
    }
    memset(c, 0, sizeof *c);
    const uint8_t *p = blob;
    if (!p || !packet || bytes < 64 || bytes > INT_MAX || packet_bytes > INT_MAX ||
        stage < KI1_STAGE_CASTLE_ROOFTOP || stage > KI1_STAGE_SKY_PLATFORM ||
        memcmp(p, "KIFC", 4) || be32(p + 4) != 2 || be32(p + 8) != bytes || be32(p + 12) != stage ||
        be32(p + 16) != packet_bytes || be32(p + 24) != KI_N64_FALL_CACHE_RAW_BYTES ||
        be32(p + 32) != 64 || be32(p + 36) != bytes - 64 || be32(p + 40) != 128 ||
        be32(p + 44) != 153600 || be32(p + 48) != 86720 || hash(p, 60) != be32(p + 60) ||
        hash(packet, packet_bytes) != be32(p + 20) || hash(p + 64, bytes - 64) != be32(p + 52)) {
        return 0;
    }
    const uint8_t *r = p + 64;
    size_t n = bytes - 64, at = 5;
    uint32_t compressed, raw, margin;
    if (n < 8 || memcmp(r, "DCA5", 4) || r[4] != 0x14 || !variable(r, n, &at, &compressed) ||
        !variable(r, n, &at, &raw) || !variable(r, n, &at, &margin) ||
        raw != KI_N64_FALL_CACHE_RAW_BYTES || !compressed || compressed > INT_MAX ||
        margin != (compressed >> 8) + 32) {
        return 0;
    }
    if (at & 1) {
        if (at >= n || r[at]) {
            return 0;
        }
        ++at;
    }
    if (compressed != n - at) {
        return 0;
    }
    /* Exact pinned SDK asset_buf_size:8-byte assembly overrun, source4-alignment,
     * then16-byte allocation rounding. Keep input offset before final rounding. */
    size_t capacity = (size_t)raw + margin + 8;
    if (capacity < compressed) {
        return 0;
    }
    size_t input = capacity - compressed;
    capacity += (-input) & 3;
    input = (input + 3) & ~(size_t)3;
    capacity = (capacity + 15) & ~(size_t)15;
    if (capacity > INT_MAX || capacity != be32(p + 56) ||
        !ki_fall_metadata_open(&c->metadata, packet, packet_bytes, stage)) {
        memset(c, 0, sizeof *c);
        return 0;
    }
    c->compressed = r + at;
    c->compressed_bytes = compressed;
    c->output_capacity = capacity;
    c->input_offset = input;
    c->raw_hash = be32(p + 28);
    c->binding = BOUND;
    return 1;
}

int ki_n64_fall_cache_decode(const KiN64FallCache *c, KiFallAsset *out, size_t capacity,
                             bool verify_raw) {
    if (!c || c->binding != BOUND || !out || ((uintptr_t)out & 15) ||
        c->output_capacity > SIZE_MAX - offsetof(KiFallAsset, first)) {
        return 0;
    }
    size_t used = offsetof(KiFallAsset, first) + c->output_capacity;
    if (capacity < used || overlaps(out, used, c, sizeof *c) ||
        overlaps(out, used, c->compressed, c->compressed_bytes) ||
        overlaps(out, used, c->metadata.packet, c->metadata.bytes)) {
        return 0;
    }
    uint8_t *p = (uint8_t *)out + offsetof(KiFallAsset, first);
    memcpy(p + c->input_offset, c->compressed, c->compressed_bytes);
#ifdef N64
    int bytes = decompress_lz4_full_inplace(p + c->input_offset, c->compressed_bytes, p,
                                            KI_N64_FALL_CACHE_RAW_BYTES);
#else
    int bytes = LZ4_decompress_safe((const char *)p + c->input_offset, (char *)p,
                                    (int)c->compressed_bytes, KI_N64_FALL_CACHE_RAW_BYTES);
#endif
    if (bytes != KI_N64_FALL_CACHE_RAW_BYTES || (verify_raw && hash(p, bytes) != c->raw_hash)) {
        return 0;
    }
#ifndef N64
    /* The cache is BE target words; host-only oracle checks use native words. */
    for (unsigned i = 0; i < KI_N64_FALL_CACHE_RAW_BYTES; i += 2) {
        uint16_t v = (uint16_t)p[i] << 8 | p[i + 1];
        memcpy(p + i, &v, 2);
    }
#endif
    return ki_fall_metadata_apply(out, &c->metadata);
}
