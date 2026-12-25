#include "ki2_layered_stage.h"
#define KI_FX_BGR_SURFACE 1
#undef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#define KI_FX_LINEAR_WRAP_RIGHT 312
#include "core/effects/hit_effects_render.h"
#include <limits.h>
#include <stdlib.h>

static uint32_t u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static const uint8_t *source(const Ki2StageAsset *a, uint32_t p, size_t n) {
    if (p < a->address || (uint64_t)p - a->address + n > a->bytes) {
        return NULL;
    }
    return a->data + (p - a->address);
}

static uint32_t pointer(const Ki2StageAsset *a, uint32_t p) {
    const uint8_t *b = source(a, p, 4);
    return b ? u32(b) : 0;
}

int ki2_layered_asset_open(Ki2LayeredAsset *a, const Ki2StageAsset *s, const uint8_t *b,
                           size_t bytes) {
    if (!a || !s || !b || bytes != 80 || memcmp(b, "KI2L", 4) || u32(b + 4) != 1 ||
        u32(b + 8) != 80 || u32(b + 12) != 32) {
        return 0;
    }
    Ki2LayeredAsset next = {.source = s};
    for (unsigned i = 0; i < 32; ++i) {
        next.water_palette[i] = (uint16_t)ki_fx_le16(b + 16 + i * 2);
    }
    *a = next;
    return 1;
}

void ki2_layered_stage_reset(Ki2LayeredStage *s) {
    /* Zero-initialize on first construction; partial source resets preserve
     * velocities, prior projected values, palette and water phase. */
    const float first[5][3] = {{0, 3, 5},
                               {-1.465f, 2.97f, .91f},
                               {1.465f, 2.97f, .91f},
                               {-1.465f, 2.97f, 1},
                               {1.465f, 2.97f, 1}};
    memcpy(s->mesh.vertex, first, sizeof first);
    float x = -1.365f, y = 3, curve = .018f;
    for (int i = 5; i < 45; ++i) {
        float *n = s->mesh.node[i];
        curve -= .0009f;
        n[0] = x;
        n[1] = 3;
        n[11] = y;
        n[7] = .055f;
        n[4] = .016f;
        n[8] = .4f;
        n[9] = 1;
        x += .07f;
        y -= curve;
    }
    const float anchors[5] = {3.02f, 3.05f, 3.07f, 3.11f, 3.13f};
    float left = -1.365f;
    for (unsigned i = 0; i < 5; ++i) {
        left -= .07f;
        for (unsigned side = 0; side < 2; ++side) {
            float *n = s->mesh.node[side ? 45 + i : 4 - i];
            n[0] = side ? x : left;
            n[1] = n[11] = anchors[i];
            n[7] = .055f;
            n[4] = .016f;
            n[8] = .4f;
            n[9] = 1;
        }
        x += .07f;
    }
    s->initialized = 1;
}

void ki2_layered_stage_project(Ki2LayeredStage *s, const KiLayeredCamera *c) {
    s->camera = *c;
    KiLayeredCamera adjusted = *c;
    /* KI2 C054's source2050 center is120, KI1's helper center is128.
     * Every other field matches135 captured projected scalars exactly. */
    adjusted.value[11] -= 8 * 65536;
    ki_layered_project_count(&adjusted, s->mesh.vertex, s->projected, 45);
}

int ki2_layered_stage_weight_x(const KiLayeredCamera *c, int32_t screen_x, int32_t ground,
                               int32_t *out) {
    if (!c || !out || c->value[4]) {
        return 0;
    }
    /* Original1ebc..1ef4 uses this actor scale and swaps raw Y/Z. Invert
     * the same projected ground plane, rather than the host's whole arena
     * extent: that extent placed P2's bridge dip about40px from its feet. */
    const float scale = 0.0000152f;
    float points[2][3] = {{0, 3.0f + (float)ground * scale, 68608.0f * scale},
                          {65536.0f * scale, 3.0f + (float)ground * scale, 68608.0f * scale}};
    int32_t projected[2][3] = {{0}};
    ki_layered_project_count(c, points, projected, 2);
    int64_t span = (int64_t)projected[1][0] - projected[0][0];
    if (!projected[0][2] || !projected[1][2] || span <= 0) {
        return 0;
    }
    double value = ((double)screen_x - projected[0][0]) * 65536.0 / (double)span;
    if (value < INT32_MIN || value > INT32_MAX) {
        return 0;
    }
    *out = (int32_t)llrint(value);
    return 1;
}

