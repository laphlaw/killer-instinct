#include "ki2_projected_objects.h"
#include "core/render/layered_projection.h"
#include <limits.h>
#include <string.h>
#define KI_FX_BGR_SURFACE 1
#undef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#include "core/effects/hit_effects_render.h"
#define BASE UINT32_C(0x88618000)

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t s32(uint32_t v) {
    int32_t s;
    memcpy(&s, &v, 4);
    return s;
}

static int64_t s64(uint64_t v) {
    int64_t s;
    memcpy(&s, &v, 8);
    return s;
}

static int32_t add(int32_t a, int32_t b) {
    return s32((uint32_t)a + (uint32_t)b);
}

static int32_t sub(int32_t a, int32_t b) {
    return s32((uint32_t)a - (uint32_t)b);
}

static int64_t product(int64_t a, int64_t b) {
    return s64((uint64_t)a * (uint64_t)b);
}

static int64_t sum(int64_t a, int64_t b) {
    return s64((uint64_t)a + (uint64_t)b);
}

static int64_t difference(int64_t a, int64_t b) {
    return s64((uint64_t)a - (uint64_t)b);
}

static unsigned byte(const uint32_t *o, unsigned at) {
    return (o[at / 4] >> ((at % 4) * 8)) & 255;
}

static void setbyte(uint32_t *o, unsigned at, unsigned v) {
    unsigned shift = (at % 4) * 8;
    o[at / 4] = (o[at / 4] & ~(255u << shift)) | ((v & 255u) << shift);
}

static uint32_t random_next(Ki2ProjectedObjects *s) {
    uint64_t x = (uint64_t)(int64_t)s32(s->random);
    uint64_t next = ((x << 63) >> 31) | ((x << 31) >> 32);
    next ^= (x << 44) >> 32;
    s->random = (uint32_t)(next ^ ((next >> 20) & 4095));
    return s->random;
}

int ki2_projected_constants_open(Ki2ProjectedConstants *out, const uint8_t *data, size_t bytes) {
    if (!out || !data || bytes != 1976 || memcmp(data, "K2PC", 4) || le32(data + 4) != 4 ||
        le32(data + 8) != 1976 || le32(data + 12) != 348 || le32(data + 16) != 19) {
        return 0;
    }
    memcpy(out->sequence, data + 20, 348);
    for (unsigned i = 0; i < 19; ++i) {
        for (unsigned j = 0; j < 32; ++j) {
            out->additive[i][j] = (uint16_t)ki_fx_le16(data + 368 + (i * 32 + j) * 2);
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < 2; ++j) {
            out->entrance[i][j] = s32(le32(data + 1584 + (i * 2 + j) * 4));
        }
    }
    for (unsigned i = 0; i < 90; ++i) {
        out->angle_threshold[i] = s32(le32(data + 1616 + i * 4));
    }
    return 1;
}

void ki2_projected_objects_reset(Ki2ProjectedObjects *s, const Ki2ProjectedAsset *a) {
    if (!s || !a) {
        return;
    }
    s->count = a->object_count;
    memcpy(s->value, a->object, a->object_count * sizeof a->object[0]);
}

static int sequence(uint32_t *o, const Ki2ProjectedConstants *c, unsigned address,
                    unsigned repeats) {
    unsigned phase = byte(o, 0x22), at = address + phase;
    if (at >= sizeof c->sequence) {
        return 0;
    }
    unsigned frame = c->sequence[at];
    if (frame == 255) {
        unsigned loops = (byte(o, 0x23) + 1) & 255;
        setbyte(o, 0x22, 0);
        setbyte(o, 0x23, loops);
        if (loops == repeats) {
            setbyte(o, 0x22, 255);
        }
        frame = c->sequence[address];
    } else {
        setbyte(o, 0x22, phase + 1);
    }
    setbyte(o, 0x1e, frame);
    return 1;
}

static int update_method0(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)s;
    (void)c;
    unsigned frame = byte(o, 0x1e);
    if (!(clock & 7)) {
        if (++frame == 11) {
            frame = 0;
        }
        setbyte(o, 0x1e, frame);
    }
    o[0] = (uint32_t)add(s32(o[0]), frame < 4 ? -1 : 1);
    return 1;
}

