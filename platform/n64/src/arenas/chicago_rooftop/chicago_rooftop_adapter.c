#define KI_PROJECTED_PAIRED_BOUNDS 1
#include "core/inline.h"
#include "chicago_rooftop_adapter.h"
#include "chicago_rooftop_layers.h"
#include "core/render/projected_fall.h"
#include "core/stages.h"
#include "chicago_rooftop_painter.h"
#include "chicago_rooftop_monitors.h"
#include <stdint.h>
#include "platform/n64/src/diagnostics/profiling/feedback_region.h"
#include "platform/n64/src/diagnostics/profiling/render_profile.h"
#include <ki_platform.h>
#include "platform/n64/src/render/display/packed_color.h"
#ifdef N64
#include "platform/n64/src/audio/audio.h"
#endif
#include "platform/n64/src/render/display/frame_color.h"
#include <string.h>
#ifdef N64
#include <libdragon.h>
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
#endif
#define CHICAGO_ROOFTOP_READY 0x4d4f4f4eu
#include "platform/n64/src/arenas/projected/projected_rdp.h"
unsigned ki_chicago_rooftop_layers =
    KI_CHICAGO_ROOFTOP_ALL_LAYERS &
    ~((1u << KI_CHICAGO_ROOFTOP_MONITOR) | (1u << KI_CHICAGO_ROOFTOP_SKY_GLOWS));
bool ki_chicago_rooftop_fast_fighters = true;
bool ki_chicago_rooftop_rdp_fast = true;
/* Same constructor palette extents as the shared Mac Chicago Rooftop owner. */
static const unsigned sizes[21] = {64, 16, 16, 16, 16, 16, 16, 64, 16, 16, 64,
                                   16, 16, 16, 16, 16, 16, 64, 16, 16, 32};

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t)7;
}

/* The validated Chicago Rooftop graph has only BSP branches, primitive groups, and
 * sprite leaves in the repeated root. Include every vertex the draw can read. */
static unsigned fall_point_count(const KiProjectedDrawAsset *graph, unsigned index) {
    const KiProjectedDrawNode *node = &graph->node[index];
    if (node->kind == 0) {
        unsigned a = fall_point_count(graph, graph->link[node->first]);
        unsigned b = fall_point_count(graph, graph->link[node->first + 1]);
        return a > b ? a : b;
    }
    if (node->leaf_kind == 1) {
        return node->anchor + 1;
    }
    unsigned count = 0;
    for (unsigned i = 0; i < node->count; ++i) {
        const KiProjectedDrawGroup *group = &graph->group[graph->link[node->first + i]];
        for (unsigned j = 0; j < group->count; ++j) {
            const KiProjectedDrawPrimitive *primitive =
                &graph->primitive[graph->group_link[group->first + j]];
            for (unsigned k = 0; k < 4; ++k) {
                if (primitive->point[k] >= count) {
                    count = primitive->point[k] + 1;
                }
            }
        }
    }
    return count;
}

static void inverse(KiChicagoRooftopAdapter *s, uint16_t *out, const uint16_t *in) {
    if (ki_feedback_region_mode) {
        if (ki_feedback_region_mode == 1) {
            return; /* Original background overwrites0..238; only239 may retain priorinput. */
        }
        ki_pack4_copy(out + 239 * 320, in + 239 * 320, 320, 1);
        return;
    }
    if (s->inverse) {
        s->inverse(in, out);
        return;
    }
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned v = in[i];
        out[i] = ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
    }
}

static void convert(KiChicagoRooftopAdapter *s, uint16_t *out, const uint16_t *in) {
    if (ki_feedback_region_mode) {
        if (ki_feedback_region_mode == 1) {
            return;
        }
#ifdef N64
        /* Frozen actors invalidate the complete canvas. Preserve dirty unselected
         * reset/history pixels before relinquishing selected lines to RSP DMA. */
        KiRspRowsStats stats;
        ki_cpu_write_end(out, 153600);
        stage_decode_rsp_rows_rgba(in, out, ki_feedback_region_mask, &stats);
#else
        for (unsigned y = 0; y < 240; ++y) {
            if (ki_feedback_region_mask[y]) {
                ki_pack4_copy(out + y * 320, in + y * 320, 320, 0);
            }
        }
        ki_cpu_write_end(out, 153600);
#endif
        return;
    }
    if (s->convert) {
        s->convert(in, out);
        return;
    }
    for (unsigned i = 0; i < 76800; ++i) {
        unsigned v = in[i];
        out[i] = ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
    }
}