void ki2_layered_stage_tick(Ki2LayeredStage *s, const KiLayeredCamera *c, const int32_t x[2],
                            const int32_t air[2], unsigned alternate) {
    assert(s->initialized && alternate <= 1);
    KiLayeredMesh *m = &s->mesh;
    for (unsigned i = 0; i < 50; ++i) {
        s->actor_ground[i] = m->node[i][1];
    }
    for (unsigned sub = 0; sub < 3; ++sub) {
        for (int i = 4; i < 46; ++i) {
            m->node[i][5] = m->node[i][0];
            m->node[i][6] = m->node[i][1];
        }
        for (int i = 5; i < 45; ++i) {
            float *n = m->node[i], fx = 0, fy = 0;
            for (int side = 1; side >= -1; side -= 2) {
                float *other = m->node[i + side];
                float dx = other[5] - n[5], dy = other[6] - n[6];
                float length = sqrtf(dx * dx + dy * dy);
                if (length < n[7]) {
                    continue;
                }
                dx /= length;
                dy /= length;
                float force = (length - n[7]) / n[7];
                force *= n[8];
                fx += dx * force;
                fy += dy * force;
            }
            fy -= n[10];
            n[10] = 0;
            fx /= n[4];
            fy /= n[4];
            fy -= n[4];
            fx *= .036666665226221085f;
            fy *= .036666665226221085f;
            fx = n[2] + fx;
            fy = n[3] + fy;
            fx -= fx * .08f;
            fy -= fy * .08f;
            n[2] = fx;
            n[3] = fy;
            n[0] += fx * .036666665226221085f;
            n[1] += fy * .036666665226221085f;
            if (alternate) {
                n[1] = 3;
            }
        }
    }
    ki2_layered_stage_reweight(s, x, air, alternate);
    ++s->water_tick;
    ki2_layered_stage_project(s, c);
}

static int palette(const Ki2StageAsset *a, uint16_t pal[128]) {
    const uint8_t *p = source(a, pointer(a, 0x88618180), 256);
    if (!p) {
        return 0;
    }
    for (unsigned i = 0; i < 128; ++i) {
        pal[i] = (uint16_t)ki_fx_le16(p + i * 2);
    }
    return 1;
}

static int sprite(uint16_t *p, const Ki2StageAsset *a, uint32_t group, unsigned frame,
                  const uint16_t *pal, int xq16, int yq16, int scale, unsigned add) {
    const uint8_t *h = source(a, group, 12);
    if (!h || frame >= ki_fx_le16(h + 2)) {
        return 0;
    }
    uint32_t off = pointer(a, group + 8 + frame * 4);
    const uint8_t *raw = source(a, group + off, 8);
    if (!raw) {
        return 0;
    }
    unsigned height = ki_fx_le16(raw + 6);
    if (height > 2048) {
        return 0;
    }
    /* Validate all source scanline extents before the shared pure DDA reader. */
    const uint8_t *row = raw + 8;
    for (unsigned i = 0; i < height; ++i) {
        if (row < a->data || row >= a->data + a->bytes || !row[0] ||
            (size_t)(a->data + a->bytes - row) < row[0]) {
            return 0;
        }
        row += row[0];
    }
    if (scale <= 0 || scale > 65536) {
        return 1;
    }
    KiHitEffectVisual view = {xq16, yq16, scale, scale, 1, add};
    ki_hit_effect_draw_bounds_raw(p, &view, raw, pal, 0, 312);
    return 1;
}

static int floor_piece(uint16_t *p, const Ki2StageAsset *a, Ki2LayeredStage *s, unsigned index,
                       unsigned special, const uint16_t *pal) {
    int32_t *q = s->projected[index];
    uint32_t group;
    unsigned frame = 0;
    if (special) {
        group = pointer(a, special == 1 ? 0x88618188 : 0x88618190);
    } else {
        int framebank = ((q[2] >> 5) - 22528);
        if (framebank < 0) {
            framebank = 0;
        }
        framebank /= 1387;
        if (framebank >= 32) {
            framebank = 31;
        }
        group = pointer(a, 0x886183bc - (unsigned)framebank * 4);
        q[2] = 2097152;
        int phase = (q[0] >> 16) - 16;
        if (phase < 0) {
            phase = 0;
        }
        if (phase >= 288) {
            phase = 287;
        }
        frame = (unsigned)phase / 10;
    }
    return sprite(p, a, group, frame, pal, (q[0] >> 16) * 65536, (q[1] >> 16) * 65536, q[2] >> 9,
                  0);
}

