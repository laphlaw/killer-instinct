/* Reactor20/Canyon5 use shared pixels and canonical lifecycle.
 * CPU conversion is the host oracle; N64 can supply stage_decode_rsp_to_rgba. */
#include "coliseum_adapter.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include "core/effects/hit_effects_render.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include "platform/n64/src/arenas/arena_catalog.h"
#include "platform/n64/src/arenas/canyon/canyon_layers.h"
#include <assert.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/render/display/pitched_copy.h"
#endif
#include "platform/n64/src/arenas/canyon/canyon_direct.h"
#include "platform/n64/src/arenas/canyon/canyon_sky.h"
#include "core/effects/hit_effects.h"
#include "core/render/fighters.h"
#include "platform/n64/src/render/display/surface_format.h"
bool ki_n64_bgr_danger_to_rgba(const uint16_t *, uint16_t *, unsigned);
int ki_n64_layered_actors(uint16_t *, const KiGame *, unsigned, void *);
int ki_n64_layered_draw_front(uint16_t *, const KiLayeredAsset *, const int32_t[44][3], uint16_t *,
                              size_t);

enum {
    COLISEUM_HORIZON_ROWS = 60,
    COLISEUM_HORIZON_WIDTH = 640,
    COLISEUM_HORIZON_STRIDE = COLISEUM_HORIZON_WIDTH * 2
};

static struct {
    const uint8_t *bundle, *rows;

    struct {
        uint16_t span, edge;
    } offsets[COLISEUM_HORIZON_ROWS + 1];

    struct {
        uint16_t first, end;
    } spans[512];

    struct {
        uint16_t x, color;
    } edges[COLISEUM_HORIZON_WIDTH];
} coliseum_horizon;

static void prepare_coliseum_horizon(const KiLayeredAsset *asset) {
    coliseum_horizon.rows = NULL;
    const int16_t fields[] = {1280, 10, 0, 163, 233, 222, -60};
    if (memcmp(asset->fields, fields, sizeof fields)) {
        return;
    }
    const uint8_t *address = asset->bundle + 4;
    const unsigned offset =
        (address[0] | address[1] << 8 | address[2] << 16 | (uint32_t)address[3] << 24) -
        0x88600000u;
    if (offset > asset->bytes || 234 * COLISEUM_HORIZON_STRIDE > asset->bytes - offset) {
        return;
    }
    const uint8_t *first_row = asset->bundle + offset + 233 * COLISEUM_HORIZON_STRIDE;
    /* The first nonzero source pixel blends with the sky. Above it, the
     * original painter copies every pixel, including black. */
    bool seen[COLISEUM_HORIZON_WIDTH] = {false};
    unsigned spans = 0, edges = 0;
    for (unsigned row = 0; row < COLISEUM_HORIZON_ROWS; ++row) {
        coliseum_horizon.offsets[row].span = spans;
        coliseum_horizon.offsets[row].edge = edges;
        const uint8_t *raw = first_row - row * COLISEUM_HORIZON_STRIDE;
        for (unsigned x = 0; x < COLISEUM_HORIZON_WIDTH;) {
            if (seen[x]) {
                unsigned first = x++;
                while (x < COLISEUM_HORIZON_WIDTH && seen[x]) {
                    ++x;
                }
                if (spans == sizeof coliseum_horizon.spans / sizeof *coliseum_horizon.spans) {
                    return;
                }
                coliseum_horizon.spans[spans].first = first;
                coliseum_horizon.spans[spans++].end = x;
            } else {
                const unsigned color = ki_fx_le16(raw + x * 2);
                if (color) {
                    seen[x] = true;
                    coliseum_horizon.edges[edges].x = x;
                    coliseum_horizon.edges[edges++].color = color & 0x7bde;
                }
                ++x;
            }
        }
    }
    coliseum_horizon.offsets[COLISEUM_HORIZON_ROWS].span = spans;
    coliseum_horizon.offsets[COLISEUM_HORIZON_ROWS].edge = edges;
    coliseum_horizon.bundle = asset->bundle;
    coliseum_horizon.rows = first_row;
}

static void copy_coliseum_horizon_words(uint16_t *out, const uint8_t *raw, unsigned count) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    const uint64_t byte_mask = UINT64_C(0x00ff00ff00ff00ff);
    while (count >= 4) {
        uint64_t words;
        memcpy(&words, raw, sizeof words);
        words = ((words & byte_mask) << 8) | ((words >> 8) & byte_mask);
        memcpy(out, &words, sizeof words);
        out += 4;
        raw += 8;
        count -= 4;
    }
