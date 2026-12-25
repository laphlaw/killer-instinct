/* Native stage5/20 source-word layers. Pure draw functions: animation/object
 * lifecycle belongs to tick updates, never to render frequency. */
#include "runtime/layered_stage.h"
#define KI_FX_BGR15_SURFACE 1
#include "runtime/layered_stage/foreground.h"
#include "core/stages.h"
#include <assert.h>
#include <string.h>

enum {
    STRIDE,
    OPAQUE_SOURCE,
    OPAQUE_DEST,
    OPAQUE_HEIGHT,
    BLEND_SOURCE,
    BLEND_DEST,
    BLEND_HEIGHT,
    SKY_DEST,
    SKY_HEIGHT,
    SKY_COUNT,
    SKY_CADENCE,
    GEOMETRY,
    OBJECTS,
    SKY_EXTEND,
    SKY_SHIFT,
    CLOUDS
};

static unsigned le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (uint32_t)le16(p + 2) << 16;
}

int ki_layered_asset_open(KiLayeredAsset *a, KiLayeredInitial *initial, const uint8_t *data,
                          size_t size) {
    if (!a || !initial || !data || size < 336 || memcmp(data, "KILS", 4) || le32(data + 4) != 1 ||
        le32(data + 8) != size) {
        return 0;
    }
    unsigned stage = le32(data + 12), mode = le32(data + 16), bundle_bytes = le32(data + 24);
    if (!((stage == KI1_STAGE_CANYON && mode == 0 && bundle_bytes == 4020 * 512) ||
          (stage == KI1_STAGE_COLISEUM && mode == 1 && bundle_bytes == 3212 * 512))) {
        return 0;
    }
    const unsigned offsets[] = {336, bundle_bytes, 64, 100, 164, 4, 244, 6, 0, 0, 0};
    for (unsigned i = 0; i < 11; ++i) {
        if (le32(data + 20 + i * 4) != offsets[i]) {
            return 0;
        }
    }
    if (size != 336 + bundle_bytes) {
        return 0;
    }
    for (unsigned i = 328; i < 336; ++i) {
        if (data[i]) {
            return 0;
        }
    }
    KiLayeredInitial init = {.original_stage = stage, .mode = mode};
    uint32_t depth = le32(data + 64);
    memcpy(&init.origin_depth, &depth, 4);
    if (init.origin_depth != (mode ? 2.8f : 5.0f)) {
        return 0;
    }
    for (unsigned i = 0; i < 32; ++i) {
        init.glow_palette[i] = le16(data + 100 + i * 2);
    }
    for (unsigned i = 0; i < 4; ++i) {
        const uint8_t *p = data + 164 + i * 20;
        init.objects[i] =
            (KiLayeredObject){(int32_t)le32(p), (int32_t)le32(p + 4), (int32_t)le32(p + 8),
                              (int32_t)le32(p + 12), (int32_t)le32(p + 16)};
    }
    for (unsigned i = 0; i < 6; ++i) {
        const uint8_t *p = data + 244 + i * 14;
        init.clouds[i] = (KiLayeredCloud){
            (int16_t)le16(p),     (int16_t)le16(p + 2),  (int16_t)le16(p + 4), (int16_t)le16(p + 6),
            (int16_t)le16(p + 8), (int16_t)le16(p + 10), (int16_t)le16(p + 12)};
    }
    *initial = init;
    *a = (KiLayeredAsset){
        .bundle = data + 336, .bytes = bundle_bytes, .glow_palette = initial->glow_palette};
    for (unsigned i = 0; i < 16; ++i) {
        a->fields[i] = (int16_t)le16(data + 68 + i * 2);
    }
    ki_layered_foreground_bind(a->bundle);
    return 1;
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

#include "runtime/layered_stage/panorama.inc"

void ki_layered_objects(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredObject *objects,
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
        for (int row = 0; row < height; ++row) {
            int draw_y = y + row + vertical_offset;
            if ((unsigned)draw_y >= 240) {
                continue;
            }
            uint16_t *out = destination(p, draw_y * 320 + x, groups * 4);
            const uint8_t *line = raw + row * o->width * 2;
            assert(line >= a->bundle && line + groups * 8 <= a->bundle + a->bytes);
            for (int col = 0; col < groups; ++col) {
                uint64_t s = 0, dst = 0;
                for (int k = 0; k < 4; ++k) {
                    const uint8_t *q = line + (col * 4 + k) * 2;
                    s |= (uint64_t)le16(q) << (k * 16);
                    dst |= (uint64_t)out[col * 4 + k] << (k * 16);
                }
                if (!s) {
                    continue;
                }
                /* Original 64-bit packed saturating add, including lane carries. */
                uint64_t sum = dst + s, carry = (dst ^ s ^ sum) & UINT64_C(0x8420842084208420);
                uint64_t result = (sum - carry) | (carry - (carry >> 5));
                for (int k = 0; k < 4; ++k) {
                    out[col * 4 + k] = result >> (k * 16);
                }
            }
        }
    }
}