int ki2_layered_stage_back(uint16_t p[320 * 240], const Ki2LayeredAsset *asset,
                           Ki2LayeredStage *s) {
    if (!p || !asset || !asset->source || !s || !s->initialized) {
        return 0;
    }
    const Ki2StageAsset *a = asset->source;
    uint16_t pal[128];
    if (!palette(a, pal)) {
        return 0;
    }
    static const unsigned groups[3] = {0x88618198, 0x88618198, 0x8861819c};
    static const int near_x[3] = {0xa300, 0x8d00, 0x4000}, far_x[3] = {0x13d00, 0x11600, 0xb300},
                     ys[3] = {0xe000, 0xda00, 0xd000};
    int32_t limit = 120000 - (int64_t)120000 * s->camera.value[3] / 180224;
    /* Imported Cinder launch zoom can exceed the original Bridge range. */
    if (limit < 0) {
        limit = 0;
    }
    uint32_t camera = (uint32_t)ki_layered_bounded(s->camera.value[0], -limit, limit) + 81152u;
    unsigned scroll = camera / 634;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned phase = (s->water_tick + (i == 1 ? 30 : 0)) % 80;
        int x = far_x[i] - (int)(((uint32_t)(far_x[i] - near_x[i]) * scroll) >> 8);
        if (!sprite(p, a, pointer(a, groups[i]), phase >> 2, asset->water_palette, x * 256,
                    ys[i] * 256, 4096, 1)) {
            return 0;
        }
    }
    for (unsigned index = 3; index < 45; ++index) {
        if (!floor_piece(p, a, s, index, index == 3 ? 1 : index == 4 ? 2 : 0, pal)) {
            return 0;
        }
        if (index >= 5 && index + 1 < 45 && (s->projected[index + 1][0] >> 16) >= 160) {
            for (unsigned reverse = 44; reverse > index; --reverse) {
                if (!floor_piece(p, a, s, reverse, 0, pal)) {
                    return 0;
                }
            }
            break;
        }
    }
    return 1;
}

int ki2_layered_stage_front(uint16_t p[320 * 240], const Ki2LayeredAsset *asset,
                            const Ki2LayeredStage *s) {
    if (!p || !asset || !asset->source || !s || !s->initialized) {
        return 0;
    }
    const Ki2StageAsset *a = asset->source;
    uint16_t pal[128];
    if (!palette(a, pal)) {
        return 0;
    }
    for (unsigned i = 1; i < 3; ++i) {
        const int32_t *q = s->projected[i];
        if (!sprite(p, a, pointer(a, i == 1 ? 0x8861818c : 0x88618194), 0, pal,
                    (q[0] >> 16) * 65536, (q[1] >> 16) * 65536, q[2] >> 9, 0)) {
            return 0;
        }
    }
    return 1;
}