#endif
    for (unsigned x = 0; x < count; ++x) {
        out[x] = ki_fx_le16(raw + x * 2);
    }
}

static bool draw_coliseum_horizon(uint16_t *pixels, const KiLayeredAsset *asset,
                                  const KiLayeredView *view) {
    const int shift = COLISEUM_HORIZON_WIDTH / 2 - view->origin_x;
    const int bottom = 222 + (view->shake >> 1);
    if (!coliseum_horizon.rows || coliseum_horizon.bundle != asset->bundle ||
        (unsigned)shift > COLISEUM_HORIZON_WIDTH - 320 || bottom >= 240 ||
        bottom < COLISEUM_HORIZON_ROWS - 1) {
        return false;
    }
    for (unsigned row = 0; row < COLISEUM_HORIZON_ROWS; ++row) {
        uint16_t *out = pixels + (bottom - row) * 320;
        const uint8_t *raw = coliseum_horizon.rows - row * COLISEUM_HORIZON_STRIDE;
        for (unsigned i = coliseum_horizon.offsets[row].span;
             i < coliseum_horizon.offsets[row + 1].span; ++i) {
            const int start = coliseum_horizon.spans[i].first;
            const int end = coliseum_horizon.spans[i].end;
            const int first = start > shift ? start : shift;
            const int last = end < shift + 320 ? end : shift + 320;
            if (first < last) {
                copy_coliseum_horizon_words(out + (first - shift), raw + first * 2, last - first);
            }
        }
        for (unsigned i = coliseum_horizon.offsets[row].edge;
             i < coliseum_horizon.offsets[row + 1].edge; ++i) {
            const int x = coliseum_horizon.edges[i].x - shift;
            if ((unsigned)x < 320) {
                out[x] = ((out[x] & 0x7bde) + coliseum_horizon.edges[i].color) >> 1;
            }
        }
    }
    return true;
}

int ki_coliseum_bind(KiColiseumAdapter *a, const uint8_t *bank, size_t bytes, uint16_t *bgr,
                     uint16_t *scratch, KiColiseumConvert convert) {
    assert(a && bank && bgr && scratch && convert);
    if (!ki_layered_asset_open(&a->asset, &a->initial, bank, bytes) ||
        (a->initial.original_stage != KI1_STAGE_COLISEUM &&
         a->initial.original_stage != KI1_STAGE_CANYON)) {
        return 0;
    }
    prepare_coliseum_horizon(&a->asset);
    a->bgr = bgr;
    a->scratch = scratch;
    a->convert = convert;
    a->inverse = NULL;
    return 1;
}

/* A macro, so that assertion text holds only its name. */
#define IS_LAYERED(stage) ((stage) == KI1_STAGE_COLISEUM || (stage) == KI1_STAGE_CANYON)