static int frame_scratch_valid(const uint16_t *p, const uint16_t *scratch, size_t words) {
    if (!p || !scratch || words < KI_LAYERED_FRAME_PIXELS) {
        return 0;
    }
    uintptr_t x = (uintptr_t)p, y = (uintptr_t)scratch;
    if (x % _Alignof(uint16_t) || y % _Alignof(uint16_t)) {
        return 0;
    }
    return (x < y ? y - x : x - y) >= KI_LAYERED_FRAME_PIXELS * sizeof(uint16_t);
}

int ki_layered_clouds_scratch(uint16_t p[76800], const KiLayeredAsset *a,
                              const KiLayeredCloud *clouds, unsigned count, uint16_t *native,
                              size_t words) {
    if (!frame_scratch_valid(p, native, words)) {
        return 0;
    }
    if (!a->fields[CLOUDS]) {
        return 1;
    }
    /* Reuse the original body/additive DDA, preserving source-color arithmetic.
     * Input and output are BGR; a host adapter converts them. */
    uint16_t palette[128];
    native = p; /* Same15-bit result after every pixel, no full-frame roundtrip. */
    /* 19080 aligns palette roots down to eight bytes before copying64 words. */
    const uint8_t *pal = source(a, le32(source(a, 0x8860001c, 4)) & ~7u, 256);
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = le16(pal + i * 2);
    }
    for (unsigned i = 0; i < count; ++i) {
        const KiLayeredCloud *o = clouds + i;
        if (o->countdown) {
            continue;
        }
        assert(o->phase >= 0 && o->phase < 48 && o->scale > 0);
        int x = o->x - o->velocity;
        if (x < 0) {
            x += 1280;
        }
        KiHitEffectVisual view = {(x >> 2) * 65536, o->y * 65536, o->scale, o->scale, 1, 0};
        for (unsigned pass = 0; pass < 2; ++pass) {
            int64_t group = le32(source(a, 0x88600014 + pass * 4, 4));
            const uint8_t *header = source(a, group, 8);
            assert((unsigned)(o->phase >> 1) < header[2]);
            unsigned offset = le32(source(a, group + 8 + (o->phase >> 1) * 4, 4));
            assert(offset < le32(header + 4));
            const uint8_t *raw = source(a, group + offset, 8);
            view.additive = pass;
            assert(!pass || a->glow_palette);
            /* cc90 sets61fc=2;10cbc selects global effect palette2 for s6=96. */
            ki_hit_effect_draw_raw(native, &view, raw, pass ? a->glow_palette : palette);
        }
    }
    return 1;
}

void ki_layered_clouds(uint16_t p[76800], const KiLayeredAsset *a, const KiLayeredCloud *clouds,
                       unsigned count) {
    if (!a->fields[CLOUDS]) {
        return;
    }
    uint16_t native[KI_LAYERED_FRAME_PIXELS];
    int ok = ki_layered_clouds_scratch(p, a, clouds, count, native, KI_LAYERED_FRAME_PIXELS);
    assert(ok);
    (void)ok;
}