int ki_chicago_rooftop_bind(KiChicagoRooftopAdapter *s, void *image, size_t ni, void *inter,
                            size_t nt, void *half, size_t nh, void *refs, size_t nr,
                            KiProjectedScene *repeat, uint16_t *tick_rgba, const uint8_t *b,
                            size_t nb, const uint8_t *p, size_t np) {
    if (!s || !image || !inter || !half || !refs || !repeat || !tick_rgba || ((uintptr_t)s & 7) ||
        ((uintptr_t)image & 15) || ((uintptr_t)inter & 7) ||
        ((uintptr_t)half & (_Alignof(KiProjectedMaterials) - 1)) || ((uintptr_t)refs & 7) ||
        ((uintptr_t)repeat & 7) || ((uintptr_t)tick_rgba & 15) || ni < 153600 ||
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
    s->repeat = repeat;
    s->tick_rgba = tick_rgba;
    memset(s->scene, 0, sizeof *s->scene);
    if (!ki_projected_asset_open(s->asset, b, nb, 7) ||
        !ki_projected_draw_asset_open(s->graph, s->asset) ||
        !ki_projected_draw_actor_tail7(s->graph) || !ki_projected_scene7_boot(&s->seed, s->asset) ||
        !ki_projected_materials_open(s->materials, s->asset) ||
        !ki_projected_screen7_open(&s->screen, s->asset) ||
        !ki_projected_palette7_open(&s->palette7, p, np)) {
        return 0;
    }
    s->fall_point_count = fall_point_count(s->graph, s->graph->root[1]);
    if (!s->fall_point_count) {
        s->fall_point_count = KI_CHICAGO_ROOFTOP_POINTS;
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
    ki_projected_palettes8(s->palette);
    for (unsigned i = 10; i < 20; ++i) {
        memcpy(s->palette[i], s->palette[i - 10], sizeof s->palette[i]);
    }
    ki_projected_draw_state_init(s->state, s->graph);
#ifdef N64
    debugf("MOONLIT_DRAW_STATE_BIND initializations=1 nosort=1 bytes=%u\n",
           (unsigned)sizeof *s->state);
#else
    printf("MOONLIT_DRAW_STATE_BIND initializations=1 nosort=1 bytes=%u\n",
           (unsigned)sizeof *s->state);
#endif
    s->ready = CHICAGO_ROOFTOP_READY;
    return 1;
}

int ki_chicago_rooftop_attach_fall(KiChicagoRooftopAdapter *s, KiFallAsset *fall,
                                   const void *packet, size_t n) {
    if (!s || s->ready != CHICAGO_ROOFTOP_READY) {
        return 0;
    }
    void (*service)(void) = NULL;
#ifdef N64
    if (ki_n64_audio_load_yields()) {
        service = ki_n64_audio_load_service;
    }
#endif
    if (!ki_fall_open_with_service(fall, packet, n, 7, service)) {
        return 0;
    }
    s->fall = fall;
    return 1;
}

static void chicago_rooftop_reset_monitor(KiChicagoRooftopAdapter *s) {
    if (s->fast_panorama) {
        for (unsigned y = 0; y < CHICAGO_RIGHT_TV_H; ++y) {
            uint16_t *out = s->fast_panorama + (CHICAGO_RIGHT_TV_Y + y) * CHICAGO_PANORAMA_WIDTH +
                            CHICAGO_RIGHT_TV_X;
            for (unsigned x = 0; x < CHICAGO_RIGHT_TV_W; ++x) {
                out[x] = 1;
            }
        }
    }
    s->monitor_live_valid = false;
    s->monitor_live_row = 0;
}

int ki_chicago_rooftop_reset(KiChicagoRooftopAdapter *s, KiGame *g, unsigned p1, unsigned p2,
                             unsigned mask) {
    if (!s || s->ready != CHICAGO_ROOFTOP_READY || !g || s->pending_tick) {
        return 0;
    }
    s->validated_game = NULL;
    KiChicagoRooftopRetained *r = &s->retained;
    r->layered = g->layered_scene;
    r->canyon = g->canyon_scene;
    r->motion = g->simulation.projected_motion;
    r->scene9 = g->projected_scene;
    r->scene8 = g->projected_scene8;
    r->scene6 = g->projected_scene6;
    r->flash = g->projected_flash;
    if (!ki_game_reset_chicago_rooftop_players_from(g, p1, p2, mask, &r->motion)) {
        return 0;
    }
    g->layered_scene = r->layered;
    g->canyon_scene = r->canyon;
    g->projected_scene = r->scene9;
    g->projected_scene8 = r->scene8;
    g->projected_scene6 = r->scene6;
    g->projected_flash = r->flash;
    int ok = ki_game_chicago_rooftop_scene_init(g, &s->seed);
    if (ok) {
        if (ki_projected_scene7_valid(&g->projected_scene7, 1)) {
            s->validated_game = g;
        }
        memset(s->tick_rgba, 0, 153600); /* Actual Mac resetScene clears feedbackScene. */
        chicago_rooftop_reset_monitor(s);
    }
    return ok;
}

#include "chicago_rooftop_direct.h"

/* Both screens are in the lower panorama band, which uses pan[1]. */
static bool chicago_rooftop_screen_near(const KiProjectedScreen7 *screen, int x, int y, int width,
                                        int height, int margin) {
    int top = y + screen->vertical_shift - 15;
    if (top >= 240 + margin || top + height <= -margin) {
        return false;
    }
    int left = (x - screen->pan[1]) % CHICAGO_PANORAMA_WIDTH;
    if (left < 0) {
        left += CHICAGO_PANORAMA_WIDTH;
    }
    return left < 320 + margin || left + width + margin > CHICAGO_PANORAMA_WIDTH;
}

DEFINE_RSP_UCODE(rsp_chicago_rooftop_tv);
static uint32_t tv_overlay;

enum { CHICAGO_TV_REFRESH_TICKS = 2 };

static bool chicago_rooftop_use_rsp(void) {
    if (!tv_overlay && ki_n64_rsp_overlay_slot_available()) {
        tv_overlay = rspq_overlay_register(&rsp_chicago_rooftop_tv);
    }
    return tv_overlay != 0;
}

static void chicago_rooftop_advance_monitor(KiChicagoRooftopAdapter *s) {
    unsigned next = s->monitor_live_row + CHICAGO_TV_STRIP_ROWS;
    s->monitor_live_row = next == CHICAGO_RIGHT_TV_H ? 0 : next;
}

void ki_chicago_rooftop_capture_monitor(KiChicagoRooftopAdapter *s, const KiGame *g,
                                        const uint16_t *pixels, bool fall_victim) {
    const uint32_t tick = g->simulation.tick;
    if (!ki_chicago_rooftop_full_redraw(s, g) ||
        !ki_chicago_rooftop_layer(KI_CHICAGO_ROOFTOP_BACKDROP) ||
        (g->simulation.stage_fall_ticks && !fall_victim) ||
        (s->monitor_live_valid && tick - s->monitor_live_tick < CHICAGO_TV_REFRESH_TICKS)) {
        return;
    }
    const KiProjectedScreen7 *screen = &g->projected_scene7.screen;
    if (!chicago_rooftop_screen_near(screen, CHICAGO_RIGHT_TV_X, CHICAGO_RIGHT_TV_Y,
                                     CHICAGO_RIGHT_TV_W, CHICAGO_RIGHT_TV_H, 16)) {
        return;
    }
    /* The actors already published the pre-HUD frame. The strip can run
     * alongside the deferred audio service, with a fence before the HUD. */
    uint16_t *dest = s->fast_panorama +
                     (CHICAGO_RIGHT_TV_Y + s->monitor_live_row) * CHICAGO_PANORAMA_WIDTH +
                     CHICAGO_TV_DMA_X;
    const uint16_t *source = pixels + s->monitor_live_row * CHICAGO_TV_SOURCE_ROW_STEP *
                                          (CHICAGO_TV_SOURCE_PITCH / sizeof(uint16_t));
    s->monitor_live_tick = tick;
    s->monitor_live_valid = true;
    if (!chicago_rooftop_use_rsp()) {
        const uint16_t *row = UncachedAddr(source);
        for (unsigned y = 0; y < CHICAGO_TV_STRIP_ROWS; ++y) {
            uint16_t *monitor_row =
                dest + y * CHICAGO_PANORAMA_WIDTH + CHICAGO_RIGHT_TV_X - CHICAGO_TV_DMA_X;
            for (unsigned x = 0; x < CHICAGO_RIGHT_TV_W; ++x) {
                monitor_row[x] = row[CHICAGO_TV_SOURCE_X + 5 * x] | 1;
            }
            row += CHICAGO_TV_SOURCE_ROW_STEP * (CHICAGO_TV_SOURCE_PITCH / sizeof(uint16_t));
        }
        chicago_rooftop_advance_monitor(s);
        return;
    }
    rspq_write(tv_overlay, 0, PhysicalAddr(source), PhysicalAddr(dest));
    s->monitor_syncpoint = rspq_syncpoint_new();
    s->monitor_pending = true;
    rspq_flush();
    if (g->combat.finishing.flash_draw) {
        ki_chicago_rooftop_finish_monitor(s);
    }
}

void ki_chicago_rooftop_finish_monitor(KiChicagoRooftopAdapter *s) {
    if (!s || !s->monitor_pending) {
        return;
    }
    rspq_syncpoint_wait(s->monitor_syncpoint);
    chicago_rooftop_advance_monitor(s);
    s->monitor_pending = false;
}

/* Each band of the resident panorama is already in framebuffer format. */
static void chicago_rooftop_copy_band(uint16_t *pixels, const uint16_t *source, int origin,
                                      int start, int end, int pan) {
    int first = start < 0 ? 0 : start;
    int limit = end > 240 ? 240 : end;
    if (first >= limit) {
        return;
    }
    pan %= CHICAGO_PANORAMA_WIDTH;
    if (pan < 0) {
        pan += CHICAGO_PANORAMA_WIDTH;
    }
    source += (first - origin) * CHICAGO_PANORAMA_WIDTH;
    pixels += first * 320;
    if (tv_overlay) {
        rspq_write(tv_overlay, 1, PhysicalAddr(source), PhysicalAddr(pixels), limit - first, pan);
        return;
    }
    const int available = CHICAGO_PANORAMA_WIDTH - pan;
    const int contiguous = available < 320 ? available : 320;
    for (int y = first; y < limit; ++y) {
        memcpy(pixels, source + pan, contiguous * sizeof(*pixels));
        memcpy(pixels + contiguous, source, (320 - contiguous) * sizeof(*pixels));
        pixels += 320;
        source += CHICAGO_PANORAMA_WIDTH;
    }
}

static void chicago_rooftop_black_rows(uint16_t *pixels, unsigned rows) {
    if (tv_overlay) {
        rspq_write(tv_overlay, 2, PhysicalAddr(pixels), rows);
        return;
    }
    for (unsigned i = 0; i < rows * 320; ++i) {
        pixels[i] = 1; /* Opaque RGBA5551 black, as in the RSP painter. */
    }
}

static void chicago_rooftop_panorama_rgba(KiChicagoRooftopAdapter *s, uint16_t *pixels,
                                          const KiGame *g, bool backdrop,
                                          KiChicagoRooftopActorsPrepare prepare, void *context) {
    const KiProjectedScreen7 *screen = &g->projected_scene7.screen;
    /* Direct rendering can reuse the BGR scratch plane for the remaining 76
     * panorama rows. */
    if (backdrop && !s->fast_panorama_tail_ready && screen->vertical_shift < 15 &&
        screen->vertical_shift > -301) {
        ki_rooftop_prepare_panorama(s->bgr, s->asset->bundle + s->screen.background + 240u * 1928,
                                    76);
        for (unsigned i = 0; i < 76u * 960; ++i) {
            s->bgr[i] = ki_projected_bgr_to_rgba(s->bgr[i]);
        }
        s->fast_panorama_tail_ready = true;
    }
    const bool use_rsp = chicago_rooftop_use_rsp();
    if (!use_rsp) {
        rspq_wait();
    }
    /* Publish the live monitor strip with the existing panorama cache handoff. */
    data_cache_writeback_invalidate_all();
    const int top = screen->vertical_shift - 15;
    int bottom = top + 316;
    if (!backdrop || top >= 240 || bottom <= 0) {
        chicago_rooftop_black_rows(pixels, 240);
    } else {
        if (top > 0) {
            chicago_rooftop_black_rows(pixels, top);
        }
        if (bottom < 240) {
            chicago_rooftop_black_rows(pixels + bottom * 320, 240 - bottom);
        }
        chicago_rooftop_copy_band(pixels, s->fast_panorama, top, top, top + 74, screen->pan[0]);
        chicago_rooftop_copy_band(pixels, s->fast_panorama, top, top + 74, top + 240,
                                  screen->pan[1]);
        chicago_rooftop_copy_band(pixels, s->bgr, top + 240, top + 240, bottom, screen->pan[1]);
    }
    rspq_syncpoint_t copied;
    if (use_rsp) {
        copied = rspq_syncpoint_new();
        rspq_flush();
    } else {
        data_cache_hit_writeback_invalidate(pixels, 320 * 240 * sizeof(*pixels));
    }
    if (backdrop && prepare) {
        prepare(pixels, g, context);
    }
    if (use_rsp) {
        rspq_syncpoint_wait(copied);
    }
}

static int chicago_rooftop_direct(KiChicagoRooftopAdapter *s, uint16_t *pixels, const KiGame *g,
                                  KiChicagoRooftopActorsDraw actors,
                                  KiChicagoRooftopActorsPrepare prepare, void *ctx,
                                  unsigned layers) {
    const KiProjectedScene7 *z = &g->projected_scene7;
    const bool fall = g->simulation.stage_fall_ticks != 0;
    int ok;
    RENDER_PROFILE(1, chicago_rooftop_panorama_rgba(s, pixels, g,
                                                    layers & (1u << KI_CHICAGO_ROOFTOP_BACKDROP),
                                                    prepare, ctx));
    if (layers &
        ((1u << KI_CHICAGO_ROOFTOP_SCREEN_EFFECTS) | (1u << KI_CHICAGO_ROOFTOP_SKY_GLOWS))) {
        data_cache_writeback_invalidate_all();
        RENDER_PROFILE(
            5, for (unsigned i = 0; i < 8; ++i) {
                if (!(layers & (1u << (i < 6 ? KI_CHICAGO_ROOFTOP_SCREEN_EFFECTS
                                             : KI_CHICAGO_ROOFTOP_SKY_GLOWS)))) {
                    continue;
                }
                if (!chicago_rooftop_overlay_rgba(pixels, &s->screen, &z->screen, i)) {
                    return 0;
                }
            });
        /* The geometry attach publishes the CPU overlay before RDP access. */
        if (!(layers & (1u << KI_CHICAGO_ROOFTOP_GEOMETRY))) {
            data_cache_writeback_invalidate_all();
        }
    }
    /* Draw the common actors behind the tower during the fall. */
    if (fall) {
        RENDER_PROFILE(4, ok = actors(pixels, g, 0, ctx));
        if (!ok) {
            return 0;
        }
    }
    ki_chicago_rooftop_light_phase = g->simulation.projected_motion.wobble_phase;
    if (layers & (1u << KI_CHICAGO_ROOFTOP_GEOMETRY)) {
        /* Only Chicago's fall repeats the tower walls up to nine times.
         * Projecting those layers on the CPU was slow, so we use Tiny3D
         * for the fall and keep the shared rooftop renderer for fights. */
        if (fall) {
            RENDER_PROFILE(2, ki_chicago_rooftop_painter_draw(s, pixels, g));
        } else {
            RENDER_PROFILE(2, ki_rooftop_rdp_draw(pixels, &g->simulation.projected_motion.camera,
                                                  s->materials, &s->palette7, 7, g->simulation.tick,
                                                  true));
        }
    }
    RENDER_PROFILE(4, ok = actors(pixels, g, fall ? KI_PROJECTED_ACTORS_FALL_VICTIM : 0, ctx));
    return ok;
}

void ki_chicago_rooftop_release_renderers(void) {
    ki_chicago_rooftop_painter_release();
    if (tv_overlay) {
        rspq_overlay_unregister(tv_overlay);
        tv_overlay = 0;
    }
}

bool ki_chicago_rooftop_full_redraw(const KiChicagoRooftopAdapter *s, const KiGame *g) {
    return s && s->ready == CHICAGO_ROOFTOP_READY && s->fast_panorama && g &&
           g->simulation.stage == KI1_STAGE_CHICAGO_ROOFTOP && g->projected_scene7.initialized &&
           !g->simulation.stage_fall_scene.disabled &&
           (!g->simulation.stage_fall_ticks || s->painter_ready) && ki_chicago_rooftop_rdp_fast &&
           !(ki_chicago_rooftop_layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR));
}

/* Repeated rooftop panels change only camera Y. The repeated root reads
 * projected vertices only, so its world array can hold the fixed terms. */
typedef struct {
    float cy, sy, eye_x, eye_z, eye_y_offset, focal, scale, ox, oy;
} FallProjectionTerms;

static FallProjectionTerms fall_prepare_projection(KiProjectedScene *repeat,
                                                   const KiProjectedScene *scene,
                                                   const KiLayeredCamera *camera, unsigned count) {
    const int32_t *q = camera->value;
    const float unit = 1.0f / 65536.0f;
    const float cx = ki_layered_source_cos((float)q[4] * unit),
                sx = ki_layered_source_sin((float)q[4] * unit);
    const float cy = ki_layered_source_cos((float)q[5] * unit),
                sy = ki_layered_source_sin((float)q[5] * unit);
    const float distance = (float)q[3] * unit;
    const float x = (float)q[0] * unit - (distance * sx) * cy;
    const float z = (float)q[2] * unit - (distance * cx) * cy;
    for (unsigned i = 0; i < count; ++i) {
        const float dx = scene->world[i][0] - x, dz = scene->world[i][2] - z;
        const float rz = dx * sx + dz * cx;
        repeat->world[i][0] = dx * cx - dz * sx;
        repeat->world[i][1] = rz * sy;
        repeat->world[i][2] = rz * cy;
    }
    return (FallProjectionTerms){cy,
                                 sy,
                                 x,
                                 z,
                                 distance * sy,
                                 (float)q[7] * unit,
                                 (float)q[8] * unit,
                                 (float)q[10] + 10485760.0f,
                                 (float)q[11] + 8388608.0f};
}

static inline int32_t fall_round(float value) {
#ifdef N64
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    const uint32_t magnitude = bits & 0x7fffffffu;
    /* The projection bounds fit signed 32 bits. Large floats are already
     * integral. Use hardware rounding for small normals, as in math_compat.c. */
    if (magnitude >= 0x4b000000u) {
        return (int32_t)value;
    }
    if (magnitude >= 0x00800000u) {
        float word;
        int32_t result;
        __asm__ volatile("cvt.w.s %0,%2\n\tmfc1 %1,%0" : "=&f"(word), "=r"(result) : "f"(value));
        return result;
    }
#endif
    return (int32_t)lrintf(value);
}

static void fall_project_repeat(KiProjectedScene *repeat, const FallProjectionTerms *terms,
                                const KiProjectedScene *scene, float y, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        const float dy = scene->world[i][1] - y;
        const float depth = repeat->world[i][2] - dy * terms->sy;
        repeat->projected[i][2] = 0;
        if (depth < 0.05f) {
            continue;
        }
        const float vy = repeat->world[i][1] + dy * terms->cy;
        const float size = (terms->focal / depth) * 65536.0f;
        const float px = (repeat->world[i][0] * size) * terms->scale + terms->ox;
        const float py = terms->oy - (vy * size) * terms->scale;
        if (!(fabsf(px) < 144500000.0f && fabsf(py) < 144500000.0f && size >= 0.0f &&
              size < 144500000.0f)) {
            continue;
        }
        repeat->projected[i][0] = fall_round(px);
        repeat->projected[i][1] = fall_round(py);
        repeat->projected[i][2] = fall_round(size);
    }
}

