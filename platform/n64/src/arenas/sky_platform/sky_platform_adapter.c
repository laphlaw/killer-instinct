#include "sky_platform_packed.h"
#include "platform/n64/src/render/display/frame_color.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"
#include "sky_platform_adapter.h"
#include "platform/n64/src/diagnostics/profiling/feedback_region.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include "core/stages.h"
#include <libdragon.h>
#include <string.h>
#include <stdint.h>

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t)7;
}

_Static_assert(((sizeof(KiSkyPlatformAdapter) + 7) & ~(size_t)7) + sizeof(KiProjectedScene) + 32 <=
                   KI_SKY_PLATFORM_FALL_PACKET_OFFSET,
               "Sky context/scene leaves packet guard");
_Static_assert(KI_SKY_PLATFORM_FALL_PACKET_OFFSET + KI_SKY_PLATFORM_FALL_PACKET_BYTES <= 154112,
               "Sky fullpacket fits half");

static void to_rgba(const uint16_t *s, uint16_t *p) {
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned v = s[i];
        p[i] = ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
    }
}

int ki_sky_platform_bind_normal(KiSkyPlatformAdapter *s, void *image, size_t ni, void *inter,
                                size_t nt, void *half, size_t nh, void *refs, size_t nr,
                                const uint8_t *b, size_t nb, const uint8_t *p, size_t np) {
    if (!s) {
        return 0;
    }
    s->mode = 0;
    if (s != half || !image || !inter || !half || !refs || ((uintptr_t)image & 7) ||
        ((uintptr_t)inter & 7) || ((uintptr_t)half & 7) || ((uintptr_t)refs & 7) || ni < 153600 ||
        nt < align8(sizeof(KiProjectedDrawAsset)) + sizeof(KiProjectedDrawState) ||
        nh < KI_SKY_PLATFORM_FALL_PACKET_OFFSET + KI_SKY_PLATFORM_FALL_PACKET_BYTES ||
        nr < sizeof(KiProjectedAsset)) {
        return 0;
    }
    memset(s, 0, sizeof *s);
    s->bgr = image;
    s->asset = refs;
    s->graph = inter;
    s->state = (void *)((uint8_t *)inter + align8(sizeof *s->graph));
    s->scene = (void *)((uint8_t *)half + align8(sizeof *s));
    if (!ki_projected_asset_open(s->asset, b, nb, 9) ||
        !ki_projected_draw_asset_open(s->graph, s->asset) ||
        !ki_projected_draw_static_actor_tail9(s->graph) ||
        !ki_projected_palette7_open(&s->palette7, p, np)) {
        return 0;
    }
    /* The validated Sky Platform sort nodes have equal keys and preserve their link order. */
    ki_projected_draw_state_init(s->state, s->graph);
    ki_projected_scene_init(s->scene, s->asset);
    memcpy(s->seed.world, s->scene->world, sizeof s->seed.world);
    memcpy(s->seed.projected, s->scene->projected, sizeof s->seed.projected);
    s->seed.initialized = 1;
    ki_projected_palette9(s->palette[9]);
    s->mode = 1;
    return 1;
}

int ki_sky_platform_bind_fall(KiSkyPlatformAdapter *s, KiFallAsset *fall, const void *p, size_t n) {
    if (!s) {
        return 0;
    }
    unsigned normal = s->mode == 1;
    s->mode = 0;
    s->fall = NULL;
    if (!normal || !fall || p != (uint8_t *)s + KI_SKY_PLATFORM_FALL_PACKET_OFFSET ||
        n != KI_SKY_PLATFORM_FALL_PACKET_BYTES) {
        return 0;
    }
    if (!ki_fall_open(fall, p, n, 9)) {
        return 0;
    }
    s->fall = fall;
    s->fall_pixels_ready = true;
    s->mode = 2;
    return 1;
}