void ki_coliseum_reset_stage_fx(KiColiseumAdapter *a, KiGame *g, unsigned arena, unsigned p1,
                                unsigned p2, unsigned cpu, const uint8_t *effect_bank,
                                size_t effect_bytes) {
    assert(a && g && a->scratch && (IS_LAYERED(arena) || ki_arena_spec(arena)));
    if (arena == KI1_STAGE_CANYON || arena == KI1_STAGE_COLISEUM) {
        assert(a->initial.original_stage == arena);
    }
    if (arena == KI1_STAGE_CANYON) {
        assert(effect_bank && effect_bytes >= KI_FX_BYTES);
    }
    /* Same inactive owners as Mac, borrowed scratch only during reset.
     * Caller has completed rendering/RSP work and scratch is disjoint from Game. */
#define OWNERS(X)                                                                                  \
    X(layered_scene);                                                                              \
    X(canyon_scene);                                                                               \
    X(simulation.projected_motion);                                                                \
    X(projected_scene);                                                                            \
    X(projected_scene8);                                                                           \
    X(projected_scene7);                                                                           \
    X(projected_scene6);                                                                           \
    X(projected_flash);

    enum {
        SAVED_BYTES = sizeof(KiLayeredScene) + sizeof(KiCanyonScene) + sizeof(KiProjectedMotion) +
                      sizeof(KiProjectedScene9) + sizeof(KiProjectedScene8) +
                      sizeof(KiProjectedScene7) + sizeof(KiProjectedScene6) +
                      sizeof(KiProjectedFlash)
    };

    _Static_assert(SAVED_BYTES <= KI_LAYERED_FRAME_PIXELS * sizeof(uint16_t),
                   "Reset workspace capacity");
    unsigned char *saved = (unsigned char *)a->scratch;
    size_t offset = 0;
#define SAVE(member)                                                                               \
    do {                                                                                           \
        memcpy(saved + offset, &g->member, sizeof(g->member));                                     \
        offset += sizeof(g->member);                                                               \
    } while (0)
    OWNERS(SAVE)
    assert(offset == SAVED_BYTES);
    bool ok = arena == KI1_STAGE_CANYON     ? ki_game_reset_canyon_players(g, p1, p2, cpu)
              : arena == KI1_STAGE_COLISEUM ? ki_game_reset_coliseum_players(g, p1, p2, cpu)
                                            : ki_game_reset_players(g, p1, p2, cpu);
    assert(ok);
    (void)ok;
    if (arena != KI1_STAGE_COLISEUM && arena != KI1_STAGE_CANYON) {
        g->simulation.stage = arena;
    }
    offset = 0;
#define RESTORE(member)                                                                            \
    do {                                                                                           \
        memcpy(&g->member, saved + offset, sizeof(g->member));                                     \
        offset += sizeof(g->member);                                                               \
    } while (0)
    OWNERS(RESTORE)
#undef RESTORE
#undef SAVE
#undef OWNERS
    if (arena != KI1_STAGE_COLISEUM && arena != KI1_STAGE_CANYON) {
        return;
    }
    if (arena == KI1_STAGE_CANYON) {
        ok = ki_game_canyon_scene_init(g, effect_bank, KI_FX_BYTES);
        assert(ok);
        (void)ok;
    }
    if (!g->layered_scene.initialized) {
        ki_layered_scene_boot(&g->layered_scene, a->initial.objects, a->initial.clouds,
                              a->asset.fields[9], a->asset.fields[10]);
    }
    if (g->layered_scene.sky_count != (unsigned)a->asset.fields[9] ||
        g->layered_scene.sky_cadence != (unsigned)a->asset.fields[10]) {
        /* Existing explicitly provisional mode-switch guard, not a new policy. */
        g->layered_scene.sky_count = a->asset.fields[9];
        g->layered_scene.sky_cadence = a->asset.fields[10];
        g->layered_scene.view.sky_frame %= g->layered_scene.sky_count;
        g->layered_scene.view.sky_phase %= g->layered_scene.sky_cadence;
    }
    g->layered_scene.view.origin_x = g->simulation.stage_points[0][0] >> 16;
    g->layered_scene.view.shake = g->simulation.stage_shake;
}

static void draw_sky(KiColiseumAdapter *a, const KiLayeredView *view) {
    if (ki_n64_canyon_sky_draw(a->bgr, &a->asset, view)) {
        return;
    }
    if (ki_n64_coliseum_sky_bgr(a->bgr, &a->asset, view)) {
        return;
    }
    ki_layered_sky(a->bgr, &a->asset, view);
}

static unsigned canyon_layers_for(const KiGame *g) {
    if (g->simulation.stage == KI1_STAGE_CANYON) {
        return ki_n64_canyon_layers;
    }
    return ki_n64_coliseum_layers;
    (void)g;
    return KI_CANYON_ALL_LAYERS;
}