typedef struct {
    float min_y, max_y, max_depth_z;
} FallBounds;

static FallBounds fall_bounds(const KiProjectedScene *repeat, const KiProjectedScene *scene,
                              unsigned count) {
    FallBounds bounds = {scene->world[0][1], scene->world[0][1], repeat->world[0][2]};
    for (unsigned i = 1; i < count; ++i) {
        const float y = scene->world[i][1], z = repeat->world[i][2];
        if (y < bounds.min_y) {
            bounds.min_y = y;
        }
        if (y > bounds.max_y) {
            bounds.max_y = y;
        }
        if (z > bounds.max_depth_z) {
            bounds.max_depth_z = z;
        }
    }
    return bounds;
}

static bool fall_layer_behind_camera(const FallProjectionTerms *terms, const FallBounds *bounds,
                                     int32_t camera_y) {
    const float y = (float)camera_y * (1.0f / 65536.0f) + terms->eye_y_offset;
    /* The z and y contributions to depth are monotone. Use the same
     * operations and near plane as fall_project_repeat for the upper bound. */
    const float upper_y = terms->sy < 0 ? bounds->max_y : bounds->min_y;
    return bounds->max_depth_z - (upper_y - y) * terms->sy < 0.05f;
}

static bool fall_edges_pending(const KiChicagoRooftopAdapter *s) {
    /* An invisible primitive can close an edge drawn by an earlier layer
     * using retained x/y. An edge with no filled side cannot draw. */
    for (unsigned i = 0; i < s->graph->edge_count; ++i) {
        if (s->state->filled[i] && s->state->visits[i] < s->graph->edge[i].references) {
            return true;
        }
    }
    return false;
}

