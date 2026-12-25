#include "platform/n64/src/render/display/frame_color.h"
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
#include "platform/n64/src/arenas/projected/projected_history.h"
#include "castle_rooftop_adapter.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include "core/stages.h"
#include <stdint.h>
#include <string.h>
#ifdef N64
#include "platform/n64/src/audio/audio.h"
#endif
#include "platform/n64/src/arenas/projected/projected_rdp.h"
#include "castle_rooftop_layers.h"
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/render/sprites/scaled_sprite_rows.h"
#include <libdragon.h>
unsigned ki_castle_rooftop_layers = (1u << KI_CASTLE_ROOFTOP_LAYER_COUNT) - 1;
bool ki_castle_rooftop_rdp = true;
bool ki_castle_rooftop_fast = true;
static KiScaledSpriteFrame castle_rooftop_sprite_shapes[4];
#define CASTLE_ROOFTOP_READY 0x53544f52u
static const unsigned sizes[20] = {64, 16, 16, 16, 16, 16, 16, 64, 16, 16,
                                   16, 16, 16, 16, 16, 16, 16, 16, 16, 16};

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t)7;
}

int ki_castle_rooftop_bind(KiCastleRooftopAdapter *s, void *image, size_t ni, void *inter,
                           size_t nt, void *half, size_t nh, void *refs, size_t nr,
                           const uint8_t *b, size_t nb, const uint8_t *p, size_t np) {
    if (!s) {
        return 0;
    }
    ki_castle_rooftop_release_roof_block();
    memset(castle_rooftop_sprite_shapes, 0, sizeof castle_rooftop_sprite_shapes);
    s->ready = 0;
    if (!image || !inter || !half || !refs || ((uintptr_t)s & 7) || ((uintptr_t)image & 7) ||
        ((uintptr_t)inter & 7) || ((uintptr_t)half & 7) || ((uintptr_t)refs & 7) || ni < 153600 ||
        nt < align8(sizeof(KiProjectedDrawAsset)) + sizeof(KiProjectedDrawState) ||
        nh < align8(sizeof(KiProjectedMaterials)) + sizeof(KiProjectedScene) ||
        nr < sizeof(KiProjectedAsset)) {
        return 0;
    }
    memset(s, 0, sizeof *s);
    s->bgr = image;
    s->asset = refs;
    s->graph = inter;
    s->state = (void *)((uint8_t *)inter + align8(sizeof *s->graph));
    s->materials = half;
    s->scene = (void *)((uint8_t *)half + align8(sizeof *s->materials));
    memset(s->scene, 0, sizeof *s->scene);
    if (!ki_projected_asset_open(s->asset, b, nb, 6) ||
        !ki_projected_draw_asset_open(s->graph, s->asset) ||
        !ki_projected_draw_mixed_actor6(s->graph) ||
        !ki_projected_scene6_boot(&s->seed, s->asset) ||
        !ki_projected_materials_open(s->materials, s->asset) ||
        !ki_projected_screen6_open(&s->screen, s->asset) ||
        !ki_projected_world6_open(&s->world, s->asset) ||
        !ki_projected_palette7_open(&s->palette7, p, np)) {
        return 0;
    }
    unsigned count = 0;
    for (unsigned i = 0; i < s->graph->node_count; ++i) {
        const KiProjectedDrawNode *n = s->graph->node + i;
        if (n->kind == 1 && n->leaf_kind == 1) {
            if (count >= 4 || !ki_projected_sprite_open(s->sprites + count, s->graph, i)) {
                return 0;
            }
            ++count;
        }
    }
    if (count != 4) {
        return 0;
    }
    ki_projected_draw_state_init(s->state, s->graph);
    ki_projected_palettes8(s->palette);
    s->ready = CASTLE_ROOFTOP_READY;
    return 1;
}

