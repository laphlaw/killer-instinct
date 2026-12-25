/* A bat pose and a glow may occupy identical addresses in different banks. */
#include <assert.h>
#include <stdio.h>

#include "platform/n64/src/render/effects/effect_frame_cache.h"

static uint8_t storage[KI_EFFECT_FRAME_LINES * KI_EFFECT_FRAME_BYTES];
static KiEffectFrameCache cache;
static unsigned reads[2];

static void put_word(uint8_t *dst, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        dst[i] = value >> (8 * i);
    }
}

static bool read_group(unsigned bank, uint32_t offset, void *target, unsigned bytes) {
    /* Two eight-byte poses at the end of a group just above the normal
     * whole-group limit. The same frame numbers have different contents. */
    uint8_t data[KI_EFFECT_WHOLE_GROUP_BYTES + 16] = {0};
    const unsigned size = sizeof data;
    put_word(data + 4, size);
    put_word(data + 8, size - 16);
    put_word(data + 12, size - 8);
    data[size - 16] = 10 + bank;
    data[size - 8] = 20 + bank;
    assert(offset <= size && bytes <= size - offset);
    memcpy(target, data + offset, bytes);
    ++reads[bank];
    return true;
}

static bool read_body(uint32_t offset, void *target, unsigned bytes) {
    return read_group(0, offset, target, bytes);
}

static bool read_glow(uint32_t offset, void *target, unsigned bytes) {
    return read_group(1, offset, target, bytes);
}

static unsigned sample(KiEffectFrameRead read, unsigned frame, unsigned limit) {
    const uint8_t *raw =
        ki_effect_frame_lookup(&cache, storage, sizeof storage, 0, KI_EFFECT_WHOLE_GROUP_BYTES + 16,
                               2, frame, limit, read);
    assert(raw);
    return raw[0];
}

int main(void) {
    /* A bad limit must not let a whole group cross a cache line. */
    assert(!ki_effect_frame_lookup(&cache, storage, sizeof storage, 0, KI_EFFECT_FRAME_BYTES + 1, 2,
                                   1, KI_EFFECT_FRAME_BYTES + 1, read_body));
    assert(!cache.borrowed && !reads[0]);
    assert(sample(read_body, 1, KI_EFFECT_FRAME_BYTES) == 10);
    assert(sample(read_glow, 1, KI_EFFECT_FRAME_BYTES) == 11);
    assert(sample(read_body, 2, KI_EFFECT_FRAME_BYTES) == 20);
    assert(sample(read_glow, 2, KI_EFFECT_FRAME_BYTES) == 21);
    assert(reads[0] == 1 && reads[1] == 1);

    /* The regular glow policy still fetches the header and a single pose. */
    assert(sample(read_glow, 2, KI_EFFECT_WHOLE_GROUP_BYTES) == 21);
    assert(sample(read_glow, 2, KI_EFFECT_WHOLE_GROUP_BYTES) == 21);
    assert(reads[1] == 3);
    assert(sample(read_body, 1, KI_EFFECT_FRAME_BYTES) == 10 && reads[0] == 1);

    ki_effect_frame_release(&cache);
    memset(storage, 0, sizeof storage);
    assert(!cache.borrowed);
    assert(sample(read_body, 2, KI_EFFECT_FRAME_BYTES) == 20 && reads[0] == 2);
    puts("PASS: effect cache separates banks, reuses poses and releases borrowed storage");
    return 0;
}