/* The fall scene that replaces the stage: its background, the actors and the
 * overlay. Returns 0 on failure. */
KI_ALWAYS_INLINE int chicago_rooftop_fall_scene(KiChicagoRooftopAdapter *s, uint16_t *p,
                                                const KiGame *g, KiChicagoRooftopActorsDraw actors,
                                                void *ctx, unsigned layers) {
    s->fast_panorama_tail_ready = false;
    if (!s->fall) {
        return 0;
    }
    if (!ki_feedback_region_mode && (layers & (1u << KI_CHICAGO_ROOFTOP_FALL_BACKGROUND))) {
        const KiProjectedFallScene *fall = &g->simulation.stage_fall_scene;
        const uint16_t *source = ki_fall_background_pixels(s->fall, fall);
        if (!source) {
            return 0;
        }
        if (ki_n64_bgr555_to_rgba5551(source, p)) {
            if (!actors(p, g, 0, ctx)) {
                return 0;
            }
            if ((layers & (1u << KI_CHICAGO_ROOFTOP_FALL_OVERLAY)) &&
                !ki_fall_overlay_rgba(p, s->fall, fall)) {
                return 0;
            }
            data_cache_writeback_invalidate_all();
            return 1;
        }
    }
    if (!(layers & (1u << KI_CHICAGO_ROOFTOP_FALL_BACKGROUND))) {
        memset(s->bgr, 0, 153600);
    } else if (!ki_fall_background(s->bgr, s->fall, &g->simulation.stage_fall_scene)) {
        return 0;
    }
    if (!actors(s->bgr, g, 1, ctx)) {
        return 0;
    }
    if ((layers & (1u << KI_CHICAGO_ROOFTOP_FALL_OVERLAY)) &&
        !ki_fall_overlay(s->bgr, s->fall, &g->simulation.stage_fall_scene)) {
        return 0;
    }
    if (!ki_feedback_region_mode && ki_n64_bgr555_to_rgba5551(s->bgr, p)) {
        return 1;
    }
    convert(s, p, s->bgr);
    return 1;
}