int ki_castle_rooftop_attach_fall(KiCastleRooftopAdapter *s, KiFallAsset *cache, const void *packet,
                                  size_t n) {
    if (!s || s->ready != CASTLE_ROOFTOP_READY) {
        return 0;
    }
    s->fall = NULL;
    void (*service)(void) = NULL;
#ifdef N64
    if (ki_n64_audio_load_yields()) {
        service = ki_n64_audio_load_service;
    }
#endif
    if (!ki_fall_open_with_service(cache, packet, n, 6, service)) {
        return 0;
    }
    s->fall = cache;
    return 1;
}

int ki_castle_rooftop_reset(KiCastleRooftopAdapter *s, KiGame *g, unsigned p1, unsigned p2,
                            unsigned mask) {
    if (!s || s->ready != CASTLE_ROOFTOP_READY || !g) {
        return 0;
    }
    ki_castle_rooftop_release_roof_block();
    KiCastleRooftopRetained *r = &s->retained;
    r->layered = g->layered_scene;
    r->canyon = g->canyon_scene;
    r->motion = g->simulation.projected_motion;
    r->scene9 = g->projected_scene;
    r->scene8 = g->projected_scene8;
    r->scene7 = g->projected_scene7;
    r->flash = g->projected_flash;
    if (!ki_game_reset_castle_rooftop_players_from(g, p1, p2, mask, &r->motion)) {
        return 0;
    }
    g->layered_scene = r->layered;
    g->canyon_scene = r->canyon;
    g->projected_scene = r->scene9;
    g->projected_scene8 = r->scene8;
    g->projected_scene7 = r->scene7;
    g->projected_flash = r->flash;
    return ki_game_castle_rooftop_scene_init(g, &s->seed);
}

typedef struct {
    KiCastleRooftopAdapter *s;
    const KiGame *g;
    KiCastleRooftopActorsDraw actors;
    void *context;
    bool actors_behind_roof;
} Mixed;

static int mixed_actors(uint16_t *p, void *context) {
    Mixed *c = context;
    KiCastleRooftopAdapter *s = c->s;
    unsigned old = s->scene->point_count;
    s->scene->point_count = KI_CASTLE_ROOFTOP_POINTS;
    if (ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_WORLD_OBJECTS)) {
        for (unsigned i = 0; i < 8; ++i) {
            for (unsigned shadow = 0; shadow < 2; ++shadow) {
                if (!KI_SP_VALUE(6, KI_SP_WORLD_OBJECTS,
                                 ki_projected_world6_draw(p, &s->world,
                                                          &c->g->projected_scene6.objects, s->scene,
                                                          i, shadow))) {
                    s->scene->point_count = old;
                    return 0;
                }
            }
        }
    }
    s->scene->point_count = old;
    return c->actors_behind_roof ||
           KI_SP_VALUE(6, KI_SP_MIXED_ACTORS, c->actors(p, c->g, 1, c->context));
}

DEFINE_RSP_UCODE(rsp_frame_color_convert);
static uint32_t frame_color_overlay;

/* Preserve the renderer and audio data cache indices in the playable link
 * after the Altar warp, Thunder glow, and original CPU bridge. */
__asm__(".pushsection .data.rsp_frame_color_convert,\"aw\",@progbits\n"
        ".space 1224\n"
        ".popsection\n");

static bool frame_color_init(void) {
    if (!frame_color_overlay) {
        if (!ki_n64_rsp_overlay_slot_available()) {
            return false;
        }
        frame_color_overlay = rspq_overlay_register(&rsp_frame_color_convert);
    }
    return true;
}

static bool castle_rooftop_inverse_vector(const uint16_t *rgba, uint16_t *bgr) {
    const uintptr_t src = PhysicalAddr(rgba), dst = PhysicalAddr(bgr);
    const uintptr_t distance = src < dst ? dst - src : src - dst;
    if (((src | dst) & 15) || distance < 320 * 240 * sizeof(*bgr)) {
        return false;
    }
    if (!frame_color_init()) {
        return false;
    }
    data_cache_writeback_invalidate_all();
    rspq_write(frame_color_overlay, 1, src, dst);
    rspq_wait();
    return true;
}

