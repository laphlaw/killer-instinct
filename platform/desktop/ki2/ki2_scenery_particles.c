#include "ki2_scenery_particles.h"
#define KI_FX_BGR_SURFACE 1
#undef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#define KI_FX_LINEAR_WRAP_RIGHT 312
#include "core/effects/hit_effects_render.h"
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t signed_word(uint32_t u) {
    int32_t n;
    memcpy(&n, &u, 4);
    return n;
}

static int32_t integer(const uint8_t *p) {
    return signed_word(word(p));
}

static int half(const uint8_t *p) {
    unsigned u = ki_fx_le16(p);
    return u < 32768 ? (int)u : (int)u - 65536;
}

static void putword(uint8_t *p, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(n >> (i * 8));
    }
}

static void puthalf(uint8_t *p, int n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)((unsigned)n >> 8);
}

static int32_t add(int32_t a, int32_t b) {
    return signed_word((uint32_t)a + (uint32_t)b);
}

int ki2_scenery_particle_asset_open(Ki2SceneryParticleAsset *out, const uint8_t *b, size_t n) {
    if (!out || !b || n != 32 + 19 * 128 + 8860 || memcmp(b, "K2PF", 4) || word(b + 4) != 1 ||
        word(b + 8) != n || word(b + 12) != 0x88095d00 || word(b + 16) != 8860 ||
        word(b + 20) != 19 || word(b + 24) != 32 || word(b + 28)) {
        return 0;
    }
    Ki2SceneryParticleAsset a = {.generic = {b + 32 + 19 * 128, 8860, 0x88095d00, {0}}};
    for (unsigned i = 0; i < 19; ++i) {
        for (unsigned j = 0; j < 64; ++j) {
            a.additive[i][j] = (uint16_t)ki_fx_le16(b + 32 + (i * 64 + j) * 2);
        }
    }
    *out = a;
    return 1;
}

int ki2_scenery_castle_emit(Ki2SceneryParticles *s, const int32_t position[3],
                            Ki2SceneryRandom random, void *context) {
    if (!s || !position || !random) {
        return 0;
    }
    uint32_t offset = (random(context) & 63) * 256, rare = random(context) & 63;
    unsigned type = rare ? 15 : 7, life = rare ? 23 : 100;
    int32_t height = add(position[2], rare ? 0 : 3072);
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        uint8_t *p = s->value[i];
        if (p[0]) {
            continue;
        }
        memset(p, 0, 28);
        p[0] = (uint8_t)type;
        p[1] = (uint8_t)life;
        p[3] = (uint8_t)(rare ? 2 : 9);
        putword(p + 4, (uint32_t)position[0] + offset);
        putword(p + 8, (uint32_t)position[1] + offset);
        putword(p + 12, (uint32_t)height);
        putword(p + 24, 0x2000000);
        uint32_t choice = random(context);
        if (choice & 2) {
            p[27] = 2;
        }
        if (choice & 1) {
            p[3] = 13;
        }
        puthalf(p + 16, (int)(choice & 255) * (rare ? 1 : 3) + 256);
        puthalf(p + 18, rare ? -24 : 40);
        (void)random(context);
        puthalf(p + 20, rare ? 0 : 768);
        (void)random(context);
        puthalf(p + 22, rare ? 0 : -1024);
        break;
    }
    return 1;
}

int ki2_scenery_stone_trail(Ki2SceneryParticles *s, const int32_t position[3],
                            Ki2SceneryRandom random, void *context) {
    if (!s || !position || !random) {
        return 0;
    }
    /* Descriptor bytes are00 00 00 01 0c 0f 0e 00: one type14, life15,
     * acceleration12, zero random velocity multipliers. Calls still consume RNG. */
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        uint8_t *p = s->value[i];
        if (p[0]) {
            continue;
        }
        memset(p, 0, 28);
        p[0] = 14;
        p[1] = 15;
        p[3] = 9;
        p[27] = 2;
        for (unsigned j = 0; j < 3; ++j) {
            putword(p + 4 + j * 4, (uint32_t)position[j]);
        }
        puthalf(p + 18, 12);
        (void)random(context);
        (void)random(context);
        (void)random(context);
        break;
    }
    return 1;
}