/* The previous frame's history, the backdrop and the screen overlays.
 * Returns 0 on failure. */
KI_ALWAYS_INLINE int chicago_rooftop_backdrop(KiChicagoRooftopAdapter *s, uint16_t *p,
                                              const KiGame *g, const KiProjectedScene7 *z,
                                              unsigned layers, unsigned profbase, bool monitor,
                                              bool fast) {
    if (!fast) {
#ifdef N64
        if (g->simulation.stage_fall_ticks && !ki_feedback_region_mode &&
            s->inverse == stage_decode_rsp_to_bgr) {
            /* The backdrop spans or clears rows 0 through 238. At high camera
             * offsets the arcade painter preserves only the last row of history. */
            if ((layers & (1u << KI_CHICAGO_ROOFTOP_BACKDROP)) && z->screen.vertical_shift > 254) {
                RENDER_PROFILE(profbase, ki_pack4_copy(s->bgr + 239 * 320, p + 239 * 320, 320, 1));
            }
        } else
#endif
        {
            RENDER_PROFILE(profbase, inverse(s, s->bgr, p));
        }
    }
    uint64_t prof_bg = ki_ticks();
    if (!(layers & (1u << KI_CHICAGO_ROOFTOP_BACKDROP))) {
        memset(s->bgr, 0, 153600);
    } else if (fast) {
        int shift = z->screen.vertical_shift;
        ki_rooftop_panorama(s->bgr, NULL, 240, s->asset->bundle + s->screen.background, shift - 15,
                            shift + 59, shift + 301, z->screen.pan);
    } else if (!ki_projected_screen7_feedback_background(s->bgr, &s->screen, &z->screen, 0, 0,
                                                         z->draw_feedback,
                                                         monitor && z->draw_feedback_installed)) {
        return 0;
    }
    for (unsigned i = 0; i < 8; ++i) {
        if ((layers &
             (1u << (i < 6 ? KI_CHICAGO_ROOFTOP_SCREEN_EFFECTS : KI_CHICAGO_ROOFTOP_SKY_GLOWS))) &&
            !ki_projected_screen7_overlay(s->bgr, &s->screen, &z->screen, i)) {
            return 0;
        }
    }
    ki_render_profile[profbase + 1] += ki_ticks() - prof_bg;
    return 1;
}