static int layered_foreground(uint16_t *p, const KiLayeredAsset *a, const int32_t points[44][3],
                              int front, uint16_t *native, size_t words, unsigned layers) {
    if (!frame_scratch_valid(p, native, words)) {
        return 0;
    }
    uint16_t palette[128];
    native = p; /* Same15-bit result after every pixel, no full-frame roundtrip. */
    const uint8_t *pal = source(a, le32(source(a, 0x88600000, 4)) & ~7u, 256);
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = le16(pal + i * 2);
    }
    int64_t groups[3];
    groups[0] = le32(source(a, 0x88600008, 4));
    groups[1] = groups[0] + le32(source(a, groups[0] + 4, 4));
    groups[2] = groups[1] + le32(source(a, groups[1] + 4, 4));
    // Front ropes occupy points 0–1, rear anchors 2–3, and deck logs 4–43.
    unsigned first = front ? 0 : ki_layered_foreground_enabled(layers, KI_LAYERED_ANCHORS) ? 2 : 4;
    unsigned end = front ? 2 : ki_layered_foreground_enabled(layers, KI_LAYERED_DECK) ? 44 : 4;
    for (unsigned i = first; i < end; ++i) {
        unsigned group = front ? 2 : i < 4 ? 1 : 0, frame = 0;
        int facing = (front ? i == 1 : i == 3) ? -1 : 1;
        if (!group) {
            int column = (points[i][0] >> 16) - 16;
            if (column < 0) {
                column = 0;
            }
            if (column > 287) {
                column = 287;
            }
            frame = (unsigned)(column / 10) ^ 31;
        }
        const uint8_t *header = source(a, groups[group], 8);
        assert(frame < header[2]);
        unsigned offset = le32(source(a, groups[group] + 8 + frame * 4, 4));
        assert(offset < le32(header + 4));
        KiHitEffectVisual view = {(points[i][0] >> 8) * 256,
                                  (points[i][1] >> 8) * 256,
                                  points[i][2] >> 9,
                                  points[i][2] >> 9,
                                  facing,
                                  0};
        assert(view.scale_x > 0);
        const uint8_t *pose = source(a, groups[group] + offset, 8);
        if (!ki_layered_foreground_sprite(native, a, &view, pose, le32(header + 4) - offset,
                                          palette, group, frame)) {
            ki_hit_effect_draw_raw(native, &view, pose, palette);
        }
    }
    return 1;
}

int ki_layered_foreground_scratch(uint16_t p[76800], const KiLayeredAsset *a,
                                  const int32_t points[44][3], int front, uint16_t *native,
                                  size_t words) {
    return layered_foreground(p, a, points, front, native, words, KI_LAYERED_ALL);
}

#include "runtime/layered_stage/entries.inc"

void ki_layered_foreground(uint16_t p[76800], const KiLayeredAsset *a, const int32_t points[44][3],
                           int front) {
    uint16_t native[KI_LAYERED_FRAME_PIXELS];
    int ok = ki_layered_foreground_scratch(p, a, points, front, native, KI_LAYERED_FRAME_PIXELS);
    assert(ok);
    (void)ok;
}

int ki_layered_canyon_geometry_scratch(uint16_t p[76800], const KiLayeredAsset *a,
                                       const KiCanyonGeometry *g, uint16_t *native, size_t words) {
    if (!frame_scratch_valid(p, native, words)) {
        return 0;
    }
    assert(a->fields[GEOMETRY] == 1);
    uint16_t palette[128];
    native = p; /* Same15-bit result after every pixel, no full-frame roundtrip. */
    const uint8_t *pal = source(a, le32(source(a, 0x88600020, 4)) & ~7u, 256);
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = le16(pal + i * 2);
    }
    int64_t group = le32(source(a, 0x88600024, 4));
    const uint8_t *header = source(a, group, 8);
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *q = g->actor[i].value;
        assert(q[KI_CG_POINT] == (int)i * 2 && q[KI_CG_FRAME] >= 0 && q[KI_CG_SCALE_SHIFT] >= 0 &&
               q[KI_CG_SCALE_SHIFT] < 32);
        unsigned frame = q[KI_CG_FRAME] >> 1;
        assert(frame < le16(header + 2));
        unsigned offset = le32(source(a, group + 8 + frame * 4, 4));
        assert(offset < le32(header + 4));
        const int32_t *point = g->projected[q[KI_CG_POINT]];
        int scale = (point[2] >> 8) >> q[KI_CG_SCALE_SHIFT];
        KiHitEffectVisual view = {(point[0] >> 8) * 256, (point[1] >> 8) * 256, scale, scale, 1, 0};
        ki_hit_effect_draw_raw(native, &view, source(a, group + offset, 8), palette);
    }
    return 1;
}

void ki_layered_canyon_geometry(uint16_t p[76800], const KiLayeredAsset *a,
                                const KiCanyonGeometry *g) {
    uint16_t native[KI_LAYERED_FRAME_PIXELS];
    int ok = ki_layered_canyon_geometry_scratch(p, a, g, native, KI_LAYERED_FRAME_PIXELS);
    assert(ok);
    (void)ok;
}