bool ki_n64_bgr555_to_rgba5551(const uint16_t *bgr, uint16_t *rgba) {
    const uintptr_t src = PhysicalAddr(bgr), dst = PhysicalAddr(rgba);
    const uintptr_t distance = src < dst ? dst - src : src - dst;
    /* The converter keeps the next band's read ahead of the current write,
     * so identical source and destination are valid too. */
    if (((src | dst) & 15) || (distance && distance < 320 * 240 * sizeof(*bgr))) {
        return false;
    }
    if (!frame_color_init()) {
        return false;
    }
    data_cache_writeback_invalidate_all();
    rspq_write(frame_color_overlay, 2, src, dst);
    rspq_wait();
    return true;
}

/* The arcade adds a complete word with the leftmost pixel in its low lane. */
typedef uint64_t CastleRooftopFlashWord __attribute__((may_alias));

static inline uint64_t castle_rooftop_flash_lane_order(uint64_t x) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return (x << 48) | ((x & UINT64_C(0x00000000ffff0000)) << 16) |
           ((x >> 16) & UINT64_C(0x00000000ffff0000)) | (x >> 48);
#else
    return x;
#endif
}

static void castle_rooftop_flash_cpu_rows(uint16_t *bgr, uint16_t *rgba, unsigned rows,
                                          unsigned color) {
    CastleRooftopFlashWord *src = (CastleRooftopFlashWord *)bgr,
                           *dst = (CastleRooftopFlashWord *)rgba;
    const uint64_t add = color * UINT64_C(0x0001000100010001);
    const uint64_t carry_mask = UINT64_C(0x8420842084208420);
    for (unsigned i = 0; i < rows * 80; ++i) {
        const uint64_t in = castle_rooftop_flash_lane_order(src[i]);
        const uint64_t sum = in + add;
        const uint64_t carry = (in ^ add ^ sum) & carry_mask;
        const uint64_t out =
            castle_rooftop_flash_lane_order((sum - carry) | (carry - (carry >> 5)));
        src[i] = out;
        dst[i] = ((out & UINT64_C(0x001f001f001f001f)) << 11) |
                 ((out & UINT64_C(0x03e003e003e003e0)) << 1) |
                 ((out & UINT64_C(0x7c007c007c007c00)) >> 9) | UINT64_C(0x0001000100010001);
    }
}

static void castle_rooftop_flash_parallel(unsigned overlay, uint16_t *bgr, uint16_t *rgba,
                                          unsigned cpu_rows, unsigned color) {
    /* Whole rows keep each processor's reads and writes on separate cache
     * lines. Publish the CPU rows after both processors have finished. */
    const unsigned offset = cpu_rows * 320;
    data_cache_writeback_invalidate_all();
    rspq_write(overlay, 0, PhysicalAddr(bgr + offset), PhysicalAddr(rgba + offset),
               color | (((240 - cpu_rows) / 2) << 16));
    rspq_flush();
    castle_rooftop_flash_cpu_rows(bgr, rgba, cpu_rows, color);
    rspq_wait();
    data_cache_writeback_invalidate_all();
}

static bool castle_rooftop_flash_vector(uint16_t *bgr, uint16_t *rgba, unsigned level) {
    const uintptr_t src = PhysicalAddr(bgr), dst = PhysicalAddr(rgba);
    const uintptr_t distance = src < dst ? dst - src : src - dst;
    if (((src | dst) & 15) || distance < 320 * 240 * sizeof(*bgr)) {
        return false;
    }
    static const uint16_t colors[] = {3171, 6342, 9513, 12618, 25236, 32635, 12618, 25236, 32635};
    if (!frame_color_init()) {
        return false;
    }
    castle_rooftop_flash_parallel(frame_color_overlay, bgr, rgba, 96, colors[level]);
    return true;
}