int ki2_scenery_hanging_emit(Ki2SceneryParticles *s, const int32_t position[3], int horizontal,
                             Ki2SceneryRandom random, void *context) {
    if (!s || !position || !random) {
        return 0;
    }
    unsigned choice = random(context) & 1;
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        uint8_t *p = s->value[i];
        if (p[0]) {
            continue;
        }
        memset(p, 0, 28);
        p[0] = (uint8_t)(choice ? 10 : 11);
        p[1] = (uint8_t)(choice ? 160 : 220);
        p[3] = 206;
        p[27] = 2;
        for (unsigned j = 0; j < 3; ++j) {
            putword(p + 4 + j * 4, (uint32_t)position[j]);
        }
        uint32_t r = random(context);
        if (r & 2) {
            p[27] = (uint8_t)-2;
        }
        puthalf(p + 16, (int)(r & 255) * (choice ? 2 : 1) + 320);
        puthalf(p + 18, choice ? 32 : 16);
        puthalf(p + 20, ((int)(random(context) & 255) - 128) * 3 + horizontal);
        puthalf(p + 22, ((int)(random(context) & 255) - 128) * 3 - 256);
        break;
    }
    return 1;
}

int ki2_scenery_jungle_ground(Ki2SceneryParticles *s, uint8_t *counter, unsigned intensity,
                              int32_t camera_x, Ki2SceneryRandom random, void *context) {
    if (!s || !counter || intensity > 200 || !random) {
        return 0;
    }
    unsigned sum = *counter + intensity + 5;
    *counter = (uint8_t)sum;
    if (sum < 200) {
        return 1;
    }
    *counter = (uint8_t)(sum - 200);
    int32_t x = add(camera_x, ((int)(random(context) & 511) - 256) * 256);
    unsigned depth = (random(context) & 255) | (intensity < 3 ? 128 : 0), alternate = 0;
    if (depth >= 128) {
        depth = (depth - 56) * 2;
        if (x < -4096) {
            x = signed_word(0u - (uint32_t)x);
        }
        alternate = x >= 24576;
    }
    for (unsigned i = 0; i < KI2_SCENERY_PARTICLES; ++i) {
        uint8_t *p = s->value[i];
        if (p[0]) {
            continue;
        }
        memset(p, 0, 28);
        p[0] = (uint8_t)(alternate ? 13 : 12);
        p[1] = (uint8_t)(alternate ? 19 : 9);
        p[3] = (uint8_t)(alternate ? 0 : 10);
        putword(p + 4, (uint32_t)x);
        putword(p + 8, 0xf000 + (depth << 7));
        putword(p + 24, alternate ? 0x02020e00 : 0x02040f00);
        (void)random(context);
        (void)random(context);
        (void)random(context);
        break;
    }
    return 1;
}

