#pragma once

/* Sixteen references form a complete nine-word block. Each extraction's
 * shift and boundary are constant after unrolling. */
static void stage_unpack_proven_range(uint32_t *references, const uint32_t *words,
                                      unsigned key_base) {
    for (unsigned base = 0; base < 4800; base += 16, words += 9) {
#pragma GCC unroll 16
        for (unsigned lane = 0; lane < 16; ++lane) {
            const unsigned bit = lane * 18;
            const unsigned word = bit / 32, shift = bit % 32;
            unsigned reference = (words[word] << shift) >> 14;
            if (shift >= 15) {
                reference |= words[word + 1] >> (46 - shift);
            }
            references[base + lane] = key_base + reference;
        }
    }
}

static inline void stage_decode_references(KiStage *stage, const uint32_t *d) {
    unsigned key_base = d[0] * STAGE_PIXELS;
    if (!d[1]) {
        for (int by = 0; by < 60; ++by) {
            for (int bx = 0; bx < 80; ++bx) {
                stage->references[by * 80 + bx] = key_base + by * 4 * STAGE_WIDTH + bx * 4;
            }
        }
    } else if (key_base <= 8 * STAGE_PIXELS - 1 - ((1u << 18) - 1) - (3 * STAGE_WIDTH + 3)) {
        /* Every 18-bit reference and the last pixel of its 4x4 block
         * fit in the key bank. Later keys retain the per-reference check. */
        const uint32_t *words = (const uint32_t *)(stage->cache + d[1]);
        stage_unpack_proven_range(stage->references, words, key_base);
    } else {
        const uint32_t *words = (const uint32_t *)(stage->cache + d[1]);
        unsigned word = 0, bit = 0;
        for (int i = 0; i < 4800; ++i) {
            unsigned reference = (words[word] << bit) >> 14;
            if (bit >= 15) {
                reference |= words[word + 1] >> (46 - bit);
            }
            bit += 18;
            if (bit >= 32) {
                bit -= 32;
                ++word;
            }
            stage->references[i] = key_base + reference;
            assertf(stage->references[i] + 3 * STAGE_WIDTH + 3 < 8 * STAGE_PIXELS,
                    "Glacius block exceeds key bank");
        }
    }
}