static void back_bgr(KiColiseumAdapter *a, const KiGame *g) {
    const KiLayeredScene *z = &g->layered_scene;
    assert(IS_LAYERED(g->simulation.stage) && a->initial.original_stage == g->simulation.stage &&
           z->initialized);
    const unsigned layers = canyon_layers_for(g);
#ifdef N64
    /* SDK MI repeat mode preserves CPU cache coherency for this borrowed plane. */
    KI_SP_VOID(g->simulation.stage, KI_SP_CLEAR,
               sys_hw_memset(a->bgr, 0, KI_LAYERED_FRAME_PIXELS * 2));
#else
    memset(a->bgr, 0, KI_LAYERED_FRAME_PIXELS * 2);
#endif
    if (ki_canyon_layer_enabled(layers, KI_CANYON_SKY)) {
        KI_SP_VOID(g->simulation.stage, KI_SP_SKY, draw_sky(a, &z->view));
        KI_SP_VOID(g->simulation.stage, KI_SP_EDGE, ki_layered_edge(a->bgr, &a->asset, &z->view));
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_HORIZON)) {
        bool drawn = false;
        if (g->simulation.stage == KI1_STAGE_COLISEUM) {
            drawn =
                KI_SP_VALUE(20, KI_SP_BLEND, draw_coliseum_horizon(a->bgr, &a->asset, &z->view));
        }
        if (!drawn) {
            KI_SP_VOID(g->simulation.stage, KI_SP_BLEND,
                       ki_layered_blend(a->bgr, &a->asset, &z->view));
        }
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_PANORAMA)) {
        KI_SP_VOID(g->simulation.stage, KI_SP_PANORAMA,
                   ki_layered_panorama(a->bgr, &a->asset, &z->view));
    }
    int ok = 1;
    if (g->simulation.stage == KI1_STAGE_CANYON ||
        ki_canyon_layer_enabled(layers, KI_COLISEUM_PLASMA)) {
        ok = KI_SP_VALUE(g->simulation.stage, KI_SP_CLOUDS,
                         ki_layered_clouds_scratch(a->bgr, &a->asset, z->draw_clouds, 6, a->scratch,
                                                   KI_LAYERED_FRAME_PIXELS));
        assert(ok);
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_SCENERY)) {
        KI_SP_VOID(g->simulation.stage, KI_SP_OBJECTS,
                   ki_layered_objects(a->bgr, &a->asset, z->draw_objects, 4, z->view.shake >> 1));
    }
    if (g->simulation.stage == KI1_STAGE_CANYON &&
        ki_canyon_layer_enabled(layers, KI_CANYON_BIRDS)) {
        assert(g->canyon_scene.initialized);
        ok = KI_SP_VALUE(g->simulation.stage, KI_SP_GEOMETRY,
                         ki_layered_canyon_geometry_scratch(a->bgr, &a->asset,
                                                            &g->canyon_scene.geometry, a->scratch,
                                                            KI_LAYERED_FRAME_PIXELS));
        assert(ok);
        (void)ok;
    }
    if (layers & KI_CANYON_BACK_LAYERS) {
        if (g->simulation.stage == KI1_STAGE_CANYON || layers != KI_CANYON_ALL_LAYERS) {
            ok = KI_SP_VALUE(g->simulation.stage, KI_SP_BACK_FOREGROUND,
                             ki_n64_canyon_draw_back(a->bgr, &a->asset,
                                                     g->simulation.stage_points + 1, a->scratch,
                                                     KI_LAYERED_FRAME_PIXELS, layers));
        } else {
            ok = KI_SP_VALUE(g->simulation.stage, KI_SP_BACK_FOREGROUND,
                             ki_layered_foreground_scratch(a->bgr, &a->asset,
                                                           g->simulation.stage_points + 1, 0,
                                                           a->scratch, KI_LAYERED_FRAME_PIXELS));
        }
        assert(ok);
    }
    /* Canvas remains the original15-bit BGR until the caller converts it. */
}

void ki_coliseum_back(KiColiseumAdapter *a, uint16_t *rgba, const KiGame *g) {
    back_bgr(a, g);
    KI_SP_VOID(g->simulation.stage, KI_SP_TO_RGBA, a->convert(a->bgr, rgba));
}

void ki_coliseum_front(KiColiseumAdapter *a, uint16_t *rgba, const KiGame *g) {
    assert(IS_LAYERED(g->simulation.stage) && a->initial.original_stage == g->simulation.stage &&
           g->layered_scene.initialized);
    if (!ki_canyon_layer_enabled(canyon_layers_for(g), KI_CANYON_FRONT_ROPES)) {
        return;
    }
    if (a->inverse) {
        KI_SP_VOID(g->simulation.stage, KI_SP_TO_BGR, a->inverse(rgba, a->bgr));
    } else {
        for (unsigned i = 0; i < KI_LAYERED_FRAME_PIXELS; ++i) {
            a->bgr[i] = ki_fx_bgr(rgba[i]);
        }
    }
    int ok =
        KI_SP_VALUE(g->simulation.stage, KI_SP_FRONT_FOREGROUND,
                    ki_layered_foreground_scratch(a->bgr, &a->asset, g->simulation.stage_points + 1,
                                                  1, a->scratch, KI_LAYERED_FRAME_PIXELS));
    assert(ok);
    (void)ok;
    KI_SP_VOID(g->simulation.stage, KI_SP_TO_RGBA, a->convert(a->bgr, rgba));
}