int ki_sky_platform_reset(KiSkyPlatformAdapter *s, KiGame *g, unsigned p1, unsigned p2,
                          unsigned mask) {
    if (!s || s->mode != 1 || !g) {
        return 0;
    }
    KiSkyPlatformRetained *r = &s->retained;
    r->layered = g->layered_scene;
    r->canyon = g->canyon_scene;
    r->motion = g->simulation.projected_motion;
    r->scene8 = g->projected_scene8;
    r->scene7 = g->projected_scene7;
    r->scene6 = g->projected_scene6;
    r->flash = g->projected_flash;
    if (!ki_game_reset_sky_platform_players_from(g, p1, p2, mask, &r->motion)) {
        return 0;
    }
    g->layered_scene = r->layered;
    g->canyon_scene = r->canyon;
    g->projected_scene8 = r->scene8;
    g->projected_scene7 = r->scene7;
    g->projected_scene6 = r->scene6;
    g->projected_flash = r->flash;
    return ki_game_sky_platform_scene_init(g, s->seed.world, s->seed.projected);
}

enum {
    FALL_WIDTH = 320,
    FALL_HEIGHT = 240,
    FALL_FIRST_ROWS = 480,
    FALL_SECOND_TOP = 6,
    FALL_ROWS = FALL_FIRST_ROWS + FALL_SECOND_TOP + FALL_HEIGHT + 25,
    FALL_COLORS = 256,
    FALL_INDICES = FALL_WIDTH * FALL_ROWS,
    FALL_TILE_ROWS = 2048 / FALL_WIDTH
};

bool ki_sky_platform_bind_fall_backdrop(KiSkyPlatformAdapter *s, const void *data, size_t bytes) {
    const size_t header_bytes =
        16 + FALL_COLORS * sizeof(uint16_t) + FALL_INDICES + (FALL_ROWS + 1) * sizeof(uint16_t);
    if (!data || ((uintptr_t)data & 15) || bytes < header_bytes) {
        return false;
    }
    const uint32_t *header = data;
    const unsigned overrides = header[2];
    if (memcmp(header, "KSF8", 4) || header[1] != FALL_ROWS || header[3] != FALL_INDICES ||
        overrides > UINT16_MAX || bytes != header_bytes + 3 * overrides) {
        return false;
    }
    KiSkyPlatformFallBackdrop backdrop;
    backdrop.palette = (const uint16_t *)(header + 4);
    backdrop.indices = (const uint8_t *)(backdrop.palette + FALL_COLORS);
    backdrop.row_start = (const uint16_t *)(backdrop.indices + FALL_INDICES);
    backdrop.overrides = (const uint8_t *)(backdrop.row_start + FALL_ROWS + 1);
    if (backdrop.row_start[0] || backdrop.row_start[FALL_ROWS] != overrides) {
        return false;
    }
    for (unsigned row = 0; row < FALL_ROWS; ++row) {
        unsigned start = backdrop.row_start[row], end = backdrop.row_start[row + 1];
        if (start > end || end > overrides) {
            return false;
        }
        for (unsigned i = start; i < end; ++i) {
            const uint8_t *entry = backdrop.overrides + 3 * i;
            unsigned column = (unsigned)entry[0] << 1 | entry[1] >> 7;
            if (column >= FALL_WIDTH || backdrop.indices[row * FALL_WIDTH + column] != 255) {
                return false;
            }
        }
    }
    s->fall_backdrop = backdrop;
    return true;
}

