#pragma once
#include "core/render/fighter_groups.h"
#include "planar_ready.h"
#include "runtime/layered_stage.h"

/* Use the same resident KILS
 * bundle as the renderer. Offsets are relative to its source-word area. */
typedef struct {
    unsigned background, blend, sky, objects, clouds, deck, ropes, geometry;
} KiLayeredReadyWork;

static inline const uint8_t *layer_clock_data(const KiLayeredAsset *a, unsigned table,
                                              size_t bytes) {
    if (!a->bundle || table > a->bytes || a->bytes - table < 4) {
        return NULL;
    }
    uint32_t offset = castle_word(a->bundle + table) - 0x88600000u;
    return offset <= a->bytes && bytes <= a->bytes - offset ? a->bundle + offset : NULL;
}

/* The unmirrored projected deck uses the same source columns on every
 * frame. Strip the colors and retain the two endpoint columns and edge
 * blend setup. Continue to use the full sprite walker for clipped tiles. */
enum { KI_DECK_SPANS = 1360 };

/* The two six-bit columns leave three bits for the sum of the
 * leading and trailing blend costs and a continuation bit. */
static const uint8_t deck_edge_cost[] = {0, 11, 13, 15, 24, 26, 28};

typedef struct {
    int16_t ox, oy;
    uint16_t width, height, start;
} KiDeckFrame;

typedef struct {
    KiDeckFrame frames[32];
    uint16_t spans[KI_DECK_SPANS];
    bool valid;
} KiDeckIndex;

static inline bool layer_deck_index(KiDeckIndex *deck, const KiLayeredAsset *a) {
    const uint8_t *group = layer_clock_data(a, 8, 8 + 32 * 4);
    if (!group || group[2] != 32) {
        return false;
    }
    unsigned size = castle_word(group + 4), cursor = 0;
    if (size < 136 || size > (size_t)(a->bundle + a->bytes - group)) {
        return false;
    }
    for (unsigned i = 0; i < 32; ++i) {
        unsigned offset = castle_word(group + 8 + i * 4);
        if (offset > size - 8) {
            return false;
        }
        const uint8_t *r = group + offset;
        KiDeckFrame *f = &deck->frames[i];
        *f = (KiDeckFrame){castle_word(r), castle_word(r + 2), castle_word(r + 4),
                           castle_word(r + 4) >> 16, cursor};
        offset += 8;
        for (unsigned row = 0; row < f->height; ++row) {
            if (offset >= size || group[offset] < 5 || group[offset] > size - offset) {
                return false;
            }
            unsigned end = offset + group[offset], x = 0;
            offset++;
            while (offset < end) {
                if (cursor >= KI_DECK_SPANS || end - offset < 4) {
                    return false;
                }
                unsigned flags = group[offset], n = group[offset + 2];
                x += group[offset + 1];
                offset += 3 + n;
                if (!n || x + n > 63 || offset > end) {
                    return false;
                }
                unsigned edges = castle_edge(flags >> 1 & 3, 8) + castle_edge(flags >> 4 & 3, 6);
                unsigned code = 0;
                while (code < sizeof deck_edge_cost && deck_edge_cost[code] != edges) {
                    ++code;
                }
                if (code == sizeof deck_edge_cost) {
                    return false;
                }
                deck->spans[cursor++] = x | ((x + n) << 6) | (code << 12) | ((offset < end) << 15);
                x += n;
            }
        }
    }
    return true;
}