static bool draw_canyon_danger_rgba(KiColiseumAdapter *adapter, uint16_t *rgba,
                                    const KiGame *game) {
    const KiFinishingState *finishing = &game->combat.finishing;
    if (finishing->tint || finishing->tint_target || finishing->flash_draw) {
        return false;
    }

    unsigned level = game->combat.announcer.danger_dialog & 63;
    if (level >= 32) {
        level ^= 63;
    }
    if (level < 4 ||
        !KI_SP_VALUE(5, KI_SP_ROOT0, ki_n64_bgr_danger_to_rgba(adapter->bgr, rgba, level >> 2))) {
        return false;
    }

    surface_t display = ki_n64_cpu_surface(rgba, 0);
    KI_SP_VOID(5, KI_SP_ROOT1, {
        ki_fighters_present(game);
        ki_hit_effects_draw_state(&display, &game->simulation, &game->effects);
    });
    const unsigned layers = canyon_layers_for(game);
    if (ki_canyon_layer_enabled(layers, KI_CANYON_FRONT_ROPES)) {
        KI_SP_VOID(5, KI_SP_FRONT_FOREGROUND,
                   ki_n64_canyon_rgba_foreground(rgba, &adapter->asset,
                                                 game->simulation.stage_points + 1, 1, layers, 4));
    }

    // The HUD may invalidate the display buffer before drawing.
    data_cache_writeback_invalidate_all();
    return true;
}

/* Actors and foreground retain the original painter order. Only intermediate
 * display-format round trips disappear; the final display is still RGBA5551. */
KiCanyonRenderPath ki_canyon_render_path;

int ki_coliseum_compose(KiColiseumAdapter *a, uint16_t *rgba, const KiGame *g,
                        KiColiseumActorsDraw actors, void *context) {
    if (!a || !rgba || !g || !actors) {
        return 0;
    }
    if (actors == ki_n64_layered_actors && ki_n64_canyon_direct_compose(a, rgba, g)) {
        ki_canyon_render_path = KI_CANYON_PATH_DIRECT_RGBA;
        return 1;
    }
    if (actors == ki_n64_layered_actors && ki_n64_coliseum_direct_compose(a, rgba, g)) {
        return 1;
    }
    back_bgr(a, g);
    if (g->simulation.stage == KI1_STAGE_CANYON && actors == ki_n64_layered_actors &&
        draw_canyon_danger_rgba(a, rgba, g)) {
        ki_canyon_render_path = KI_CANYON_PATH_DANGER_RGBA;
        return 1;
    }
    if (g->simulation.stage == KI1_STAGE_CANYON) {
        ki_canyon_render_path = KI_CANYON_PATH_GENERIC_BGR;
    }
    if (!actors(a->bgr, g, 0, context)) {
        return 0;
    }
    int ok = 1;
    const bool draw_front = ki_canyon_layer_enabled(canyon_layers_for(g), KI_CANYON_FRONT_ROPES);
    if (actors == ki_n64_layered_actors && !g->combat.finishing.flash_draw) {
        if (draw_front) {
            ok = ki_n64_layered_draw_front(a->bgr, &a->asset, g->simulation.stage_points + 1,
                                           a->scratch, KI_LAYERED_FRAME_PIXELS);
        }
    } else {
        /* The original display roundtrip clears bit 15 before the front layer. */
#ifdef N64
        ki_n64_pitched_bgr15_normalize(a->bgr, KI_LAYERED_FRAME_PIXELS);
#else
        for (unsigned i = 0; i < KI_LAYERED_FRAME_PIXELS; ++i) {
            a->bgr[i] &= 0x7fff;
        }
#endif
        if (draw_front) {
            ok = ki_layered_foreground_scratch(a->bgr, &a->asset, g->simulation.stage_points + 1, 1,
                                               a->scratch, KI_LAYERED_FRAME_PIXELS);
        }
    }
    if (!ok || !actors(a->bgr, g, 1, context)) {
        return 0;
    }
    a->convert(a->bgr, rgba);
    return 1;
}