static void castle_roof_inverse(KiCastleRooftopAdapter *s, const uint16_t *pixels) {
    if (castle_rooftop_inverse_vector(pixels, s->bgr)) {
        return;
    }
    if (s->inverse) {
        s->inverse(pixels, s->bgr);
        return;
    }
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned v = pixels[i];
        s->bgr[i] = ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
    }
}

static void castle_rooftop_panorama_rgba(surface_t *target, const uint16_t *image,
                                         const KiProjectedScreen6 *screen, bool retain,
                                         const KiGame *g, KiCastleRooftopActorsPrepare prepare,
                                         void *ctx) {
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
    int roof_top = screen->vertical_shift;
    int roof_bottom = roof_top + 204;
    if (!image || roof_top >= 240 || roof_bottom <= 0) {
        rdpq_fill_rectangle(0, 0, 320, 240);
    } else {
        if (roof_top > 0) {
            rdpq_fill_rectangle(0, 0, 320, roof_top);
        }
        if (roof_bottom < 240) {
            rdpq_fill_rectangle(0, roof_bottom, 320, 240);
        }
    }
    if (image) {
        surface_t source = surface_make_linear((void *)image, FMT_RGBA16, 960, 204);
        const int rows[3] = {0, 100, 204};
        rdpq_set_mode_copy(false);
        for (unsigned i = 0; i < 2; ++i) {
            int top = screen->vertical_shift + rows[i],
                bottom = screen->vertical_shift + rows[i + 1];
            int y = top < 0 ? 0 : top, end = bottom > 240 ? 240 : bottom;
            if (y >= end) {
                continue;
            }
            int pan = screen->pan[i] % 960;
            if (pan < 0) {
                pan += 960;
            }
            int width = 960 - pan < 320 ? 960 - pan : 320;
            int row = y - screen->vertical_shift;
            rdpq_tex_blit(
                &source, 0, y,
                &(rdpq_blitparms_t){.s0 = pan, .t0 = row, .width = width, .height = end - y});
            if (width < 320) {
                rdpq_tex_blit(
                    &source, width, y,
                    &(rdpq_blitparms_t){.t0 = row, .width = 320 - width, .height = end - y});
            }
        }
    }
    if (retain || prepare) {
        rspq_flush();
    }
    if (prepare) {
        prepare(target->buffer, g, ctx);
    }
    if (!retain) {
        rdpq_detach_wait();
    }
}

static bool castle_rooftop_sprite_offscreen(const KiHitEffectVisual *view, const uint8_t *raw,
                                            size_t bytes, KiScaledSpriteFrame *shape) {
    const int scale = view->scale_x;
    if (bytes < 8 || scale <= 0 || scale > 32768) {
        return false;
    }
    const unsigned width = ki_fx_le16(raw + 4);
    const int xq = (view->screen_x_q16 >> 8) * 16 + 2048 - (int16_t)ki_fx_le16(raw) * scale;
    const int left = xq >> 12;
    const int right = left + (((xq & 4095) + (int)width * scale) >> 12);
    /* Leave room for the original edge blends at the sides of the framebuffer.
     * Validate the row runs before relying on the width from the sprite header. */
    return (right < -1 || left > 321) &&
           ki_scaled_sprite_frame_valid(raw, bytes, width, ki_fx_le16(raw + 6), shape);
}