static inline unsigned layer_deck_cycles(const KiDeckIndex *deck, unsigned frame,
                                         const int32_t p[3]) {
    const KiDeckFrame *f = &deck->frames[frame];
    int s = p[2] >> 9;
    if (s <= 0 || s > 8192 || s == 4096) {
        return 0;
    }
    int x = (p[0] >> 8) * 16 + 2048 - f->ox * s;
    int y = (p[1] >> 8) * 16 + 2048 + f->oy * s;
    int left = x >> 12, right = left + (f->width * s >> 12);
    if (y < 0) {
        return 42;
    }
    if (left >= 320) {
        return 103 - (s > 4096) + ((y >> 12) >= 240);
    }
    if (right <= 0) {
        return 109 + (left < 0) + ((y >> 12) >= 240) - (s > 4096);
    }
    int rows = f->height * s >> 12;
    if (left < 0 || right > 320 || (y >> 12) >= 240 || (y >> 12) < rows) {
        return 0;
    }
    unsigned phase = (y & 4095) ^ 4095, frac = x & 4095;
    const uint16_t *span = deck->spans + f->start;
    bool grow = s > 4096;
    unsigned total = grow ? 170 : 163;
    /* A row advanced by s emits zero, one or two lines. The original
     * loop charges eight for a skip and five less on the second copy.
     * floor(height*s/4096) lines never exhaust the indexed source rows. */
    while (rows > 0) {
        phase += s;
        int copies = phase >> 12;
        phase &= 4095;
        if (!copies) {
            total += 8;
            while (*span++ & 0x8000) {
            }
            continue;
        }
        unsigned cost = grow ? 20 : 22;
        unsigned more;
        do {
            unsigned word = *span++;
            unsigned left_col = word & 63, right_col = (word >> 6) & 63;
            unsigned n = right_col - left_col;
            unsigned pixels = ((frac + right_col * s) >> 12) - ((frac + left_col * s) >> 12);
            unsigned edges = deck_edge_cost[(word >> 12) & 7];
            more = word >> 15;
            cost += 2 * more;
            if (grow) {
                cost += 29 + 9 * n + 2 * pixels + edges;
            } else {
                cost += 19 + 7 * n + (pixels ? 6 + 6 * pixels + edges : 0);
            }
        } while (more);
        total += cost;
        if (copies == 2 && rows > 1) {
            total += cost - 5;
        }
        rows -= copies;
    }
    return total;
}

/* A read-only index of the mounted scenery. It owns no game or camera
 * state. Rebuild when remounting a bank, including at the same address.
 * Original RLE counts are required when an indexed sky replaces the runs. */
typedef struct KiLayerClockCache {
    const uint8_t *bundle;
    const uint16_t *sky;
    uint16_t objects[4][81];
    uint16_t blend[641];
    KiDeckIndex deck;
} KiLayerClockCache;

static inline bool ki_layer_clock_index(KiLayerClockCache *index, const KiLayeredAsset *a,
                                        const uint16_t *sky, unsigned frames) {
    if (!index || !a || !a->bundle || a->bytes < 64 ||
        (sky && (a->fields[9] <= 0 || frames != (unsigned)a->fields[9]))) {
        return false;
    }
    int stride = a->fields[0], h = a->fields[6];
    int step = h < 0 ? -stride : stride;
    int rows = h < 0 ? -h : h;
    if (stride < 640 || stride > 1280 || stride % 4 || !rows || rows > 60) {
        return false;
    }
    int64_t start = (int64_t)castle_word(a->bundle + 4) - 0x88600000 + a->fields[4] * stride;
    int64_t end = start + (rows - 1) * step;
    if (start < 0 || end < 0 || (uint64_t)start + stride > a->bytes ||
        (uint64_t)end + stride > a->bytes) {
        return false;
    }
    index->blend[0] = 0;
    for (int col = 0; col < stride / 2; ++col) {
        int row = 0;
        for (; row < rows; ++row) {
            const uint8_t *p = a->bundle + (start + col * 2 + row * step);
            if (p[0] || p[1]) {
                break;
            }
        }
        /* Remove the common 5*rows base so the full prefix fits 16 bits. */
        index->blend[col + 1] = index->blend[col] + row + (row == rows ? 7 : 15);
    }
    for (unsigned variant = 0; variant < 4; ++variant) {
        const uint8_t *p = layer_clock_data(a, 48 + variant * 4, 8 + 51 * 640);
        if (!p) {
            return false;
        }
        uint16_t *prefix = index->objects[variant];
        prefix[0] = 0;
        for (unsigned col = 0; col < 80; ++col) {
            unsigned count = 0;
            for (unsigned row = 0; row < 51; ++row) {
                const uint8_t *q = p + 8 + row * 640 + col * 8;
                count += !!(castle_word(q) | castle_word(q + 4));
            }
            prefix[col + 1] = prefix[col] + count;
        }
    }
    index->deck.valid = layer_deck_index(&index->deck, a);
    index->bundle = a->bundle;
    index->sky = sky;
    return true;
}

