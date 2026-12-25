#include <libdragon.h>
#include <assert.h>
#include <string.h>
#include "canyon_direct.h"
#include "core/effects/hit_effects_render.h"
#include "canyon_foreground.h"
#include "canyon_layers.h"
#include "platform/n64/src/render/effects/scaled_additive_rgba.h"

void ki_n64_canyon_rgba_bind(const uint8_t *bundle) {
    ki_canyon_foreground_bind(bundle);
}

bool ki_n64_draw_large_scaled_rgba_sprite(uint16_t *pixels, const KiHitEffectVisual *view,
                                          const uint8_t *raw, size_t bytes, const uint16_t *palette,
                                          KiScaledSpriteFrame *frame) {
    return ki_draw_scaled_sprite_clipped(pixels, view, raw, bytes, palette, 0, 320, 240, frame);
}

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

static void scale_view(KiHitEffectVisual *view, unsigned quality) {
    int numerator = quality;
    view->screen_x_q16 = (view->screen_x_q16 * numerator) >> 2;
    view->screen_y_q16 = (view->screen_y_q16 * numerator) >> 2;
    view->scale_x = (view->scale_x * numerator) >> 2;
    view->scale_y = (view->scale_y * numerator) >> 2;
}

static bool sprite_visible(const KiHitEffectVisual *view, const uint8_t *pose, unsigned quality) {
    int x = ((view->screen_x_q16 >> 8) * 16 + 2048 -
             view->facing * (int16_t)le16(pose) * view->scale_x) >>
            12;
    int y = ((view->screen_y_q16 >> 8) * 16 + 2048 + (int16_t)le16(pose + 2) * view->scale_y) >> 12;
    int width = (le16(pose + 4) * view->scale_x + 4095) >> 12;
    int height = (le16(pose + 6) * view->scale_y + 4095) >> 12;
    if (view->facing < 0) {
        x -= width;
    }
    return x < (int)quality * 80 + 1 && x + width >= -1 && y >= 0 && y - height < (int)quality * 60;
}

static void draw_low_sprite(uint16_t *native, const KiHitEffectVisual *view, const uint8_t *pose,
                            const uint16_t *palette, unsigned quality) {
    if (view->scale_x > 0 && view->scale_y > 0) {
        ki_hit_effect_draw_rect_raw(native, view, pose, palette, 0, quality * 80, quality * 60);
    }
}

bool ki_n64_canyon_rgba_foreground(uint16_t *native, const KiLayeredAsset *a,
                                   const int32_t points[44][3], int front, unsigned layers,
                                   unsigned quality) {
    bool drawn = quality == 4;
    uint16_t palette[128];
    const uint8_t *pal = source(a, le32(source(a, 0x88600000, 4)) & ~7u, 256);
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = le16(pal + i * 2);
    }
    int64_t groups[3];
    groups[0] = le32(source(a, 0x88600008, 4));
    groups[1] = groups[0] + le32(source(a, groups[0] + 4, 4));
    groups[2] = groups[1] + le32(source(a, groups[1] + 4, 4));
    // Front ropes occupy points 0–1, rear anchors 2–3, and deck logs 4–43.
    unsigned first = front ? 0 : ki_canyon_layer_enabled(layers, KI_CANYON_ANCHORS) ? 2 : 4;
    unsigned end = front ? 2 : ki_canyon_layer_enabled(layers, KI_CANYON_DECK) ? 44 : 4;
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
        if (quality < 4) {
            scale_view(&view, quality);
            if (front && !sprite_visible(&view, pose, quality)) {
                continue;
            }
            if (front && !drawn) {
                sys_hw_memset(native, 0, 320 * 2 * (quality * 60));
            }
            draw_low_sprite(native, &view, pose, palette, quality);
            drawn = true;
            continue;
        }
        if (!ki_canyon_draw_foreground_sprite(native, a, &view, pose, le32(header + 4) - offset,
                                              palette, group, frame)) {
            ki_hit_effect_draw_raw(native, &view, pose, palette);
        }
    }
    return drawn;
}

void ki_n64_canyon_rgba_geometry(uint16_t *native, const KiLayeredAsset *a,
                                 const KiCanyonGeometry *g, unsigned quality) {
    assert(a->fields[11] == 1);
    uint16_t palette[128];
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
        const uint8_t *pose = source(a, group + offset, 8);
        if (quality < 4) {
            scale_view(&view, quality);
            draw_low_sprite(native, &view, pose, palette, quality);
        } else {
            ki_hit_effect_draw_raw(native, &view, pose, palette);
        }
    }
}

void ki_n64_coliseum_rgba_clouds(uint16_t *pixels, const KiLayeredAsset *a,
                                 const KiLayeredCloud *clouds, unsigned count) {
    assert(a->fields[15] == 1);
    uint16_t palette[128];
    uint16_t *native = pixels;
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
            if (pass && ki_n64_additive_rect_supported(&view)) {
                ki_n64_additive_rect_spans(native, &view, raw, a->glow_palette, 0, 320, 240, 1,
                                           true, false);
            } else {
                ki_hit_effect_draw_raw(native, &view, raw, pass ? a->glow_palette : palette);
            }
        }
    }
}