static int castle_rooftop_direct_actors(KiCastleRooftopAdapter *s, uint16_t *pixels,
                                        const KiGame *g, KiCastleRooftopActorsDraw actors,
                                        void *context, unsigned flags) {
    const KiProjectedScene6 *scene = &g->projected_scene6;
    if (ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_STAGE_SPRITES)) {
        uint64_t start = get_ticks();
        for (unsigned i = 0; i < 4; ++i) {
            const KiProjectedSpriteAsset *sprite = &s->sprites[i];
            const int32_t *point = scene->projected[sprite->point];
            int scale = (int)(((int64_t)sprite->multiplier * point[2]) >> 25);
            if (!scale) {
                continue;
            }
            KiHitEffectVisual v = {point[0], point[1], scale, scale, 1, 0};
            const uint8_t *raw = s->asset->bundle + sprite->frame;
            const size_t bytes = sprite->end - sprite->frame;
            KiScaledSpriteFrame *shape = &castle_rooftop_sprite_shapes[i];
            if (castle_rooftop_sprite_offscreen(&v, raw, bytes, shape)) {
                continue;
            }
            /* Near-camera sprites can magnify far beyond the usual fighter scale.
             * Map visible runs without processing each offscreen output pixel. */
            if (scale > 8192 && ki_n64_draw_large_scaled_rgba_sprite(pixels, &v, raw, bytes,
                                                                     sprite->palette, shape)) {
                continue;
            }
            ki_hit_effect_draw_raw(pixels, &v, raw, sprite->palette);
        }
        KI_SP_RECORD(6, KI_SP_OBJECTS, start);
    }
    if (ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_WORLD_OBJECTS)) {
        for (unsigned i = 0; i < 8; ++i) {
            const int32_t *object = scene->objects.object[i].value;
            unsigned frame = object[4] / 2;
            const uint8_t *raw = s->asset->bundle + s->world.frame[frame];
            const int32_t *point = scene->projected[object[3]];
            int scale = (point[2] >> 8) >> 2;
            /* Keep near-camera bats at native sprite size in the Fast path. */
            if (scale > 4096) {
                scale = 4096;
            }
            if (scale > 0) {
                KiHitEffectVisual v = {point[0], point[1], scale, scale, 1, 0};
                KI_SP_VOID(6, KI_SP_WORLD_OBJECTS,
                           ki_hit_effect_draw_raw(pixels, &v, raw, s->world.palette));
            }
            ++point;
            scale = (point[2] >> 8) >> 2;
            if (scale > 4096) {
                scale = 4096;
            }
            if (scale > 0) {
                KI_SP_VOID(
                    6, KI_SP_WORLD_OBJECTS,
                    ki_projected_world8_shadow_rgba(
                        pixels, raw, s->world.end[frame] - s->world.frame[frame], point, scale));
            }
        }
    }
    return KI_SP_VALUE(6, KI_SP_MIXED_ACTORS, actors(pixels, g, flags, context));
}

static int castle_rooftop_direct(KiCastleRooftopAdapter *s, uint16_t *pixels, const KiGame *g,
                                 KiCastleRooftopActorsDraw actors,
                                 KiCastleRooftopActorsPrepare prepare, void *context,
                                 bool actors_behind_roof) {
    const KiProjectedScene6 *scene = &g->projected_scene6;
    const KiLayeredCamera *camera = &g->simulation.projected_motion.camera;
    const bool cpu_sprite =
        ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_SCREEN_EFFECTS) && scene->screen.draw_enabled;
    const bool geometry = ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY);
    /* Leave the target attached only when no CPU painter needs the backdrop. */
    const bool retain = geometry && !cpu_sprite && !actors_behind_roof;
    surface_t target = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
    KI_SP_VOID(6, KI_SP_SCREEN_BACKGROUND,
               castle_rooftop_panorama_rgba(
                   &target,
                   ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_BACKDROP) ? s->fast_panorama : NULL,
                   &scene->screen, retain, g, prepare, context));
    if (cpu_sprite) {
        static const uint16_t light[32] = {0,     0,     1024,  2048,  3072,  3072,  4096,  5120,
                                           6144,  7168,  8192,  10240, 11296, 12320, 13344, 14369,
                                           15425, 17506, 18531, 20644, 22726, 24840, 26954, 29068,
                                           31214, 32337, 32371, 32470, 32569, 32668};
        KiHitEffectVisual v = {
            scene->screen.center * 65536, scene->screen.y * 65536, 4096, 4096, 1, 1};
        KI_SP_VOID(
            6, KI_SP_SCREEN_OVERLAY,
            ki_hit_effect_draw_raw(
                pixels, &v, s->asset->bundle + s->screen.frame[scene->screen.draw_frame], light));
    }
    if (actors_behind_roof && !KI_SP_VALUE(6, KI_SP_MIXED_ACTORS, actors(pixels, g, 0, context))) {
        return 0;
    }
    if (geometry) {
        if (retain) {
            KI_SP_VOID(6, KI_SP_GEOMETRY,
                       ki_castle_rooftop_rdp_draw_attached(pixels, camera, s->materials,
                                                           &s->palette7, g->simulation.tick));
        } else {
            KI_SP_VOID(6, KI_SP_GEOMETRY,
                       ki_rooftop_rdp_draw(pixels, camera, s->materials, &s->palette7, 6,
                                           g->simulation.tick, true));
        }
    }

    unsigned flags = actors_behind_roof ? KI_PROJECTED_ACTORS_FALL_VICTIM : 0;
    return castle_rooftop_direct_actors(s, pixels, g, actors, context, flags);
}