/* C7A8 scans toward the interior from each edge column until the first
 * opaque pixel. The subsequent blend loop has a different empty path. */
static inline bool layer_clock_blend(const KiLayerClockCache *cache, const KiLayeredAsset *a, int x,
                                     unsigned *cost) {
    int stride = a->fields[0], h = a->fields[6];
    if (a->bytes < 8 || stride < 640 || !h) {
        return false;
    }
    int step = h < 0 ? -stride : stride;
    int rows = h < 0 ? -h : h;
    int64_t start = (int64_t)castle_word(a->bundle + 4) - 0x88600000 +
                    (stride / 4 - (int64_t)x) * 2 + a->fields[4] * stride;
    int64_t end = start + (rows - 1) * step;
    if (start < 0 || end < 0 || (uint64_t)start + 640 > a->bytes ||
        (uint64_t)end + 640 > a->bytes) {
        return false;
    }
    unsigned cycles = 24 + 2 * (h < 0);
    int first = stride / 4 - x;
    if (cache && first >= 0 && first <= stride / 2 - 320) {
        *cost = cycles + 320 * 5 * rows + cache->blend[first + 320] - cache->blend[first];
        return true;
    }
    for (int col = 0; col < 320; ++col) {
        int row = 0;
        for (; row < rows; ++row) {
            const uint8_t *p = a->bundle + (start + col * 2 + row * step);
            if (p[0] || p[1]) {
                break;
            }
        }
        cycles += row == rows ? 6 * rows + 7 : 5 * rows + row + 15;
    }
    *cost = cycles;
    return true;
}

/* C92C consumes a three-byte run only on color changes. The inner loop
 * runs once per pixel plus a final trip for each scanline. */
static inline bool layer_clock_sky(const KiLayerClockCache *cache, const KiLayeredAsset *a,
                                   const KiLayeredView *v, unsigned *cost) {
    unsigned height = a->fields[8];
    if ((height != 80 && height != 60) || v->sky_frame < 0 || v->sky_frame >= a->fields[9]) {
        return false;
    }
    unsigned runs = 0;
    if (cache && cache->sky) {
        runs = cache->sky[v->sky_frame];
        if (runs < height * 320 / 256 || runs > height * 320) {
            return false;
        }
    } else {
        const uint8_t *p = layer_clock_data(a, 64 + v->sky_frame * 4, 4);
        if (!p || castle_word(p) != (height << 16 | 320)) {
            return false;
        }
        p += 4;
        for (unsigned emitted = 0; emitted < height * 320;) {
            if (a->bundle + a->bytes - p < 3) {
                return false;
            }
            emitted += p[0] + 1;
            p += 3;
            ++runs;
        }
    }
    *cost = (a->fields[13] ? 8120 : 48) + 5 * 321 * height + 7 * runs + 7 * !v->sky_phase +
            (!v->sky_phase && !v->sky_frame);
    return true;
}

/* 16648 selects the alignment variant before advancing X. After
 * clipping, 167EC skips ten instructions for an empty group of four. */
static inline bool layer_clock_objects(const KiLayerClockCache *cache, const KiLayeredAsset *a,
                                       const KiLayeredObject *objects, unsigned *cost) {
    unsigned cycles = 418;
    for (unsigned i = 0; i < 4; ++i) {
        const KiLayeredObject *o = &objects[i];
        if (o->width != 320 || o->height != 51 || o->y < 0 || o->y > 188 || o->x < -120 ||
            o->x >= 440 || o->velocity < -1 || o->velocity > 1) {
            return false;
        }
        const uint8_t *p = layer_clock_data(a, 48 + 4 * (o->x & 3), 8 + 51 * 640);
        if (!p) {
            return false;
        }
        int x = (o->x - 160) & ~3;
        unsigned first = x < 0 ? (unsigned)-x / 4 : 0;
        unsigned last = x > 0 ? (320 - x) / 4 : 80;
        cycles +=
            6 * (x < 0) + 2 * (x > 0) + (o->x + o->velocity < -120 || o->x + o->velocity >= 440);
        if (cache) {
            const uint16_t *prefix = cache->objects[o->x & 3];
            cycles += 51 * (5 + 7 * (last - first)) + 10 * (prefix[last] - prefix[first]);
            continue;
        }
        p += 8;
        for (unsigned row = 0; row < 51; ++row, p += 640) {
            cycles += 5 + 7 * (last - first);
            for (unsigned col = first; col < last; ++col) {
                const uint8_t *q = p + col * 8;
                cycles += 10 * !!(castle_word(q) | castle_word(q + 4));
            }
        }
    }
    *cost = cycles;
    return true;
}