/* During a fall, repeat the layers above the roof down to the camera.
 * Returns 0 on failure. */
KI_ALWAYS_INLINE int chicago_rooftop_fall_repeats(KiChicagoRooftopAdapter *s,
                                                  KiProjectedScene *scene,
                                                  KiProjectedDrawView *view,
                                                  KiProjectedDrawStats *stats) {
    const KiProjectedFallParameters *fall = ki_projected_fall_parameters(KI1_STAGE_CHICAGO_ROOFTOP);
    s->repeat->point_count = scene->point_count;
    memcpy(s->repeat->projected, scene->projected, sizeof scene->projected);
    const FallProjectionTerms terms =
        fall_prepare_projection(s->repeat, scene, &s->draw_motion.camera, s->fall_point_count);
    view->clip_mode = 1;
    const int32_t final_y =
        s->draw_motion.camera.value[1] + fall->background_repeats * fall->camera_y_offset;
    int visible_repeats = fall->background_repeats;
    const FallBounds bounds = fall_bounds(s->repeat, scene, s->fall_point_count);
    int32_t y = final_y;
    /* Drop only a suffix so skipped visits never affect a later draw. */
    while (visible_repeats > 0 && fall_layer_behind_camera(&terms, &bounds, y)) {
        --visible_repeats;
        y -= fall->camera_y_offset;
    }
    view->origin[0] = terms.eye_x;
    view->origin[2] = terms.eye_z;
    int32_t camera_y = s->draw_motion.camera.value[1];
    for (int i = 0; i < fall->background_repeats; ++i) {
        if (i >= visible_repeats && !fall_edges_pending(s)) {
            break;
        }
        camera_y += fall->camera_y_offset;
        view->origin[1] = (float)camera_y * (1.0f / 65536.0f) + terms.eye_y_offset;
        fall_project_repeat(s->repeat, &terms, scene, view->origin[1], s->fall_point_count);
        if (!ki_projected_draw_root7(s->bgr, s->graph, s->state, s->repeat, view, s->materials,
                                     s->sprites, 1, stats)) {
            return 0;
        }
    }
    s->draw_motion.camera.value[1] = final_y;
    s->draw_motion.origin[0] = terms.eye_x;
    s->draw_motion.origin[1] = (float)final_y * (1.0f / 65536.0f) + terms.eye_y_offset;
    s->draw_motion.origin[2] = terms.eye_z;
    return 1;
}