/* The combiner clamps 256..383 to white, but wraps 384..511 to black.
 * For the two brightest colors, scale the texture before adding the flash.
 * The coefficients approximate the saturated sum within one five-bit code
 * across the 32 possible inputs and keep the intermediate below 384. */
static void castle_rooftop_brighten(uint16_t *pixels, unsigned level) {
    static const color_t add[] = {
        {0, 0, 0, 255},    {48, 48, 48, 255},    {72, 72, 72, 255},
        {80, 80, 96, 255}, {167, 167, 201, 255}, {223, 223, 248, 255},
        {80, 80, 96, 255}, {167, 167, 201, 255}, {223, 223, 248, 255},
    };
    surface_t target = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
    data_cache_writeback_invalidate_all();
    rdpq_attach(&target, NULL);
    rdpq_set_mode_standard();
    if (level == 4 || level == 7 || level == 5 || level == 8) {
        rdpq_set_env_color(level == 4 || level == 7 ? RGBA32(216, 216, 182, 255)
                                                    : RGBA32(160, 160, 135, 255));
        rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, ENV, PRIM), (0, 0, 0, 1)));
    } else {
        rdpq_mode_combiner(RDPQ_COMBINER1((1, 0, TEX0, PRIM), (0, 0, 0, 1)));
    }
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_set_prim_color(add[level]);
    rdpq_tex_blit(&target, 0, 0, NULL);
    rdpq_detach_wait();
}

bool ki_castle_rooftop_full_redraw(const KiCastleRooftopAdapter *s, const KiGame *g) {
    /* The native backdrop covers the display, including the uncovered panorama rows. */
    return s && s->ready == CASTLE_ROOFTOP_READY && s->fast_panorama && g &&
           g->simulation.stage == KI1_STAGE_CASTLE_ROOFTOP && g->projected_scene6.initialized &&
           !g->simulation.stage_fall_scene.disabled && ki_castle_rooftop_rdp &&
           ki_castle_rooftop_fast;
}

void ki_n64_frame_color_release(void) {
    if (frame_color_overlay) {
        rspq_wait();
        rspq_overlay_unregister(frame_color_overlay);
        frame_color_overlay = 0;
    }
}