static inline unsigned layer_clock_sprite(KiCastleDisplay *d, const KiLayeredAsset *a,
                                          const uint8_t *group, unsigned frame, int32_t x,
                                          int32_t y, int scale, bool mirror, bool glow) {
    if (!group || scale <= 0 || scale > 8192 || group < a->bundle ||
        a->bundle + a->bytes - group < 8 ||
        castle_word(group + 4) > (size_t)(a->bundle + a->bytes - group)) {
        d->failed = true;
        return 0;
    }
    KiCastleSprite sprite = {.sx = x, .sy = y, .scale = scale, .stretch = 4096, .mirror = mirror};
    return castle_display_call(d, 2, KI_CASTLE_BODY, sprite, 4096, group, castle_word(group + 4),
                               frame + 1, glow);
}

static inline bool layer_indexed_work(const KiLayerClockCache *cache, KiLayeredReadyWork *out,
                                      const KiGame *g, const KiLayeredAsset *a,
                                      const int previous[4]) {
    bool canyon = g->simulation.stage == KI1_STAGE_CANYON;
    const KiLayeredScene *scene = &g->layered_scene;
    if ((!canyon && g->simulation.stage != KI1_STAGE_COLISEUM) || !a || !a->bundle ||
        !scene->initialized || a->fields[15] != !canyon || a->fields[11] != (canyon ? 1 : 2) ||
        a->fields[3] != (canyon ? 143 : 163)) {
        return false;
    }
    KiCastleDisplay d = {0};
    KiLayeredReadyWork w = {0};
    if ((cache && cache->bundle != a->bundle) ||
        !layer_clock_blend(cache, a, scene->view.origin_x, &w.blend) ||
        !layer_clock_sky(cache, a, &scene->view, &w.sky) ||
        !layer_clock_objects(cache, a, scene->draw_objects, &w.objects)) {
        return false;
    }
    w.deck = 4032;
    w.clouds = canyon ? 11 : 479;
    if (!canyon) {
        for (unsigned i = 0; i < 6; i++) {
            const KiLayeredCloud *c = &scene->draw_clouds[i];
            if (c->countdown) {
                continue;
            }
            int x = c->x - c->velocity;
            w.clouds += 94 + (x < 0) + (c->phase == 47);
            if (x < 0) {
                x += 1280;
            }
            if (x < 0 || x >= 1280 || c->phase < 0 || c->phase >= 48) {
                return false;
            }
            for (unsigned pass = 0; pass < 2; pass++) {
                w.clouds +=
                    layer_clock_sprite(&d, a, layer_clock_data(a, 20 + 4 * pass, 8), c->phase / 2,
                                       (x >> 2) * 65536, c->y * 65536, c->scale, false, pass);
            }
        }
    } else {
        const KiCanyonGeometry *geo = &g->canyon_scene.geometry;
        if (geo->frame_bias != -10 || g->canyon_scene.range != 0) {
            return false;
        }
        /* 196D4 advances four orbits. C470 takes a different path in
         * each quadrant for both the orbit and vertical oscillation. */
        static const int quadrant[] = {0, 4, 0, -1};
        /* D390 still projects all sixteen slots, including the unused tail. */
        int setup = 3516;
        KiLayeredProjection camera =
            ki_layered_prepare_projection(&g->simulation.stage_camera.camera);
        for (unsigned i = 0; i < 16; i++) {
            if (geo->projected[i][2]) {
                continue;
            }
            const float *v = geo->world[i];
            float dx = v[0] - camera.x, dy = v[1] - camera.y, dz = v[2] - camera.z;
            float depth = (dx * camera.sx + dz * camera.cx) * camera.cy - dy * camera.sy;
            if (depth < 0.05f) {
                setup -= 27;
            } else {
                float vx = dx * camera.cx - dz * camera.sx;
                float px = vx * ((camera.focal / depth) * 65536.0f) * camera.scale + camera.ox;
                setup -= fabsf(px) >= 144500000.0f ? 15 : 11;
            }
        }
        for (unsigned i = 0; i < 4; i++) {
            const int32_t *q = geo->actor[i].value, *p = geo->projected[2 * i];
            if (q[KI_CG_POINT] != (int)i * 2 || q[KI_CG_SCALE_SHIFT] < 0 ||
                q[KI_CG_SCALE_SHIFT] >= 32) {
                return false;
            }
            int orbit = q[KI_CG_ORBIT], bob = q[KI_CG_BOB], count = q[KI_CG_COUNTDOWN];
            if ((unsigned)orbit >= 256 || (unsigned)bob >= 256 || q[KI_CG_ORBIT_STEP] != 1) {
                return false;
            }
            setup += quadrant[orbit >> 6] + quadrant[bob >> 6] +
                     (orbit * 40 / 255 - geo->frame_bias > 40);
            bool launch = q[KI_CG_FLIGHT] && count == 150;
            if (launch || !q[KI_CG_FLIGHT]) {
                if (!launch && count == q[KI_CG_DELAY]) {
                    setup += 3;
                } else {
                    int timer = launch ? previous[i] - 1 : count;
                    bool neg_x = q[KI_CG_X] < 0, neg_z = q[KI_CG_Z] < 0;
                    int low = neg_x ? (neg_z ? 128 : 192) : (neg_z ? 64 : 0);
                    if (timer >= 51) {
                        setup -= 1;
                    } else {
                        setup += 12 + 4 * (timer >= -25) + 2 * (timer >= 25);
                        if (timer >= 25 && !q[KI_CG_FRAME]) {
                            setup -= 15;
                        } else {
                            setup -= (neg_x && neg_z) + 2 * (orbit < low);
                        }
                        if (launch) {
                            setup +=
                                118 + quadrant[orbit >> 6] + quadrant[((orbit + 1) & 255) >> 6];
                        }
                    }
                }
            } else if (count <= 0 || !q[KI_CG_FRAME] || q[KI_CG_FLAP]) {
                return false;
            }
            w.geometry +=
                layer_clock_sprite(&d, a, layer_clock_data(a, 36, 8), q[KI_CG_FRAME] >> 1, p[0],
                                   p[1], (p[2] >> 8) >> q[KI_CG_SCALE_SHIFT], false, false);
        }
        w.geometry += setup;
    }
    const uint8_t *groups[3];
    groups[0] = layer_clock_data(a, 8, 8);
    if (!groups[0]) {
        return false;
    }
    for (unsigned i = 1; i < 3; i++) {
        const uint8_t *p = groups[i - 1];
        unsigned size = castle_word(p + 4);
        if (size < 8 || size > (size_t)(a->bundle + a->bytes - p) - 8) {
            return false;
        }
        groups[i] = p + size;
    }
    for (unsigned i = 0; i < 44; i++) {
        const int32_t *p = g->simulation.stage_points[i + 1];
        int col = (p[0] >> 16) - 16;
        unsigned frame = 0, group = i < 2 ? 2 : i < 4 ? 1 : 0;
        if (!group) {
            w.deck += col < 0 || col > 287;
            frame = ((col < 0 ? 0 : col > 287 ? 287 : col) / 10) ^ 31;
        }
        unsigned cycles = 0;
        if (!group && cache && cache->deck.valid) {
            cycles = layer_deck_cycles(&cache->deck, frame, p);
        }
        if (!cycles) {
            cycles = layer_clock_sprite(&d, a, groups[group], frame, p[0], p[1], p[2] >> 9,
                                        i == 1 || i == 3, false);
        }
        if (i < 2) {
            w.ropes += cycles;
        } else {
            w.deck += cycles;
        }
    }
    if (d.failed) {
        return false;
    }
    /* 12DC through 12E4. */
    unsigned panorama = 19 + 484 * a->fields[3];
    w.background = 44 + w.sky + w.blend + (canyon ? 11 : 4428) + panorama + w.clouds + w.objects +
                   (canyon ? w.geometry : 8);
    *out = w;
    return true;
}