int ki2_scenery_particle_step(uint8_t p[28], int32_t floor) {
    if (!p) {
        return 0;
    }
    unsigned type = p[0] & 127;
    if (type != 7 && type != 10 && type != 11 && type != 12 && type != 13 && type != 14 &&
        type != 15) {
        return 0;
    }
    if (type == 12 || type == 13) {
        if (!p[1]) {
            memset(p, 0, 28);
        } else {
            --p[1];
            p[24] = (uint8_t)(p[24] + p[26]);
        }
        return 1;
    }
    if (type == 15) {
        p[24] = (uint8_t)((p[5] + p[13]) & 12);
    } else {
        unsigned limit = type == 10   ? 64
                         : type == 11 ? 40
                                      : 255,
                 phase = p[24] + (type == 10 ? 2 : 1);
        if (phase >= limit) {
            phase -= limit;
        }
        p[24] = (uint8_t)phase;
    }
    unsigned life = p[1];
    p[1] = (uint8_t)(life - 1);
    if (!life) {
        memset(p, 0, 28);
        return 1;
    }
    int velocity = half(p + 16) - half(p + 18);
    if (type != 11 || velocity >= -288) {
        puthalf(p + 16, velocity);
    }
    int32_t height = add(integer(p + 12), velocity);
    putword(p + 12, (uint32_t)height);
    if (type < 8 && height < floor) {
        if (height < -262144) {
            memset(p, 0, 28);
            return 1;
        }
        putword(p + 12, (uint32_t)floor);
        puthalf(p + 20, half(p + 20) >> 1);
        puthalf(p + 22, half(p + 22) >> 1);
        velocity = (-half(p + 16)) >> 1;
        if (velocity < 385 && p[1] >= 12) {
            p[1] = 12;
        }
        puthalf(p + 16, velocity);
    }
    putword(p + 4, (uint32_t)add(integer(p + 4), half(p + 20)));
    putword(p + 8, (uint32_t)add(integer(p + 8), half(p + 22)));
    if (type >= 10 && type != 14) {
        int v = half(p + 20);
        if (v >= 64 || v < -64) {
            puthalf(p + 20, v - (v >> 5));
            v = half(p + 22);
            puthalf(p + 22, v - (v >> 5));
        }
    }
    return 1;
}

void ki2_scenery_particle_project(const uint8_t p[28], const KiLayeredCamera *camera,
                                  int32_t point[3]) {
    const float factor = 0.0000152000002344721f;
    float world[1][3] = {{(float)integer(p + 4) * factor, (float)integer(p + 12) * factor + 3.0f,
                          (float)integer(p + 8) * factor}};
    KiLayeredCamera c = *camera;
    c.value[11] -= 8 * 65536;
    ki_layered_project_count(&c, world, (int32_t (*)[3])point, 1);
}

static const uint8_t *source(const Ki2StageAsset *a, uint32_t address, size_t bytes) {
    if (!a || !a->data || address < a->address ||
        (uint64_t)address - a->address + bytes > a->bytes) {
        return NULL;
    }
    return a->data + (address - a->address);
}

static int sprite(uint16_t *pixels, const Ki2StageAsset *a, uint32_t group, unsigned index,
                  const uint16_t *palette, const KiHitEffectVisual *view) {
    const uint8_t *h = source(a, group, 8);
    if (!h || index >= ki_fx_le16(h + 2)) {
        return 0;
    }
    const uint8_t *entry = source(a, group + 8 + index * 4, 4);
    if (!entry) {
        return 0;
    }
    uint64_t address = (uint64_t)group + word(entry);
    if (address > UINT32_MAX) {
        return 0;
    }
    const uint8_t *raw = source(a, (uint32_t)address, 8);
    if (!raw) {
        return 0;
    }
    unsigned height = ki_fx_le16(raw + 6);
    uint64_t row = address + 8;
    if (height > 2048) {
        return 0;
    }
    for (unsigned i = 0; i < height; ++i) {
        if (row > UINT32_MAX) {
            return 0;
        }
        const uint8_t *r = source(a, (uint32_t)row, 1);
        if (!r || !*r || !source(a, (uint32_t)row, *r)) {
            return 0;
        }
        row += *r;
    }
    if (view->scale_x <= 0 || view->scale_y <= 0) {
        return 1;
    }
    if (view->scale_x > 65536 || view->scale_y > 65536) {
        return 0;
    }
    ki_hit_effect_draw_bounds_raw(pixels, view, raw, palette, 0, 312);
    return 1;
}