static int chicago_rooftop_compose(KiChicagoRooftopAdapter *s, uint16_t *p, const KiGame *g,
                                   KiChicagoRooftopActorsDraw actors,
                                   KiChicagoRooftopActorsPrepare prepare, void *ctx, bool live) {
    if (!s || s->ready != CHICAGO_ROOFTOP_READY || !p || !g || !actors ||
        g->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP) {
        return 0;
    }
    /* Direct ordinary painting uses the adapter's bound geometry. Only
     * controls are consumed from this reducer-owned scene on this path. */
    const bool controls_only = live && s->validated_game == g && p != s->tick_rgba &&
                               !g->simulation.stage_fall_ticks && !ki_feedback_region_mode &&
                               ki_chicago_rooftop_full_redraw(s, g);
    int valid;
    RENDER_PROFILE(0, valid = controls_only
                                  ? ki_projected_scene7_controls_valid(&g->projected_scene7)
                                  : ki_projected_scene7_valid(&g->projected_scene7, 1));
    if (!valid) {
        return 0;
    }
    unsigned layers = KI_CHICAGO_ROOFTOP_ALL_LAYERS;
    // Keep the complete canonical frame for the next tick's monitor feedback.
    if (p != s->tick_rgba) {
        layers = ki_chicago_rooftop_layers;
    }
    if (s->painter_ready && (!ki_chicago_rooftop_rdp_fast || ki_feedback_region_mode ||
                             p == s->tick_rgba || (layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR)))) {
        if (!ki_projected_materials_open(s->materials, s->asset)) {
            return 0;
        }
        s->painter_ready = false;
        ki_chicago_rooftop_painter_release();
    }
    if (g->simulation.stage_fall_scene.disabled) {
        return chicago_rooftop_fall_scene(s, p, g, actors, ctx, layers);
    }
    if (g->simulation.stage_fall_ticks && p != s->tick_rgba && !ki_feedback_region_mode &&
        ki_chicago_rooftop_rdp_fast && !(layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR))) {
        ki_chicago_rooftop_painter_prepare(s);
    }
    if (p != s->tick_rgba && ki_chicago_rooftop_full_redraw(s, g)) {
        return chicago_rooftop_direct(s, p, g, actors, prepare, ctx, layers);
    }
    s->fast_panorama_tail_ready = false;
    /* A paused menu can switch out of compact mode before another game tick.
     * Rebuild original coordinates from the current camera before using them. */
    const KiProjectedScene7 *z = &g->projected_scene7;
    KiProjectedScene *scene = s->scene;
    scene->point_count = KI_CHICAGO_ROOFTOP_POINTS;
    memcpy(scene->world, z->world, sizeof z->world);
    memcpy(scene->projected, z->projected, sizeof z->projected);
    s->draw_motion = g->simulation.projected_motion;
    ki_layered_project_count(&s->draw_motion.camera, scene->world, scene->projected,
                             KI_CHICAGO_ROOFTOP_POINTS);
    if (g->simulation.stage_fall_ticks) {
        ki_projected_motion_origin(&s->draw_motion);
    }
    /* Constructor validates no sort nodes anywhere in this Chicago Rooftop graph.
     * Order/unused counters remain the original initialized bytes; begin resets
     * every live edge counter. This includes full mode0: no sort can change order,
     * so the constructor initialization stays valid until unbind/rebind. */
    s->state->edge_mode = 0;
    ki_projected_draw_begin(s->state, s->graph);
    unsigned profbase = ki_feedback_region_mode == 1 ? 8 : 0;
    bool monitor = (layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR)) != 0;
    bool fast = ki_chicago_rooftop_rdp_fast && !monitor && !g->simulation.stage_fall_ticks &&
                p != s->tick_rgba;
    if (!chicago_rooftop_backdrop(s, p, g, z, layers, profbase, monitor, fast)) {
        return 0;
    }
    if (!ki_projected_palette20(s->palette[20], g->simulation.projected_motion.wobble_phase)) {
        return 0;
    }
    KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])s->palette,
                                .palette_count = 21,
                                .palette_stride = 64,
                                .palette_sizes = sizes,
                                .palette7 = &s->palette7,
                                .palette7_phase = g->simulation.projected_motion.wobble_phase};
    memcpy(view.origin, s->draw_motion.origin, sizeof view.origin);
    KiProjectedDrawStats stats = {0};
    const bool fall = g->simulation.stage_fall_ticks != 0;
    if (fall && ki_feedback_region_mode != 1) {
        int ok;
        RENDER_PROFILE(profbase + 4, ok = actors(s->bgr, g, 1, ctx));
        if (!ok) {
            return 0;
        }
    }
    uint64_t prof_graph = ki_ticks();
    if (layers & (1u << KI_CHICAGO_ROOFTOP_GEOMETRY)) {
        if (ki_chicago_rooftop_rdp_fast && !g->simulation.stage_fall_ticks && p != s->tick_rgba) {
            ki_chicago_rooftop_light_phase = g->simulation.projected_motion.wobble_phase;
            ki_rooftop_rdp_draw(s->bgr, &s->draw_motion.camera, s->materials, &s->palette7, 7,
                                g->simulation.tick, false);
        } else {
            for (unsigned i = 0; i < 3; ++i) {
                if (!ki_projected_draw_root7(s->bgr, s->graph, s->state, scene, &view, s->materials,
                                             s->sprites, i, &stats)) {
                    return 0;
                }
            }
            if (g->simulation.stage_fall_ticks) {
                if (!chicago_rooftop_fall_repeats(s, scene, &view, &stats)) {
                    return 0;
                }
            }
        }
    }
    ki_render_profile[profbase + 2] += ki_ticks() - prof_graph;
    RENDER_PROFILE(profbase + 3, {
        if (!g->simulation.stage_fall_ticks || ki_feedback_region_mode ||
            !ki_n64_bgr555_to_rgba5551(s->bgr, p)) {
            convert(s, p, s->bgr);
        }
    });
    if (ki_feedback_region_mode == 1) {
        return 1;
    }
    int actors_ok;
    RENDER_PROFILE(profbase + 4,
                   actors_ok = actors(p, g, fall ? KI_PROJECTED_ACTORS_FALL_VICTIM : 0, ctx));
    return actors_ok;
}