static bool draw_fall_backdrop(uint16_t *pixels, const KiSkyPlatformFallBackdrop *backdrop,
                               const KiProjectedFallScene *fall) {
    if (!backdrop->palette || ((uintptr_t)pixels & 63) || !fall->initialized ||
        fall->draw_background > 1 || fall->draw_scroll < 0 || fall->draw_scroll > FALL_HEIGHT ||
        fall->draw_shake % (FALL_WIDTH * 2)) {
        return false;
    }
    const int first = fall->draw_background ? FALL_FIRST_ROWS : 0;
    const int end = fall->draw_background ? FALL_ROWS : FALL_FIRST_ROWS;
    const int start = first + (fall->draw_background ? FALL_SECOND_TOP : 0) + fall->draw_scroll +
                      fall->draw_shake / (FALL_WIDTH * 2);
    if (start < first || start + FALL_HEIGHT > end) {
        return false;
    }
    const uint8_t *image = backdrop->indices + start * FALL_WIDTH;
    surface_t frame = surface_make_linear(pixels, FMT_RGBA16, FALL_WIDTH, FALL_HEIGHT);
    data_cache_writeback_invalidate_all();
    rdpq_attach(&frame, NULL);
    rdpq_mode_push();
    rdpq_set_mode_copy(false);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut((uint16_t *)backdrop->palette, 0, FALL_COLORS);
    for (unsigned y = 0; y < FALL_HEIGHT; y += FALL_TILE_ROWS) {
        surface_t tile = surface_make_linear((void *)(image + y * FALL_WIDTH), FMT_CI8, FALL_WIDTH,
                                             FALL_TILE_ROWS);
        rdpq_tex_upload(TILE0, &tile, NULL);
        rdpq_texture_rectangle_raw(TILE0, 0, y, FALL_WIDTH, y + FALL_TILE_ROWS, 0, 0, 1, 1);
    }
    rdpq_mode_pop();
    rdpq_detach_wait();

    /* Restore the original colors that did not fit in the palette. */
    for (unsigned y = 0; y < FALL_HEIGHT; ++y) {
        uint16_t *row = pixels + y * FALL_WIDTH;
        for (unsigned i = backdrop->row_start[start + y]; i < backdrop->row_start[start + y + 1];
             ++i) {
            const uint8_t *entry = backdrop->overrides + 3 * i;
            unsigned word = (unsigned)entry[0] << 16 | (unsigned)entry[1] << 8 | entry[2];
            row[word >> 15] = ((word & 0x7fff) << 1) | 1;
        }
    }
    return true;
}