int ki2_layered_camera_advance(KiLayeredCamera *c, const KiLayeredCameraInput *in, int32_t pan,
                               int32_t *target, int32_t *step) {
    if (!c || !in || !target || !step || in->mode > 1 || in->zoom_hold > 255 ||
        in->zoom_ticks > 255 || in->shake < -128 || in->shake > 127) {
        return 0;
    }
    int32_t x[2];
    for (unsigned i = 0; i < 2; ++i) {
        x[i] = ki_layered_bounded(in->x[i], -102400, 102400);
    }
    int32_t distance = (int32_t)llabs((int64_t)x[0] - x[1]);
    if (distance <= 57344) {
        distance = 57344 - ((57344 - distance) >> 2);
    }
    distance += 8192;
    if (!in->zoom_hold && in->zoom_ticks >= 32) {
        distance = 63488 + (int32_t)(in->zoom_ticks - 32) * 2048;
    }
    int64_t a = (int64_t)in->air[0] + (int64_t)in->velocity_y[0] * 4,
            b = (int64_t)in->air[1] + (int64_t)in->velocity_y[1] * 4;
    int64_t predicted = a > b ? a : b;
    int32_t vertical =
        ki_layered_floor_div((predicted - ki_layered_floor_div(predicted, 4) + 6144) * 2, 1);
    if (distance < vertical) {
        distance = vertical;
    }
    distance = ki_layered_bounded(distance, 58368, 180224);
    int32_t *q = c->value, delta = distance - q[3];
    if (delta < 0) {
        delta = ki_layered_bounded(ki_layered_floor_div(delta, 4), -25000, INT32_MAX);
    }
    q[3] = in->snap ? distance : q[3] + ki_layered_floor_div(delta, 8);
    if (q[3] >= 180224) {
        q[3] = 180224;
    }
    q[5] = q[3] >> 4;
    *target = ki_layered_floor_div((int64_t)x[0] + x[1], 2);
    q[2] = ki_layered_floor_div((int64_t)in->z[0] + in->z[1], 2);
    /* 1b78's a0 is unused; a1 is replaced, while P2's ground remains a2. */
    q[1] = 221184 +
           ki_layered_floor_div((int64_t)(in->mode ? -2816 : in->ground[0]) + in->ground[1], 2) +
           in->shake * 256;
    *step = in->snap
                ? *target - q[0]
                : ki_layered_bounded(ki_layered_floor_div((int64_t)*target - q[0], 8), -2048, 2048);
    int64_t next = (int64_t)q[0] + *step - pan;
    int32_t limit = 120000 - (int32_t)((int64_t)120000 * q[3] / 180224);
    q[0] = next < -limit ? -limit : next > limit ? limit : (int32_t)next;
    return 1;
}

void ki2_layered_stage_actor_point(const KiLayeredCamera *c, int32_t x, int32_t y, int32_t z,
                                   int32_t out[3]) {
    const float scale = 0.0000152f;
    float point[1][3] = {{(float)x * scale, 3.0f + (float)y * scale, (float)z * scale}};
    KiLayeredCamera adjusted = *c;
    adjusted.value[11] -= 8 * 65536;
    ki_layered_project_count(&adjusted, point, (int32_t (*)[3])out, 1);
}

void ki2_layered_stage_reweight(Ki2LayeredStage *s, const int32_t x[2], const int32_t air[2],
                                unsigned alternate) {
    assert(s && s->initialized && alternate <= 1);
    KiLayeredMesh *m = &s->mesh;
    for (int i = 5; i < 45; ++i) {
        float *n = m->node[i];
        float y = n[1];
        for (unsigned p = 0; p < 2; ++p) {
            if (!air[p]) {
                float distance = (float)x[p] / 65536.0f - n[0];
                float weight = .2f - fabsf(distance);
                if (weight >= 0) {
                    y -= weight / (alternate ? 16.0f : 13.0f);
                }
            }
        }
        m->vertex[i][0] = n[0];
        m->vertex[i][1] = y;
        m->vertex[i][2] = 1;
    }
}

int32_t ki2_layered_host_x(int32_t x, int32_t host_camera) {
    /* A stationary actor must keep the same bridge-space anchor while the
     * camera tracks another fighter. Clamping a camera-relative anchor made
     * both actors slide across the bridge near the right end of the arena. */
    (void)host_camera;
    return x - 264 * 256;
}

int32_t ki2_layered_ground(const float heights[50], int32_t x, unsigned alternate) {
    assert(heights && alternate <= 1);
    if (alternate) {
        return (int32_t)alternate;
    }
    if (x <= -94208 || x >= 94208) {
        return 1024;
    }
    int32_t offset = x + 113664, index = offset / 4641, remainder = offset % 4641;
    int32_t a = (int32_t)lrintf((heights[index] - 3.0f) * 65536.0f);
    int32_t b = (int32_t)lrintf((heights[index + 1] - 3.0f) * 65536.0f);
    uint32_t bits = (uint32_t)remainder * ((uint32_t)b - (uint32_t)a);
    int32_t product;
    memcpy(&product, &bits, 4);
    bits = (uint32_t)a + (uint32_t)(product / 4641);
    memcpy(&a, &bits, 4);
    return a;
}