int ki_chicago_rooftop_compose_with_prepare(KiChicagoRooftopAdapter *s, uint16_t *p,
                                            const KiGame *g, KiChicagoRooftopActorsDraw actors,
                                            KiChicagoRooftopActorsPrepare prepare, void *ctx) {
    return chicago_rooftop_compose(s, p, g, actors, prepare, ctx, false);
}

int ki_chicago_rooftop_compose_live(KiChicagoRooftopAdapter *s, uint16_t *p, const KiGame *g,
                                    KiChicagoRooftopActorsDraw actors,
                                    KiChicagoRooftopActorsPrepare prepare, void *ctx) {
    return chicago_rooftop_compose(s, p, g, actors, prepare, ctx, true);
}

int ki_chicago_rooftop_compose(KiChicagoRooftopAdapter *s, uint16_t *p, const KiGame *g,
                               KiChicagoRooftopActorsDraw actors, void *ctx) {
    return ki_chicago_rooftop_compose_with_prepare(s, p, g, actors, NULL, ctx);
}

int ki_chicago_rooftop_tick_begin(KiChicagoRooftopAdapter *s, const KiGame *g) {
    if (!s || s->ready != CHICAGO_ROOFTOP_READY || !g || s->pending_tick) {
        return 0;
    }
    s->before_tick = g->simulation.tick;
    s->pending_tick = 1;
    return 1;
}

int ki_chicago_rooftop_tick_end(KiChicagoRooftopAdapter *s, KiGame *g,
                                KiChicagoRooftopActorsDraw actors, void *ctx) {
    if (!s || s->ready != CHICAGO_ROOFTOP_READY || !g || !actors || !s->pending_tick ||
        g->simulation.tick != s->before_tick + 1) {
        return 0;
    }
    s->pending_tick = 0;
    if (g->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP ||
        g->simulation.stage_fall_scene.disabled) {
        return 1;
    }
    if (!(ki_chicago_rooftop_layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR))) {
        g->projected_scene7.feedback_installed = 0;
        return 1;
    }
    if (g->projected_scene7.feedback_installed &&
        g->projected_scene7.feedback_tick == g->simulation.tick) {
        return 0;
    }

    if (ki_feedback_region_requested) {
        ki_feedback_region_begin();
        int compose_ok;
        RENDER_PROFILE(16,
                       compose_ok = ki_chicago_rooftop_compose(s, s->tick_rgba, g, actors, ctx));
        if (!compose_ok) {
            ki_feedback_region_mode = 0;
            return 0;
        }
        RENDER_PROFILE(17, ki_feedback_region_finish());
        RENDER_PROFILE(18,
                       compose_ok = ki_chicago_rooftop_compose(s, s->tick_rgba, g, actors, ctx));
        if (!compose_ok) {
            ki_feedback_region_mode = 0;
            return 0;
        }
        /* Exact shared consumer accepts completed RGBA directly. No BGR sample
         * scatter is needed; future row239 is still restored from tick_rgba. */
        RENDER_PROFILE(20, ki_projected_scene7_feedback_rgba(&g->projected_scene7,
                                                             g->simulation.tick, s->tick_rgba));
        ki_feedback_region_mode = 0;
        return 1;
    }
    if (!ki_chicago_rooftop_compose(s, s->tick_rgba, g, actors, ctx)) {
        return 0;
    }
    inverse(s, s->bgr, s->tick_rgba);
    ki_projected_scene7_feedback(&g->projected_scene7, g->simulation.tick, s->bgr);
    return 1;
}