int ki_sky_platform_compose(KiSkyPlatformAdapter *s, uint16_t *p, const KiGame *g,
                            KiSkyPlatformActorsDraw actors, void *ctx) {
    if (!s || !p || !g || !actors || g->simulation.stage != KI1_STAGE_SKY_PLATFORM ||
        !g->projected_scene.initialized) {
        return 0;
    }
    bool direct_rgba = false;
    bool actors_behind_deck = false;
    uint16_t *canvas = s->bgr;
    if (g->simulation.stage_fall_scene.disabled) {
        if (s->mode != 2 || !s->fall) {
            return 0;
        }
        const KiProjectedFallScene *fall = &g->simulation.stage_fall_scene;
        const bool background = ki_sky_platform_layer(KI_SKY_PLATFORM_FALL_BACKGROUND);
        const bool overlay = ki_sky_platform_layer(KI_SKY_PLATFORM_FALL_OVERLAY);
        const bool native_background = background && !ki_feedback_region_mode;
        const bool indexed =
            native_background &&
            KI_SP_VALUE(9, KI_SP_TO_RGBA, draw_fall_backdrop(p, &s->fall_backdrop, fall));
        if (background && !indexed && !s->fall_pixels_ready) {
            if (!ki_fall_open(s->fall, s->fall->packet, s->fall->bytes, KI1_STAGE_SKY_PLATFORM)) {
                return 0;
            }
            s->fall_pixels_ready = true;
        }
        const uint16_t *source =
            native_background && !indexed ? ki_fall_background_pixels(s->fall, fall) : NULL;
        if (indexed ||
            (source && KI_SP_VALUE(9, KI_SP_TO_RGBA, ki_n64_bgr555_to_rgba5551(source, p)))) {
            if (!actors(p, g, 0, ctx) || (overlay && !ki_fall_overlay_rgba(p, s->fall, fall))) {
                return 0;
            }
            data_cache_writeback_invalidate_all();
            return 1;
        }
        if (!background) {
            memset(s->bgr, 0, 320 * 240 * sizeof(*s->bgr));
        } else if (!ki_fall_background(s->bgr, s->fall, fall)) {
            return 0;
        }
        if (!actors(s->bgr, g, 1, ctx)) {
            return 0;
        }
        if (overlay && !ki_fall_overlay(s->bgr, s->fall, fall)) {
            return 0;
        }
    } else {
        if (s->mode != 1) {
            return 0;
        }
        KiProjectedScene *scene = s->scene;
        memcpy(scene->projected, g->projected_scene.projected, sizeof g->projected_scene.projected);
        s->state->edge_mode = 0;
        ki_projected_draw_begin(s->state, s->graph);
        unsigned phase = g->simulation.projected_motion.sky_phase;
        bool background = ki_sky_platform_layer(KI_SKY_PLATFORM_IMAGE);
        bool draw_platform = ki_sky_platform_layer(KI_SKY_PLATFORM_GEOMETRY);
        actors_behind_deck =
            draw_platform && ki_projected_fall_below_deck(g->simulation.stage_fall_ticks,
                                                          g->simulation.projected_motion.origin[1]);
        bool queued = background && ki_projected_rdp_begin_indexed(p, s->asset, phase);
        direct_rgba =
            queued || (ki_projected_rdp_enabled() &&
                       (!background || ki_sky_platform_decode_packed_rgba(p, s->asset, phase)));
        if (direct_rgba) {
            canvas = p;
        }
        if (!background) {
            for (unsigned i = 0; i < 320 * 240; ++i) {
                canvas[i] = direct_rgba ? 1 : 0;
            }
        } else if (!direct_rgba &&
                   !KI_SP_VALUE(9, KI_SP_SKY,
                                ki_sky_platform_decode_packed(canvas, s->asset, phase))) {
            return 0;
        }
        KiProjectedDrawView view = {
            .palette = s->palette, .palette_count = 20, .palette7 = &s->palette7};
        memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
        KiProjectedDrawStats stats = {0};
        int drawn = 1;
        if (actors_behind_deck) {
            if (queued) {
                ki_projected_rdp_flush();
            }
            drawn = KI_SP_VALUE(9, KI_SP_ACTORS, actors(canvas, g, !direct_rgba, ctx));
        }
        if (!queued) {
            ki_projected_rdp_begin(canvas, direct_rgba);
        }
        const KiSkyPlatformGeometryPath geometry =
            queued && draw_platform && !actors_behind_deck
                ? ki_sky_platform_geometry_begin(s->asset, scene->projected, view.origin)
                : KI_SKY_PLATFORM_GEOMETRY_ORIGINAL;
        bool draw_geometry = geometry != KI_SKY_PLATFORM_GEOMETRY_REPLAY;
        for (unsigned root = 0; draw_geometry && root < 3 && drawn && draw_platform; ++root) {
            drawn = KI_SP_VALUE(
                9, KI_SP_ROOT0 + root,
                ki_projected_draw_root(canvas, s->graph, s->state, scene, &view, root, &stats));
        }
        ki_sky_platform_geometry_end(geometry, drawn);
        if (!ki_projected_rdp_end(g->simulation.tick, &stats.edge_writes) || !drawn) {
            return 0;
        }
    }
    if (!direct_rgba) {
        KI_SP_VOID(9, KI_SP_TO_RGBA, (s->convert ? s->convert : to_rgba)(s->bgr, p));
    }
    unsigned flags = actors_behind_deck ? KI_PROJECTED_ACTORS_FALL_VICTIM : 0;
    return g->simulation.stage_fall_scene.disabled
               ? 1
               : KI_SP_VALUE(9, KI_SP_ACTORS, actors(p, g, flags, ctx));
}