static int update_method1(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)c;
    unsigned wait = byte(o, 0x21);
    if (wait) {
        setbyte(o, 0x21, wait - 1);
        o[1] = (uint32_t)-20;
        return 1;
    }
    o[1] = 0;
    if (!(clock & 3)) {
        unsigned frame = byte(o, 0x1e) + 1;
        if (frame == 14) {
            uint32_t random = random_next(s);
            int32_t x = add(s32(o[0]), random & 511);
            if (x >= 500) {
                x = add(x, -600);
            }
            o[0] = (uint32_t)x;
            setbyte(o, 0x21, random & 255);
            frame = 0;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

static int update_method2(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)c;
    setbyte(o, 0x1f, 0);
    int32_t x = add(s32(o[0]), s32(o[3]));
    if (x < -1500) {
        x = 1500;
        o[1] = random_next(s) & 255;
        o[2] = (random_next(s) & 511) + 280;
    }
    o[0] = (uint32_t)x;
    if ((clock & 127) == 127) {
        uint32_t random = random_next(s) & 255;
        if (random < 81) {
            setbyte(o, 0x21, (byte(o, 0x21) + 1) & 1);
        }
    }
    int direction = byte(o, 0x21) ? -1 : 1;
    if (byte(o, 0x1e) >= 35) {
        o[1] = (uint32_t)add(s32(o[1]), direction);
    }
    if (!(clock & 1)) {
        unsigned frame = byte(o, 0x1e) + 1;
        if (frame == 40) {
            frame = 30;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

static int update_method3(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    if (byte(o, 0x22) == 255) {
        uint32_t random = random_next(s);
        setbyte(o, 0x22, 0);
        unsigned mode;
        if (!(random & 7)) {
            int32_t x = s32(o[0]), home = s32(o[3]);
            mode = 0;
            if (add(home, 40) < x) {
                mode = 1;
            } else if (!(x < add(home, -40))) {
                if (!((random >> 1) & 1)) {
                    mode = 1;
                }
            }
        } else {
            random = random_next(s);
            mode = (random & 1) ? 5 : (((random >> 1) & 1) + 2);
        }
        setbyte(o, 0x21, mode);
        setbyte(o, 0x23, 0);
        setbyte(o, 0x22, 0);
        setbyte(o, 0x20, 0);
        clock = 0;
    }
    unsigned mode = byte(o, 0x21);
    if (mode == 0) {
        if (!(clock & 1) && !sequence(o, c, 0x1f, 1)) {
            return 0;
        }
        o[0] = (uint32_t)add(s32(o[0]), 1);
    } else if (mode == 1) {
        if (!(clock & 1) && !sequence(o, c, 0x14, 1)) {
            return 0;
        }
        o[0] = (uint32_t)add(s32(o[0]), -1);
    } else if (mode == 2) {
        if (!(clock & 3) && !sequence(o, c, 0, 1)) {
            return 0;
        }
    } else if (mode == 3) {
        if (!(clock & 3) && !sequence(o, c, 0x2a, 1)) {
            return 0;
        }
    } else if (mode == 4) {
        if (!sequence(o, c, 0x41, 1)) {
            return 0;
        }
        int velocity = byte(o, 0x22) < 14 ? -4 : 4;
        o[1] = (uint32_t)add(s32(o[1]), velocity);
        if (byte(o, 0x22) == 255) {
            o[1] = o[4];
        }
    } else if (mode == 5) {
        if (!(clock & 3) && !sequence(o, c, 0x3e, 4)) {
            return 0;
        }
    }
    return 1;
}

static int update_method4(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)s;
    return (clock & 1) || sequence(o, c, 0x5b, 1);
}

static int update_method5(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)s;
    (void)c;
    if (!(clock & 1)) {
        unsigned frame = byte(o, 0x1e) + 1;
        if (frame == 19) {
            frame = 0;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

static int update_method6(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)clock;
    int32_t wait = s32(o[5]);
    if (wait > 0) {
        o[5] = (uint32_t)(wait - 1);
        return 1;
    }
    if ((random_next(s) & 255) < 6) {
        o[5] = 60;
    }
    int32_t mode = add(s32(o[3]), 1);
    if (mode >= 3) {
        mode = 0;
    }
    o[3] = (uint32_t)mode;
    o[4] = 1;
    setbyte(o, 0x1e, 1 + (uint32_t)mode * 10);
    int dx = (int8_t)c->sequence[0x6e + 2], dz = (int8_t)c->sequence[0x6e + 3];
    int32_t x = add(s32(o[0]), dx);
    if (x < -1000) {
        x = 300;
    }
    o[0] = (uint32_t)x;
    o[2] = (uint32_t)add(s32(o[2]), dz);
    return 1;
}

static int update_method7(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)c;
    int32_t x = add(s32(o[0]), 2);
    if (x >= 920) {
        x = -920;
    }
    o[0] = (uint32_t)x;
    if (s->flags[byte(o, 0x21)]) {
        setbyte(o, 0x1e, byte(o, 0x22) + 3);
        return 1;
    }
    if (!(clock & 7)) {
        unsigned base = byte(o, 0x22), frame = byte(o, 0x1e) + 1;
        if (frame > base + 3) {
            frame = base;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

static int update_method8(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)c;
    int32_t x = add(s32(o[0]), 2);
    if (x >= 920) {
        x = -920;
    }
    o[0] = (uint32_t)x;
    if (!(clock & 1)) {
        unsigned frame = byte(o, 0x1e) + 1;
        if (frame == 9) {
            if (!(random_next(s) & 3)) {
                o[1] = o[4];
                s->flags[byte(o, 0x21)] = 1;
            } else {
                o[1] = 400;
                s->flags[byte(o, 0x21)] = 0;
            }
            frame = 0;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

static int update_method9(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o,
                          unsigned clock) {
    (void)s;
    (void)c;
    int32_t x = add(s32(o[0]), (int8_t)byte(o, 0x21));
    if (x >= 300) {
        o[1] = o[4];
        x = s32(o[3]);
    }
    o[0] = (uint32_t)x;
    o[1] = (uint32_t)add(s32(o[1]), (int8_t)byte(o, 0x22));
    if (!(clock & 3)) {
        unsigned frame = byte(o, 0x1e) + 1;
        if (frame == 10) {
            frame = 0;
        }
        setbyte(o, 0x1e, frame);
    }
    return 1;
}

/* Advances one object by its method, after its clock. */
static int update(Ki2ProjectedObjects *s, const Ki2ProjectedConstants *c, uint32_t *o) {
    setbyte(o, 0x20, byte(o, 0x20) + 1);
    unsigned method = byte(o, 0x1c), clock = byte(o, 0x20);
    if (method == 255) {
        return 1;
    }
    switch (method) {
    case 0:
        return update_method0(s, c, o, clock);
    case 1:
        return update_method1(s, c, o, clock);
    case 2:
        return update_method2(s, c, o, clock);
    case 3:
        return update_method3(s, c, o, clock);
    case 4:
        return update_method4(s, c, o, clock);
    case 5:
        return update_method5(s, c, o, clock);
    case 6:
        return update_method6(s, c, o, clock);
    case 7:
        return update_method7(s, c, o, clock);
    case 8:
        return update_method8(s, c, o, clock);
    case 9:
        return update_method9(s, c, o, clock);
    default:
        return 0;
    }
}

int ki2_projected_object_command_advance(Ki2ProjectedObjects *s, const Ki2ProjectedAsset *a,
                                         const Ki2ProjectedConstants *c, unsigned command) {
    if (!s || !a || !c || command >= a->command_count || s->count != a->object_count) {
        return 0;
    }
    const Ki2ProjectedCommand *cmd = &a->command[command];
    for (unsigned i = 0; i < cmd->count; ++i) {
        unsigned index = cmd->object[i];
        if (index >= s->count || !update(s, c, s->value[index])) {
            return 0;
        }
    }
    return 1;
}

static int advance_pass(Ki2ProjectedObjects *s, const Ki2ProjectedAsset *a,
                        const Ki2ProjectedConstants *c, unsigned pass) {
    for (unsigned i = 0; i < a->pass_count[pass]; ++i) {
        if (!ki2_projected_object_command_advance(s, a, c, a->pass[pass][i])) {
            return 0;
        }
    }
    return 1;
}

int ki2_projected_objects_advance(Ki2ProjectedObjects *s, const Ki2ProjectedAsset *a,
                                  const Ki2ProjectedConstants *c, const Ki2ProjectedCamera *camera,
                                  unsigned active) {
    if (!s || !a || !c || !camera || active > 1) {
        return 0;
    }
    if (active) {
        for (unsigned i = 0; i < a->command_count; ++i) {
            if (!ki2_projected_object_command_advance(s, a, c, i)) {
                return 0;
            }
        }
    }
    if (!advance_pass(s, a, c, 0)) {
        return 0;
    }
    Ki2ProjectedVisit order[KI2_PROJECTED_POLYGONS * 2];
    size_t count = 0;
    if (!ki2_projected_order(a, camera, order, sizeof order / sizeof *order, &count)) {
        return 0;
    }
    int actors = 0;
    for (size_t i = 0; i < count; ++i) {
        const Ki2ProjectedPolygon *p = &a->polygon[order[i].polygon];
        if (p->descriptor[0] == 1 && p->descriptor[1] < 0) {
            if (p->descriptor[1] == -1) {
                if (!advance_pass(s, a, c, 1) || !advance_pass(s, a, c, 2)) {
                    return 0;
                }
                actors = 1;
            }
            continue;
        }
        if (p->object_command != 255 &&
            !ki2_projected_object_command_advance(s, a, c, p->object_command)) {
            return 0;
        }
    }
    return actors || (advance_pass(s, a, c, 1) && advance_pass(s, a, c, 2));
}

static const uint8_t *source(const Ki2ProjectedAsset *a, uint32_t pointer, size_t n) {
    if (pointer < BASE || (uint64_t)(pointer - BASE) + n > a->bytes) {
        return NULL;
    }
    return a->bundle + (pointer - BASE);
}

static int sprite(uint16_t *pixels, const Ki2ProjectedAsset *a, uint32_t group, unsigned frame,
                  const uint16_t *palette, int x, int y, int scale, unsigned flip,
                  unsigned additive) {
    const uint8_t *h = source(a, group, 12);
    if (!h || frame >= ki_fx_le16(h + 2)) {
        return 0;
    }
    const uint8_t *entry = source(a, group + 8 + frame * 4, 4);
    if (!entry) {
        return 0;
    }
    const uint8_t *raw = source(a, group + le32(entry), 8);
    if (!raw) {
        return 0;
    }
    unsigned rows = ki_fx_le16(raw + 6);
    if (rows > 2048) {
        return 0;
    }
    const uint8_t *row = raw + 8;
    for (unsigned i = 0; i < rows; ++i) {
        if (row < a->bundle || row >= a->bundle + a->bytes || !row[0] ||
            (size_t)(a->bundle + a->bytes - row) < row[0]) {
            return 0;
        }
        row += row[0];
    }
    if (scale <= 0) {
        return 1;
    }
    /* The original raw owner clips vertical rows before run dispatch. Near
     * world objects can project much larger than the viewport while lying
     * wholly below/above it; reject neither the scene nor their valid scale. */
    int64_t top = ((int64_t)y * 4096 + 2048 + (int64_t)(int16_t)ki_fx_le16(raw + 2) * scale) >> 12;
    int64_t output_rows = ((int64_t)rows * scale) >> 12;
    if (!output_rows || top < 0 || top - output_rows + 1 >= 240) {
        return 1;
    }
    /* Source has no16x cap. All run products retain32-bit original widths;
     * reject only values that cannot be represented safely by this primitive. */
    if ((int64_t)scale * 255 > INT_MAX || (int64_t)scale * rows > INT_MAX ||
        (int64_t)scale * ki_fx_le16(raw + 4) > INT_MAX) {
        return 0;
    }
    KiHitEffectVisual view = {
        s32((uint32_t)x << 16), s32((uint32_t)y << 16), scale, scale, flip ? -1 : 1, additive};
    ki_hit_effect_draw_bounds_raw(pixels, &view, raw, palette, 0, 320);
    return 1;
}

int ki2_projected_object_command_draw(uint16_t pixels[76800], const Ki2ProjectedObjects *s,
                                      const Ki2ProjectedAsset *a, const Ki2ProjectedConstants *c,
                                      const Ki2ProjectedCamera *camera,
                                      const Ki2ProjectedBackdrop *back, unsigned command) {
    if (!pixels || !s || !a || !c || !camera || !back || command >= a->command_count ||
        s->count != a->object_count) {
        return 0;
    }
    int backdrop_x = 0;
    if (a->settings[4] == 2 || a->settings[4] == 3) {
        int64_t target = a->settings[4] == 3 ? (int64_t)back->target_x * 256 : 0;
        backdrop_x = s32((uint32_t)(((int64_t)sub(0, camera->yaw) * 65536 + target) / 0x33333));
        if (a->settings[4] == 3) {
            backdrop_x %= 640;
            if (backdrop_x < -159) {
                backdrop_x = -160;
            }
            if (backdrop_x > 159) {
                backdrop_x = 160;
            }
        }
    }
    const Ki2ProjectedCommand *cmd = &a->command[command];
    for (unsigned i = 0; i < cmd->count; ++i) {
        unsigned index = cmd->object[i];
        if (index >= s->count) {
            return 0;
        }
        const uint32_t *o = s->value[index];
        int x, y, scale;
        if (o[6]) {
            int32_t wx = sub(s32(o[0]), camera->x), wy = sub(s32(o[1]), camera->y),
                    wz = sub(s32(o[2]), camera->z);
            int64_t xx = sum(product(wz, camera->sine), product(wx, camera->cosine));
            int64_t zz = difference(product(wz, camera->cosine), product(wx, camera->sine));
            int64_t yy = (int64_t)wy * 65536;
            if (camera->pitch) {
                float angle = (float)camera->pitch / 65536.0f;
                double cs = ki_layered_source_cos(angle), sn = ki_layered_source_sin(angle);
                int64_t old = yy;
                yy = (int64_t)llrint(yy * cs + zz * sn);
                zz = (int64_t)llrint(zz * cs - old * sn);
            }
            if (zz < 65536) {
                continue;
            }
            x = s32((uint32_t)(product(xx, 240) / zz) + 160);
            y = s32(120 - (uint32_t)(product(yy, 240) / zz));
            int64_t factor = s64((uint64_t)o[6] << 16);
            factor = sum(s64((uint64_t)factor << 7), s64((uint64_t)factor << 6));
            scale = s32((uint32_t)(factor / zz)) >> 4;
        } else {
            x = add(sub(s32(o[0]), backdrop_x), 160);
            y = sub(120, s32(o[1]));
            scale = 4096;
        }
        if (x < -2000 || x >= 2321) {
            continue;
        }
        unsigned groupbyte = byte(o, 0x1d), group = groupbyte & 63, frame = byte(o, 0x1e),
                 flip = byte(o, 0x1f), shade = byte(o, 0x23);
        const uint8_t *entry = source(a, BASE + 0x8040 + group * 12, 12);
        if (!entry) {
            return 0;
        }
        if ((groupbyte & 192) != 192) {
            const uint8_t *palette = source(a, le32(entry), 256);
            if (!palette) {
                return 0;
            }
            uint16_t colors[128];
            for (unsigned j = 0; j < 128; ++j) {
                colors[j] = (uint16_t)ki_fx_le16(palette + j * 2);
            }
            if (!sprite(pixels, a, le32(entry + 4), frame, colors, x, y, scale, flip, 0)) {
                return 0;
            }
        }
        if (groupbyte & 128) {
            if (shade >= 19 || !sprite(pixels, a, le32(entry + 8), frame, c->additive[shade], x, y,
                                       scale, flip, 1)) {
                return 0;
            }
        }
    }
    return 1;
}
