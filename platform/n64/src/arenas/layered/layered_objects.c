#include "platform/n64/src/arenas/layered/layered_object_source.h"
#include "runtime/layered_stage.h"
#include <assert.h>

/* Field 12 holds the original object-list enable flag in the KILS descriptor. */
enum { OBJECTS = 12 };

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static const uint8_t *source(const KiLayeredAsset *a, int64_t address, size_t bytes) {
    int64_t off = address - 0x88600000;
    assert(off >= 0 && (uint64_t)off <= a->bytes && bytes <= a->bytes - (size_t)off);
    return a->bundle + off;
}

static uint16_t *destination(uint16_t *p, int offset, unsigned count) {
    assert(offset >= 0 && offset <= 76800 && (unsigned)offset + count <= 76800);
    return p + offset;
}

void __wrap_ki_layered_objects(uint16_t *p, const KiLayeredAsset *a, const KiLayeredObject *objects,
                               unsigned count, int vertical_offset) {
    if (!a->fields[OBJECTS]) {
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        const KiLayeredObject *o = objects + i;
        /* 16648 uses the pre-update x for this draw. The raw image has four
         * subpixel variants, selected before centering/alignment/clipping. */
        const uint8_t *raw = source(a, le32(source(a, 0x88600030 + (o->x & 3) * 4, 4)), 8) + 8;
        int x = o->x - (o->width >> 1), y = o->y, width = o->width, height = o->height;
        if (y + height <= 0 || x >= 320 || x + width <= 0 || y > 239 - height) {
            continue;
        }
        if (y < 0) {
            height += y;
            raw -= o->width * y * 2;
            y = 0;
        }
        x &= ~3;
        int clipped = 0;
        if (x < 0) {
            width += x;
            clipped -= x;
            raw -= x * 2;
            x = 0;
        }
        if (x + width > 320) {
            clipped += x + width - 320;
            width = 320 - x;
        }
        int groups = width >> 2;
        if (!groups) {
            continue;
        }
        assert(clipped + width == o->width);
        const uint64_t *packed = o->width == 320 && height > 0 && height <= 51
                                     ? ki_n64_layered_object_source_words(
                                           a, raw, (size_t)(height - 1) * 640 + groups * 8)
                                     : NULL;
        for (int row = 0; row < height; ++row) {
            int draw_y = y + row + vertical_offset;
            if ((unsigned)draw_y >= 240) {
                continue;
            }
            uint16_t *out = destination(p, draw_y * 320 + x, groups * 4);
            const uint8_t *line = raw + row * o->width * 2;
            assert(line >= a->bundle && line + groups * 8 <= a->bundle + a->bytes);
            for (int col = 0; col < groups; ++col) {
                uint64_t s = packed ? packed[(line - raw) / 8 + col] : 0, dst = 0;
#pragma GCC unroll 4
                for (int k = 0; k < 4; ++k) {
                    const uint8_t *q = line + (col * 4 + k) * 2;
                    if (!packed) {
                        s |= (uint64_t)le16(q) << (k * 16);
                    }
                    dst |= (uint64_t)out[col * 4 + k] << (k * 16);
                }
                if (!s) {
                    continue;
                }
                /* Original 64-bit packed saturating add, including lane carries. */
                uint64_t sum = dst + s, carry = (dst ^ s ^ sum) & UINT64_C(0x8420842084208420);
                uint64_t result = (sum - carry) | (carry - (carry >> 5));
#pragma GCC unroll 4
                for (int k = 0; k < 4; ++k) {
                    out[col * 4 + k] = result >> (k * 16);
                }
            }
        }
    }
}