int ki_castle_rooftop_compose(KiCastleRooftopAdapter *s, uint16_t *p, const KiGame *g,
                              KiCastleRooftopActorsDraw actors,
                              KiCastleRooftopActorsPrepare prepare, void *ctx) {
    if (!s || s->ready != CASTLE_ROOFTOP_READY || !p || !g || !actors ||
        g->simulation.stage != KI1_STAGE_CASTLE_ROOFTOP ||
        !ki_projected_scene6_valid(&g->projected_scene6, 1) ||
        !ki_projected_flash_valid(&g->projected_flash)) {
        return 0;
    }
    if (g->simulation.stage_fall_scene.disabled) {
        ki_castle_rooftop_release_roof_block();
        if (!s->fall) {
            return 0;
        }
        const KiProjectedFallScene *fall = &g->simulation.stage_fall_scene;
        bool background = ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_FALL_BACKGROUND);
        bool overlay = ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_FALL_OVERLAY);
        if (background && !ki_feedback_region_mode) {
            const uint16_t *source = ki_fall_background_pixels(s->fall, fall);
            if (!source) {
                return 0;
            }
            if (KI_SP_VALUE(6, KI_SP_TO_RGBA, ki_n64_bgr555_to_rgba5551(source, p))) {
                if (!actors(p, g, 0, ctx) || (overlay && !ki_fall_overlay_rgba(p, s->fall, fall))) {
                    return 0;
                }
                data_cache_writeback_invalidate_all();
                return 1;
            }
        }
        if (!background) {
            memset(s->bgr, 0, 76800 * 2);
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
        const KiProjectedScene6 *z = &g->projected_scene6;
        unsigned flash = ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_LIGHTNING)
                             ? g->projected_flash.draw_level
                             : 0;
        bool fast = ki_castle_rooftop_rdp && ki_castle_rooftop_fast;
        /* Below the deck the walls are in front of the fighter on the roof. */
        bool actors_behind_roof =
            ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY) &&
            ki_projected_fall_below_deck(g->simulation.stage_fall_ticks,
                                         g->simulation.projected_motion.origin[1]);
        if (ki_castle_rooftop_full_redraw(s, g) &&
            (!flash || (flash < 10 && !ki_feedback_region_mode && z->screen.vertical_shift < 240 &&
                        ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY)))) {
            if (!castle_rooftop_direct(s, p, g, actors, prepare, ctx, actors_behind_roof)) {
                return 0;
            }
            if (flash > 0 && flash < 9) {
                castle_rooftop_brighten(p, flash);
            }
            return 1;
        }
        ki_castle_rooftop_release_roof_block();
        if (!fast) {
            ki_n64_projected_history(s->bgr, p, KI1_STAGE_CASTLE_ROOFTOP, z->screen.vertical_shift,
                                     flash, s->inverse);
        }
        if (flash == 10) {
            if (fast) {
                /* The white flash covers the entire roof. Its only remaining
                 * layer is the actor pass, which can target the display directly. */
                surface_t white = surface_make_linear(p, FMT_RGBA16, 320, 240);
                data_cache_writeback_invalidate_all();
                rdpq_attach(&white, NULL);
                rdpq_set_mode_fill(RGBA32(255, 255, 255, 255));
                rdpq_fill_rectangle(0, 0, 320, 240);
                rdpq_detach_wait();
                return actors(p, g, 0, ctx);
            } else if (!ki_projected_flash_draw(s->bgr, 10)) {
                return 0;
            }
            if (!actors(s->bgr, g, 1, ctx)) {
                return 0;
            }
        } else {
            KiProjectedScene *scene = s->scene;
            scene->point_count = KI_CASTLE_ROOFTOP_STATIC_POINTS;
            /* The mixed graph and world actors consume only the projected vertices. */
            memcpy(scene->projected, z->projected, sizeof z->projected);
            if (!ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_BACKDROP)) {
                memset(s->bgr, 0, 76800 * 2);
            } else if (!KI_SP_VALUE(
                           6, KI_SP_SCREEN_BACKGROUND,
                           ki_projected_screen6_background(s->bgr, &s->screen, &z->screen))) {
                return 0;
            }
            if (ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_SCREEN_EFFECTS) &&
                !KI_SP_VALUE(6, KI_SP_SCREEN_OVERLAY,
                             ki_projected_screen6_overlay(s->bgr, &s->screen, &z->screen))) {
                return 0;
            }
            if (actors_behind_roof &&
                !KI_SP_VALUE(6, KI_SP_MIXED_ACTORS, actors(s->bgr, g, 1, ctx))) {
                return 0;
            }
            /* Binding validates that only root 3 can sort. Refresh its nine links
             * from the simulation order and reset the counters for the live edges. */
            s->state->edge_mode = 0;
            ki_projected_draw_begin(s->state, s->graph);
            const KiProjectedDrawNode *root = &s->graph->node[s->graph->root[3]];
            for (unsigned i = 0; i < 9; ++i) {
                s->state->order[root->first + i] = s->graph->link[root->first + z->order[i]];
            }
            KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])s->palette,
                                        .palette_count = 20,
                                        .palette_stride = 64,
                                        .palette_sizes = sizes,
                                        .palette7 = &s->palette7};
            memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
            KiProjectedDrawStats stats = {0};
            Mixed mixed = {s, g, actors, ctx, actors_behind_roof};
            unsigned first_root = 0;
            if (ki_castle_rooftop_rdp && ki_castle_rooftop_fast) {
                if (ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_GEOMETRY)) {
                    /* The RDP filters RGBA5551 channels. BGR555 tiles straddle those
                     * channels and introduce colored contours before the lightning add. */
                    if (s->convert) {
                        s->convert(s->bgr, p);
                    } else {
                        for (unsigned i = 0; i < 76800; ++i) {
                            p[i] = ki_projected_bgr_to_rgba(s->bgr[i]);
                        }
                    }
                    ki_rooftop_rdp_draw(p, &g->simulation.projected_motion.camera, s->materials,
                                        &s->palette7, 6, g->simulation.tick, true);
                    KI_SP_VOID(6, KI_SP_TO_BGR, castle_roof_inverse(s, p));
                }
                first_root = 3;
            }
            if (ki_castle_rooftop_rdp) {
                ki_projected_rdp_begin_bgr(s->bgr, KI1_STAGE_CASTLE_ROOFTOP);
            }
            bool ok = true;
            for (unsigned i = first_root; i < 4 && ok; ++i) {
                ok = KI_SP_VALUE(6, KI_SP_ROOT0 + i,
                                 ki_projected_draw_root6(s->bgr, s->graph, s->state, scene, &view,
                                                         s->materials, s->sprites, z->actor_scale,
                                                         mixed_actors, &mixed, i, &stats));
            }
            if (ki_castle_rooftop_rdp &&
                !ki_projected_rdp_end(g->simulation.tick, &stats.edge_writes)) {
                return 0;
            }
            if (!ok ||
                (actors_behind_roof &&
                 !KI_SP_VALUE(6, KI_SP_MIXED_ACTORS,
                              actors(s->bgr, g, 1 | KI_PROJECTED_ACTORS_FALL_VICTIM, ctx)))) {
                return 0;
            }
            /* The arcade color for level 9 is zero, so the complete BGR pass is an
             * identity. The lightning sprite and mixed actors are already drawn. */
            if (fast && s->convert && flash > 0 && flash < 9 &&
                KI_SP_VALUE(6, KI_SP_FLASH, castle_rooftop_flash_vector(s->bgr, p, flash))) {
                return 1;
            }
            if (flash != 9 &&
                !KI_SP_VALUE(6, KI_SP_FLASH, ki_projected_flash_draw(s->bgr, flash))) {
                return 0;
            }
        }
    }
    if (s->convert) {
        KI_SP_VOID(6, KI_SP_TO_RGBA, s->convert(s->bgr, p));
    } else {
        for (unsigned i = 0; i < 76800; ++i) {
            unsigned v = s->bgr[i];
            p[i] = ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
        }
    }
    return 1;
}
