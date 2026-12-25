/* Focused shared resident compatibility and lossless native-cache host checks. */
#include "platform/n64/src/arenas/fall_cache.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int ki_mac_fall_open_before(KiMacFallAsset *, const void *, size_t, unsigned);
static KiMacFallAsset before, after;
static unsigned resident_cases, metadata_cases, cache_controls;

static void *load(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long z = ftell(f);
    assert(z > 0 && !fseek(f, 0, SEEK_SET));
    void *p = malloc(z);
    assert(p && fread(p, 1, z, f) == (size_t)z && !fclose(f));
    *n = z;
    return p;
}

static unsigned le32(const unsigned char *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static uint32_t be32(const unsigned char *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put32(unsigned char *p, uint32_t n) {
    p[0] = n >> 24;
    p[1] = n >> 16;
    p[2] = n >> 8;
    p[3] = n;
}

static uint32_t fnv(const void *v, size_t n) {
    const unsigned char *p = v;
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static int zero(const void *p, size_t n) {
    const unsigned char *s = p;
    while (n--) {
        if (*s++) {
            return 0;
        }
    }
    return 1;
}

static void resident(const void *p, size_t n, unsigned stage, int expected) {
    memset(&before, 0xa5, sizeof before);
    memset(&after, 0xa5, sizeof after);
    int a = ki_mac_fall_open_before(&before, p, n, stage),
        b = ki_mac_fall_open(&after, p, n, stage);
    if (a != expected || b != a || memcmp(&before, &after, sizeof before)) {
        fprintf(stderr, "RESIDENT_DIFF case=%u stage=%u expected=%d old=%d new=%d bytes_equal=%u\n",
                resident_cases, stage, expected, a, b, !memcmp(&before, &after, sizeof before));
    }
    assert(a == expected && b == a && !memcmp(&before, &after, sizeof before));
    ++resident_cases;
}

static void metadata(const void *p, size_t n, unsigned stage) {
    KiMacFallMetadata m;
    assert(ki_mac_fall_metadata_open(&m, p, n, stage));
    memset(&after, 0xa5, sizeof after);
    assert(ki_mac_fall_metadata_apply(&after, &m));
    const unsigned char *s = (void *)after.first;
    for (unsigned i = 0; i < KI_N64_FALL_CACHE_RAW_BYTES; ++i) {
        assert(s[i] == 0xa5);
    }
    memcpy(after.first, before.first, sizeof before.first);
    memcpy(after.second, before.second, sizeof before.second);
    assert(ki_mac_fall_metadata_apply(&after, &m) && !memcmp(&before, &after, sizeof before));
    ++metadata_cases;
}

static void reject(KiN64FallCache *c, const void *blob, size_t n, const void *p, size_t pn) {
    memset(c, 0xa5, sizeof *c);
    assert(!ki_n64_fall_cache_bind(c, blob, n, p, pn, 9) && zero(c, sizeof *c));
    ++cache_controls;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    char path[4096];
    for (unsigned stage = KI1_STAGE_CASTLE_ROOFTOP; stage <= KI1_STAGE_SKY_PLATFORM; ++stage) {
        assert(snprintf(path, sizeof path, "%s/stage%u/fall.bin", argv[1], stage) <
               (int)sizeof path);
        size_t n;
        unsigned char *p = load(path, &n), *copy = malloc(n);
        assert(copy);
        resident(p, n, stage, 1);
        metadata(p, n, stage);
        resident(NULL, n, stage, 0);
        resident(p, 4079, stage, 0);
        resident(p, n - 1, stage, 0);
        resident(p, n, stage == KI1_STAGE_SKY_PLATFORM ? 8 : 9, 0);
        size_t first = 4064 + (size_t)le32(p + 4064 + 8) - 0x88600000u,
               second = 4064 + (size_t)le32(p + 4064 + 12) - 0x88600000u;
        assert(first < n && second < n);
        const size_t changes[] = {0, 4, 8, 12, 16, 20, 24, 28, 160, first, second};
        for (unsigned i = 0; i < sizeof changes / sizeof *changes; ++i) {
            memcpy(copy, p, n);
            copy[changes[i]] ^= 1;
            resident(copy, n, stage, 0);
            KiMacFallMetadata m;
            memset(&m, 0xa5, sizeof m);
            assert(!ki_mac_fall_metadata_open(&m, copy, n, stage) && zero(&m, sizeof m));
        }
        for (unsigned i = 0; i < 2; ++i) {
            memcpy(copy, p, n);
            memset(copy + 4064 + i * 4, 0xff, 4);
            resident(copy, n, stage, 0);
            KiMacFallMetadata m;
            assert(!ki_mac_fall_metadata_open(&m, copy, n, stage) && zero(&m, sizeof m));
        }
        free(copy);
        free(p);
    }
    assert(snprintf(path, sizeof path, "%s/stage9/fall.bin", argv[1]) < (int)sizeof path);
    size_t pn, n;
    unsigned char *p = load(path, &pn), *blob = load(argv[2], &n), *copy = malloc(n),
                  *changed = malloc(pn);
    assert(copy && changed);
    uint32_t original_blob_hash = fnv(blob, n);
    KiN64FallCache cache;
    assert(ki_n64_fall_cache_bind(&cache, blob, n, p, pn, 9));
    assert(cache.output_capacity == 481152 && cache.metadata.stage == KI1_STAGE_SKY_PLATFORM);
    resident(p, pn, 9, 1);
    size_t used = offsetof(KiMacFallAsset, first) + cache.output_capacity;
    unsigned char *allocation = aligned_alloc(16, (used + 128 + 15) & ~(size_t)15);
    assert(allocation);
    KiMacFallAsset *out = (void *)(allocation + 64);
    for (unsigned verify = 0; verify < 2; ++verify) {
        memset(allocation, 0xa5, used + 128);
        assert(ki_n64_fall_cache_decode(&cache, out, used, verify) &&
               !memcmp(out, &before, sizeof before));
        for (unsigned i = 0; i < 64; ++i) {
            assert(allocation[i] == 0xa5 && allocation[64 + used + i] == 0xa5);
        }
    }
    assert(!ki_n64_fall_cache_decode(&cache, out, used - 1, 1) &&
           !ki_n64_fall_cache_decode(&cache, (void *)((unsigned char *)out + 2), used, 1));
    cache_controls += 2;
    for (unsigned i = 0; i < 16; ++i) {
        memcpy(copy, blob, n);
        copy[i * 4] ^= 1;
        reject(&cache, copy, n, p, pn);
    }
    for (unsigned i = 0; i < 15; ++i) {
        if (i == 7) {
            continue;
        }
        memcpy(copy, blob, n);
        put32(copy + i * 4, be32(copy + i * 4) ^ 1);
        put32(copy + 60, fnv(copy, 60));
        reject(&cache, copy, n, p, pn);
    }
    memcpy(copy, blob, n);
    copy[n - 1] ^= 1;
    reject(&cache, copy, n, p, pn);
    memcpy(copy, blob, n);
    copy[68] ^= 1;
    put32(copy + 52, fnv(copy + 64, n - 64));
    put32(copy + 60, fnv(copy, 60));
    reject(&cache, copy, n, p, pn);
    memcpy(changed, p, pn);
    changed[0] ^= 1;
    reject(&cache, blob, n, changed, pn);
    memcpy(copy, blob, n);
    put32(copy + 20, fnv(changed, pn));
    put32(copy + 60, fnv(copy, 60));
    reject(&cache, copy, n, changed, pn);
    reject(&cache, blob, n - 1, p, pn);
    reject(&cache, blob, 63, p, pn);
    reject(&cache, blob, n, p, pn - 1);
    memcpy(copy, blob, n);
    put32(copy + 28, be32(copy + 28) ^ 1);
    put32(copy + 60, fnv(copy, 60));
    assert(ki_n64_fall_cache_bind(&cache, copy, n, p, pn, 9));
    assert(!ki_n64_fall_cache_decode(&cache, out, used, 1));
    assert(ki_n64_fall_cache_decode(&cache, out, used, 0) && !memcmp(out, &before, sizeof before));
    ++cache_controls;
    assert(ki_n64_fall_cache_bind(&cache, blob, n, p, pn, 9));
    assert(fnv(blob, n) == original_blob_hash);
    printf("FALL_CACHE_HOST COMPLETE resident_cases=%u metadata_stages=%u cache_controls=%u "
           "raw_bytes=480640 guards=128 verify_on_off=1 default_failure_bytes_exact=1\n",
           resident_cases, metadata_cases, cache_controls);
    free(allocation);
    free(copy);
    free(changed);
    free(blob);
    free(p);
    return 0;
}