int ki2_scenery_particle_draw(uint16_t pixels[76800], const uint8_t p[28], const int32_t point[3],
                              const Ki2StageAsset *a, const Ki2SceneryParticleAsset *c,
                              unsigned flags) {
    if (!pixels || !p || !point || !a || !c || flags > 65535) {
        return 0;
    }
    unsigned type = p[0] & 127;
    if (type != 7 && type != 12 && type != 13 && type != 14 && type != 15) {
        return 0;
    }
    if (point[2] <= 0) {
        return 1;
    }
    const Ki2StageAsset *generic = &c->generic;
    int scale = point[2] >> 9;
    unsigned frame = 0, fade = 0;
    const Ki2StageAsset *art = generic;
    uint32_t group = generic->address;
    if (type == 12 || type == 13) {
        const uint8_t *root = source(a, 0x886181f0, 4);
        if (!root) {
            return 0;
        }
        group = word(root);
        art = a;
        unsigned found = 0;
        for (unsigned i = 0; i < 128; ++i) {
            const uint8_t *h = source(a, group, 8);
            if (!h) {
                return 0;
            }
            if (h[0] == p[25]) {
                found = 1;
                break;
            }
            uint32_t next = word(h + 4);
            if (!next || next > UINT32_MAX - group) {
                return 0;
            }
            group += next;
        }
        if (!found) {
            return 0;
        }
        frame = p[24] >> 2;
        scale *= 2;
        fade = 8; /* Source56bd=16 bytes, eight colors. */
    } else if (type == 15) {
        const uint8_t *h = source(a, 0x886181f4, 4);
        if (!h) {
            return 0;
        }
        group = word(h);
        frame = p[24] >> 2;
        scale *= 2;
        scale += scale >> 1;
        art = a;
    } else {
        const uint8_t *h = source(generic, group, 8);
        if (!h) {
            return 0;
        }
        group += word(h + 4);
        unsigned life = p[1];
        if (type == 14) {
            if (life > 15) {
                return 0;
            }
            scale *= 2;
            fade = life ^ 15;
        } else {
            if (flags) {
                scale *= 2;
            }
            if (life < 16) {
                fade = life ^ 15;
            }
            if (life < 8) {
                scale = (life * scale) >> 3;
            }
        }
    }
    unsigned color = p[3] & 127;
    if (color >= 19 || fade >= 32) {
        return 0;
    }
    uint16_t palette[128] = {0};
    for (unsigned i = 0; i < 32; ++i) {
        palette[i] = c->additive[color][32 + i - fade];
    }
    KiHitEffectVisual view = {signed_word((uint32_t)(point[0] >> 8) * 256),
                              signed_word((uint32_t)(point[1] >> 8) * 256),
                              scale >> 1,
                              scale >> 1,
                              (int8_t)p[27] < 0 ? -1 : 1,
                              1};
    return sprite(pixels, art, group, frame, palette, &view);
}

int ki2_scenery_stage_particle_draw(uint16_t *pixels, const uint8_t *p, const int32_t *point,
                                    const Ki2StageAsset *a, const uint16_t palette[128]) {
    if (!pixels || !p || !point || !a || !palette) {
        return 0;
    }
    unsigned type = p[0] & 127;
    if ((type != 10 && type != 11) || !(p[3] & 128)) {
        return 0;
    }
    if (point[2] <= 0) {
        return 1;
    }
    const uint8_t *root = source(a, 0x886181f0, 4);
    if (!root) {
        return 0;
    }
    uint32_t group = word(root);
    for (unsigned guard = 0; guard < 128; ++guard) {
        const uint8_t *h = source(a, group, 8);
        if (!h) {
            return 0;
        }
        if (h[0] == type) {
            int scale = (point[2] >> 9) >> 1;
            KiHitEffectVisual view = {signed_word((uint32_t)(point[0] >> 8) * 256),
                                      signed_word((uint32_t)(point[1] >> 8) * 256),
                                      scale,
                                      scale,
                                      (int8_t)p[27] < 0 ? -1 : 1,
                                      0};
            return sprite(pixels, a, group, (p[24] & 252) >> 2, palette, &view);
        }
        uint32_t next = word(h + 4);
        if (!next || next > UINT32_MAX - group) {
            return 0;
        }
        group += next;
    }
    return 0;
}