static inline bool layer_ready_work(KiLayeredReadyWork *out, const KiGame *g,
                                    const KiLayeredAsset *a, const int previous[4]) {
    return layer_indexed_work(NULL, out, g, a, previous);
}

static inline bool ki_layered_ready_trial(KiArcadeAi *ai, KiGame *game, const KiTickInput *input,
                                          const KiCastleBanks *banks, const KiLayeredAsset *asset,
                                          const KiArcadeAiFrame *phase, KiPlanarReady *plan,
                                          KiCpuAiFrameWindow *next, KiSoundSink sound,
                                          void *context) {
    if (!game || !asset) {
        return false;
    }
    int previous[4];
    for (unsigned i = 0; i < 4; i++) {
        previous[i] = game->canyon_scene.geometry.actor[i].value[KI_CG_COUNTDOWN];
    }
    unsigned last_round = game->combat.round_ticks, last_clock = game->match_clock;
    if (!ready_step(ai, game, input, banks, phase, plan, next, true, sound, context)) {
        return false;
    }
    for (unsigned i = 2; i < 32; i++) {
        if (game->effects.actors[i].type) {
            return false;
        }
    }
    KiLayeredReadyWork w;
    if (!layer_indexed_work(banks->layers, &w, game, asset, previous)) {
        return false;
    }
    bool canyon = game->simulation.stage == KI1_STAGE_CANYON;
    KiClockWork work = {0};
    KiCastleDisplay d = {.banks = banks, .work = &work};
    const KiFighter *pair = game->simulation.fighters;
    unsigned fighters = 6005 + (pair[0].projection_scale < pair[1].projection_scale);
    for (unsigned i = 0; i < 2; i++) {
        const KiFighter *f = &pair[i];
        KiFighterVisual v = ki_game_visual(game, i);
        if (f->character >= KI_FIGHTER_ASSET_CHARACTERS || v.group >= 200 || v.glow ||
            f->projection_scale < 512 || f->projection_scale > 4096 || f->shadow_height_q8 < 0 ||
            f->shadow_height_q8 >= 8192) {
            return false;
        }
        const KiFighterGroup *b = ki_fighter_body_group(f->character, v.group);
        KiClockSpriteFrame raw = castle_fighter_frame(&d, b, false, v.frame);
        KiCastleSprite o = {.x = f->x_q8,
                            .sx = f->screen_x_q16,
                            .sy = f->screen_y_q16,
                            .scale = f->projection_scale,
                            .stretch = 4096,
                            .mirror = f->facing < 0};
        fighters -= 2 * (v.frame == 1) + (v.frame == b->frames);
        fighters += castle_frame_cost(&d, i, KI_CASTLE_BODY, o, 4096, raw, false);
        /* 01920, low altitude. The projected shadow uses the general span path. */
        o.sy += (int64_t)f->shadow_height_q8 * ((196 * o.scale) >> 8) >> 4;
        fighters += castle_frame_cost(&d, 2, KI_CASTLE_SHADE, o, 4096, raw, false);
    }
    castle_hud_pass(&d, game, input->tick, last_round, 0, last_clock);
    if (d.failed || work.hud > 1695456) {
        return false;
    }
    unsigned world =
        2 * (!input->tick) + (canyon ? 19404 - 1264 * (pair[0].shadow_height_q8 > 0) -
                                           (pair[0].screen_y_q16 == pair[1].screen_y_q16)
                                     : 11976);
    uint64_t actors = phase->frame + plan->draws.actor_cycles;
    uint64_t display_end = actors + world + w.background + w.deck + 2 + w.ropes + fighters;
    /* Layered layouts omit the Castle post-display pass. */
    uint64_t gate = display_end + work.hud + 25 + (canyon ? 14573 : 13968) - 14526;
    plan->work_delay = 64;
    return ready_window(next, phase, input->tick, actors, display_end, gate, plan->work_delay);
}
