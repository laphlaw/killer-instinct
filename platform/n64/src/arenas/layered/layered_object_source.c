/* N64-owned immutable object source packing in a revocable bank-tail lease. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "layered_object_source.h"

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static const uint8_t *source(const KiLayeredAsset *a, int64_t address, size_t bytes) {
    int64_t off = address - 0x88600000u;
    assert(off >= 0 && (uint64_t)off <= a->bytes && bytes <= a->bytes - (size_t)off);
    return a->bundle + off;
}

typedef struct {
    const uint8_t *start;
    size_t bytes;
    uint64_t *quad;
} SourceCache;

static const uint8_t *bound;
static uint8_t *space;
static unsigned used, capacity;
static SourceCache cached[4];
static unsigned hits, misses, declines;

void ki_n64_layered_object_source_bind(const uint8_t *b, void *workspace, unsigned bytes) {
    bound = b;
    space = workspace;
    capacity = bytes;
    used = 0;
    memset(cached, 0, sizeof cached);
    assert(!space || !((uintptr_t)space & 7));
}

void ki_n64_layered_object_source_stats(unsigned out[4]) {
    out[0] = hits;
    out[1] = misses;
    out[2] = declines;
    out[3] = used;
}

const uint64_t *ki_n64_layered_object_source_words(const KiLayeredAsset *a, const uint8_t *raw,
                                                   size_t bytes) {
    if (a->bundle != bound || !space || !bytes || (bytes & 7)) {
        ++declines;
        return NULL;
    }
    for (unsigned i = 0; i < 4; i++) {
        if (cached[i].start && raw >= cached[i].start &&
            (size_t)(raw - cached[i].start) <= cached[i].bytes &&
            bytes <= cached[i].bytes - (size_t)(raw - cached[i].start) &&
            !((raw - cached[i].start) & 7)) {
            ++hits;
            return cached[i].quad + (raw - cached[i].start) / 8;
        }
    }
    /* Fixed canonical images have320x51pixels. Admit only complete, immutable
     * original images. Other object dimensions stay on the original arithmetic. */
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *begin = source(a, le32(source(a, 0x88600030 + i * 4, 4)), 8) + 8;
        if (raw < begin || (size_t)(raw - begin) > 32640 || bytes > 32640 - (size_t)(raw - begin) ||
            ((raw - begin) & 7)) {
            continue;
        }
        if (!cached[i].start) {
            if (32640 > capacity - used) {
                ++declines;
                return NULL;
            }
            source(a, 0x88600000u + (begin - a->bundle), 32640);
            uint64_t *q = (void *)(space + used);
            for (unsigned j = 0; j < 32640; j += 8) {
                uint64_t v = 0;
                for (unsigned k = 0; k < 8; k++) {
                    v |= (uint64_t)begin[j + k] << (k * 8);
                }
                q[j / 8] = v;
            }
            cached[i] = (SourceCache){begin, 32640, q};
            used += 32640;
            ++misses;
        }
        ++hits;
        return cached[i].quad + (raw - begin) / 8;
    }
    ++declines;
    return NULL;
}
