/* Manages arena assets and dispatches drawing to the selected N64 arena renderer. */
#include "platform/n64/src/render/display/frame_color.h"
#include "arena_renderer.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/arenas/canyon/canyon_direct.h"
#include "platform/n64/src/arenas/canyon/canyon_sky.h"
#include "platform/n64/src/arenas/flat/background_controls.h"
#include "platform/n64/src/arenas/flat/packed_stage_draw.h"
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "platform/n64/src/arenas/layered/layered_object_source.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"
#include "platform/n64/src/arenas/sky_platform/sky_platform_packed.h"
#include "core/effects/hit_effects.h"
#include "core/render/fighters.h"
#include "core/render/projected_fall.h"
#include "platform/n64/src/render/display/pitched_copy.h"
#include "platform/n64/src/render/display/surface_format.h"
#include "platform/n64/src/render/fighters/fighter_runtime.h"
#include "platform/n64/src/render/hud/hud_batch.h"
#include "core/render_rows.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/diagnostics/profiling/feedback_region.h"
#include "platform/n64/src/diagnostics/profiling/render_profile.h"
#include "platform/n64/src/diagnostics/rsp_overlay_slots.h"
#include "platform/n64/src/render/effects/impact_sparks.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_layers.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <stdlib.h>
#include <string.h>

DEFINE_RSP_UCODE(rsp_warehouse_shake_rows);

static unsigned warehouse_shake_overlay;
static const KiGame *warehouse_shake_game;

static void coliseum_present(const uint16_t *source, uint16_t *output) {
    if (!ki_n64_bgr555_to_rgba5551(source, output)) {
        stage_decode_rsp_to_rgba(source, output);
    }
}

#include "special_stages.h"

const KiArenaSpec *ki_n64_arena_spec(unsigned arena) {
    const KiArenaSpec *flat = ki_arena_spec(arena);
    return flat ? flat : ki_arena_special_spec(arena);
}

static void distinct_planes(const void *a, const void *b, size_t bytes) {
    uintptr_t x = PhysicalAddr(a), y = PhysicalAddr(b), distance = x > y ? x - y : y - x;
    assertf(a && b && !(x & 7) && !(y & 7) && distance >= bytes,
            "Arena workspace aliases or misalignment");
}

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t)7;
}

static size_t align_spark_storage(size_t n) {
    return (n + KI_N64_SPARK_ALIGNMENT - 1) & ~(size_t)(KI_N64_SPARK_ALIGNMENT - 1);
}

static void bind_arena_sparks(const KiN64ArenaRenderer *r, const KiGame *g) {
    if (!ki_arena_uses_software_renderer(r->arena)) {
        if (!r->workspace->references || r->flat.cache_bytes <= 0) {
            return;
        }
        const size_t begin = align_spark_storage(r->flat.cache_bytes);
        if (begin > r->bank_capacity || r->bank_capacity - begin < KI_N64_SPARK_TEXTURE_BYTES) {
            return;
        }
        /* The backdrop finishes reading references before actor drawing.
         * A decode rebuilds the entire table before queuing another reader. */
        ki_n64_prepare_spark_texture(r->bank + begin, r->bank_capacity - begin,
                                     CachedAddr(r->workspace->references), 4800 * sizeof(uint32_t));
        if (r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
            warehouse_shake_game = g;
        }
        return;
    }

    _Static_assert(KI_N64_SPARK_TEXTURE_AXES_BYTES % KI_N64_SPARK_ALIGNMENT == 0,
                   "Spark scratch follows the aligned texture");
    const size_t begin = align_spark_storage(r->spark_bank_begin);
    const size_t bytes = KI_N64_SPARK_TEXTURE_AXES_BYTES + KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES;
    uint8_t *texture;
    if (begin <= r->spark_bank_end && bytes <= r->spark_bank_end - begin) {
        texture = r->bank + begin;
    } else if (ki_arena_is_layered(r->arena) && r->workspace->references) {
        /* Layered backdrops use the image planes and leave the flat decoder's
         * 4,800 references free for the entire fight. */
        _Static_assert(KI_N64_SPARK_TEXTURE_AXES_BYTES + KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES <=
                           4800 * sizeof(uint32_t),
                       "Layered sparks must fit in the flat reference table");
        texture = CachedAddr(r->workspace->references);
    } else {
        return;
    }
    ki_n64_prepare_spark_texture(texture, KI_N64_SPARK_TEXTURE_AXES_BYTES,
                                 texture + KI_N64_SPARK_TEXTURE_AXES_BYTES,
                                 KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES);
}

static void read_extra(const char *path, void *destination, unsigned expected) {
    int h = ki_n64_asset_open(path);
    assertf(h >= 0, "Projected asset open failed: %s", path);
    assertf(ki_n64_asset_size(h) == (int)expected, "Projected asset size changed: %s", path);
    for (unsigned at = 0; at < expected;) {
        unsigned n = expected - at;
        if (n > 16384) {
            n = 16384;
        }
        if (!ki_n64_asset_read_at(h, at, (uint8_t *)destination + at, n)) {
            ki_n64_fatal("Projected asset read failed");
        }
        at += n;
        ki_n64_audio_load_service();
    }
    ki_n64_asset_close(h);
}

#include "platform/n64/src/arenas/chicago_rooftop/residency.inc"
#include "platform/n64/src/arenas/desert_rooftop/residency.inc"
#include "platform/n64/src/arenas/castle_rooftop/residency.inc"
#include "platform/n64/src/arenas/sky_platform/residency.inc"

void ki_n64_arena_open(KiN64ArenaRenderer *r, unsigned arena, void *bank, int bytes,
                       KiStageWorkspace *w) {
    assertf(r && !r->loaded && ki_n64_arena_spec(arena), "Invalid native arena open");
    r->arena = arena;
    r->workspace = w;
    r->bank = CachedAddr(bank);
    r->spark_bank_begin = r->spark_bank_end = 0;
    if (arena == KI1_STAGE_CHICAGO_ROOFTOP) {
        open_chicago_rooftop(r, bank, bytes, w);
    } else if (arena == KI1_STAGE_DESERT_ROOFTOP) {
        open_desert_rooftop(r, bank, bytes, w);
    } else if (arena == KI1_STAGE_CASTLE_ROOFTOP) {
        open_castle_rooftop(r, bank, bytes, w);
    } else if (arena == KI1_STAGE_SKY_PLATFORM) {
        open_sky_platform(r, bank, bytes, w);
    } else if (ki_arena_is_layered(arena)) {
        assertf(w && w->image.buffer && w->interpolated.buffer,
                "Layered arena needs retained planes");
        uint16_t *bgr = CachedAddr(w->image.buffer), *scratch = CachedAddr(w->interpolated.buffer);
        distinct_planes(bgr, scratch, 76800 * 2);
        size_t layered_bytes = bytes;
        if (arena == KI1_STAGE_CANYON && bytes != KI_CANYON_ORIGINAL_BANK_BYTES) {
            /* Leave room for all four cached 320x51 scenery variants. */
            size_t scenery_end =
                ki_n64_layered_object_cache_offset(bytes) + KI_N64_LAYERED_OBJECT_CACHE_BYTES;
            size_t bank_end = r->bank_capacity & ~(size_t)15u;
            uint16_t *palette_cache = NULL;
            if (bank_end >= scenery_end && bank_end - scenery_end >= KI_CANYON_SKY_PALETTE_BYTES) {
                r->spark_bank_begin = scenery_end;
                r->spark_bank_end = bank_end - KI_CANYON_SKY_PALETTE_BYTES;
                palette_cache = (void *)(r->bank + r->spark_bank_end);
            }
            if (!(bytes >= KI_CANYON_ORIGINAL_BANK_BYTES && !((uintptr_t)bgr & 63) &&
                  ki_n64_canyon_sky_bind(r->bank, bytes, palette_cache))) {
                ki_n64_fatal("Invalid indexed Canyon sky bank");
            }
            // The common painter still uses the original non-sky asset bounds.
            layered_bytes = KI_CANYON_ORIGINAL_BANK_BYTES;
        }
        KiColiseumConvert convert = stage_decode_rsp_to_rgba;
        if (arena == KI1_STAGE_COLISEUM) {
            convert = coliseum_present;
        }
        if (!ki_coliseum_bind(&r->coliseum, CachedAddr(bank), layered_bytes, bgr, scratch,
                              convert)) {
            ki_n64_fatal("Invalid layered bank");
        }
        assertf(r->coliseum.initial.original_stage == arena, "Layered bank/arena mismatch");
        r->coliseum.inverse = stage_decode_rsp_to_bgr;
        r->coliseum_bound = true;
        memset(&r->flat, 0, sizeof r->flat);
        r->flat.cache_bytes = bytes;
    } else {
        ki_stage_init_arena_buffer_workspace(&r->flat, arena, bank, bytes,
                                             w && w->image.buffer ? w : NULL);
    }
    r->loaded = true;
}

void ki_n64_arena_retain_workspace(KiN64ArenaRenderer *r, KiStageWorkspace *w) {
    assertf(r->loaded && !ki_arena_uses_software_renderer(r->arena),
            "Only adopt the initial flat renderer");
    ki_stage_retain_workspace(&r->flat, w);
    r->workspace = w;
}

void ki_n64_arena_close(KiN64ArenaRenderer *r) {
    assertf(r->loaded, "Arena already closed");
    rspq_wait();
    ki_n64_prepare_spark_texture(NULL, 0, NULL, 0);
    if (r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
        if (warehouse_shake_overlay) {
            rspq_overlay_unregister(warehouse_shake_overlay);
            warehouse_shake_overlay = 0;
        }
        warehouse_shake_game = NULL;
    }
    ki_n64_hud_release_overlay();
    ki_n64_pitched_copy_release();
    ki_n64_frame_color_release();
    ki_n64_effect_tint_release();
    if (ki_arena_uses_software_renderer(r->arena)) {
        if (r->arena == KI1_STAGE_CASTLE_ROOFTOP) {
            ki_castle_rooftop_release_roof_block();
        }
        if (r->arena == KI1_STAGE_SKY_PLATFORM) {
            ki_sky_platform_geometry_release();
            ki_sky_platform_release_indexed_block();
        }
        if (r->arena == KI1_STAGE_CANYON) {
            ki_n64_canyon_direct_release();
            ki_n64_canyon_sky_unbind();
        }
        if (r->arena == KI1_STAGE_COLISEUM) {
            ki_n64_canyon_direct_release();
        }
        if (r->arena == KI1_STAGE_CHICAGO_ROOFTOP) {
            assertf(r->chicago_rooftop && !r->chicago_rooftop->pending_tick &&
                        !ki_feedback_region_mode,
                    "Moonlit close during pending tick");
            ki_chicago_rooftop_finish_monitor(r->chicago_rooftop);
            ki_chicago_rooftop_release_renderers();
            ki_chicago_rooftop_display_invalidate(r->chicago_rooftop_display);
            r->chicago_rooftop_display = NULL;
            ki_feedback_region_release();
            data_cache_hit_writeback_invalidate(r->bank, r->bank_capacity);
            r->chicago_rooftop = NULL;
            debugf("MOONLIT_RELEASE planner=0 pending_tick=0\n");
        }
        stage_decode_rsp_close();
        /* Relinquish every CPU-borrowed range before later flat RSP/RDP DMA.
         * Physical planes are separate allocations, never one contiguous span. */
        KiStageWorkspace *w = r->workspace;
        data_cache_hit_writeback_invalidate(CachedAddr(w->image.buffer), 76800 * 2);
        data_cache_hit_writeback_invalidate(CachedAddr(w->interpolated.buffer), 76800 * 2);
        data_cache_hit_writeback_invalidate(CachedAddr(w->half_pixels), 154112);
        data_cache_hit_writeback_invalidate(CachedAddr(w->references), 19200);
        r->coliseum.asset.bundle = NULL;
        r->projected = NULL;
        r->sky_platform = NULL;
        r->castle_rooftop = NULL;
        r->fall_view = NULL;
    } else {
        ki_stage_close(&r->flat);
    }
    r->loaded = false;
}

void ki_n64_arena_reset(KiN64ArenaRenderer *r, KiGame *g, unsigned p1, unsigned p2, unsigned cpu) {
    rspq_wait();
    ki_n64_prepare_spark_texture(NULL, 0, NULL, 0);
    if (r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
        warehouse_shake_game = NULL;
    }
    assertf(r->workspace && r->workspace->interpolated.buffer, "Reset needs retained scratch");
    if (ki_arena_is_layered(r->arena)) {
        assertf(r->coliseum_bound, "Layered reset needs validated metadata");
    }
    r->coliseum.scratch = CachedAddr(r->workspace->interpolated.buffer);
    if (ki_arena_is_projected(r->arena)) {
        assertf(r->loaded, "Projected reset requires resident binding");
        if (r->arena == KI1_STAGE_CHICAGO_ROOFTOP) {
            assertf(r->chicago_rooftop_display, "Moonlit display owner missing");
            KiGame *key = r->chicago_rooftop_display->key;
            if (!ki_chicago_rooftop_display_bind(r->chicago_rooftop_display, r->chicago_rooftop,
                                                 key, CachedAddr(r->bank), r->bank_capacity)) {
                ki_n64_fatal("Moonlit display reset bind failed");
            }
            ++r->chicago_rooftop_epoch;
            if (!r->chicago_rooftop ||
                !ki_chicago_rooftop_reset(r->chicago_rooftop, g, p1, p2, cpu)) {
                ki_n64_fatal("Moonlit reset failed");
            }
            memset(r->chicago_rooftop_frames, 0, sizeof r->chicago_rooftop_frames);
            ki_feedback_region_requested = 0;
        } else if (r->arena == KI1_STAGE_DESERT_ROOFTOP) {
            if (!r->projected || !ki_projected_reset(r->projected, g, p1, p2, cpu)) {
                ki_n64_fatal("Sunset reset failed");
            }
        } else if (r->arena == KI1_STAGE_CASTLE_ROOFTOP) {
            if (!r->castle_rooftop || !ki_castle_rooftop_reset(r->castle_rooftop, g, p1, p2, cpu)) {
                ki_n64_fatal("Storm reset failed");
            }
        } else {
            assertf(r->sky_platform, "Sky reset needs binding");
            if (r->sky_platform->mode != 1) {
                int bytes = 0;
                ki_n64_audio_pump();
                if (!(ki_n64_asset_load_into("/stage9/cache.bin", r->bank, r->bank_capacity,
                                             &bytes) &&
                      bytes == 1966592)) {
                    ki_n64_fatal("Cart64 Sky reload failed");
                }
                ki_n64_audio_pump();
                open_sky_platform(r, r->bank, 1966592, r->workspace);
            }
            if (!ki_sky_platform_reset(r->sky_platform, g, p1, p2, cpu)) {
                ki_n64_fatal("Sky reset failed");
            }
        }
    } else {
        ki_coliseum_reset_stage_fx(&r->coliseum, g, r->arena, p1, p2, cpu, ki_hit_effects_bank(),
                                   KI_FX_BYTES);
        // The reset uses the panorama plane temporarily for owner snapshots.
        if (r->arena == KI1_STAGE_CANYON) {
            ki_n64_canyon_direct_prepare(&r->coliseum, CachedAddr(r->workspace->half_pixels),
                                         154112);
        }
        if (r->arena == KI1_STAGE_COLISEUM) {
            // Leave the four moving-scenery variants at the start of the bank tail.
            size_t offset = (r->flat.cache_bytes + 63u) & ~63u;
            offset += KI_N64_LAYERED_OBJECT_CACHE_BYTES;
            assert(offset < r->bank_capacity);
            ki_n64_coliseum_direct_prepare(&r->coliseum, (uint8_t *)r->bank + offset,
                                           r->bank_capacity - offset);
        }
    }
    bind_arena_sparks(r, g);
    /* Owner snapshots consumed this plane. Recompute the flat image even when
     * the reset camera happens to equal the last cached scroll. */
    data_cache_hit_writeback_invalidate(r->coliseum.scratch, 76800 * 2);
    if (!ki_arena_uses_software_renderer(r->arena)) {
        r->flat.frame = -1;
        r->flat.scroll = -1;
    }
}

unsigned ki_n64_arena_camera_scroll(unsigned arena, int32_t camera) {
    return ki_arena_uses_software_renderer(arena) ? 0 : ki_stage_camera_scroll(arena, camera);
}

void ki_n64_arena_prepare(KiN64ArenaRenderer *r, unsigned scroll) {
    assertf(r->loaded, "Arena bank not resident");
    if (r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE && warehouse_shake_game &&
        warehouse_shake_game->simulation.shake_active && !ki_feedback_region_mode) {
        ki_n64_stage_prepare_shaking_warehouse(&r->flat, scroll);
    } else if (!ki_arena_uses_software_renderer(r->arena)) {
        ki_stage_prepare(&r->flat, scroll);
    }
}

/* RGBA16 copy cycle loads at most 4 KiB of TMEM per strip. Keep the
 * 256-wide and 64-wide columns separate so each full strip fits exactly.
 * The stock stage decoder owns the surfaces and decides when a warp is ready. */
enum { FLAT_COPY_WORDS = 2 + 2 + 6 * 30 + 2 + 6 * 8 + 2 };

static _Alignas(16) uint64_t copy_words[FLAT_COPY_WORDS];
static unsigned copy_word_count;

static void copy_word(uint32_t high, uint32_t low) {
    assert(copy_word_count < sizeof copy_words / sizeof *copy_words);
    copy_words[copy_word_count++] = (uint64_t)high << 32 | low;
}

static void copy_column(unsigned x, unsigned width, unsigned height) {
    copy_word(0xe8000000, 0);
    copy_word(0xf5100000 | ((width / 4) << 9), 0x00080200);
    for (unsigned y = 0; y < 240; y += height) {
        unsigned lines = 240 - y < height ? 240 - y : height;
        unsigned a = (x * 4 << 12) | (y * 4),
                 b = ((x + width - 1) * 4 << 12) | ((y + lines - 1) * 4);
        copy_word(0xe6000000, 0);
        copy_word(0xf4000000 | a, b);
        copy_word(0xe8000000, 0);
        copy_word(0xf2000000 | a, b);
        copy_word(0xe4000000 | b, a);
        copy_word((x * 32 << 16) | (y * 32), 0x10000400);
    }
}

static bool finish_backdrop(surface_t *fb, const KiGame *game,
                            void (*prepare)(surface_t *, const KiGame *)) {
    if (!prepare) {
        rdpq_detach_wait();
        return false;
    }
    rdpq_detach();
    rspq_flush();
    /* The setup owns its own data. Fence the backdrop before CPU drawing. */
    prepare(fb, game);
    rspq_wait();
    return true;
}

static bool copy_raw_frame(surface_t *fb, const surface_t *source, const KiGame *game,
                           void (*prepare)(surface_t *, const KiGame *)) {
    if (!copy_word_count) {
        copy_word(0xe7000000, 0);
        copy_word(0xfd100000 | 319, 0);
        copy_column(0, 256, 8);
        copy_column(256, 64, 32);
        copy_word(0xe7000000, 0);
        copy_word(0xe8000000, 0);
        assert(copy_word_count == FLAT_COPY_WORDS);
    }
    /* The previous call detached and fenced the RDP before this source
     * address can change. Do not retain a texture or framebuffer pointer. */
    copy_words[1] = ((uint64_t)(0xfd100000 | 319) << 32) | PhysicalAddr(source->buffer);
    data_cache_hit_writeback(copy_words, copy_word_count * 8);
    rdpq_attach(fb, NULL);
    rdpq_set_mode_copy(false);
    rdpq_exec(copy_words, copy_word_count * 8);
    if (prepare && game->simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE) {
        rdpq_detach();
        rdpq_fence();
        rspq_syncpoint_t backdrop_ready = rspq_syncpoint_new();
        rspq_flush();
        prepare(fb, game);
        /* The painter needs the backdrop. Fighter preparation can queue
         * independent work after this marker. */
        rspq_syncpoint_wait(backdrop_ready);
        return true;
    }
    return finish_backdrop(fb, game, prepare);
}

typedef enum {
    KI_STAGE_COPY_UNAVAILABLE,
    KI_STAGE_COPY_RDP,
    KI_STAGE_COPY_PREPARED
} KiStageCopyResult;

static KiStageCopyResult ki_stage_copy_raw(const KiStage *stage, surface_t *fb, const KiGame *game,
                                           bool (*copy)(const uint16_t *, surface_t *,
                                                        const KiGame *),
                                           void (*prepare)(surface_t *, const KiGame *)) {
    if (ki_feedback_region_mode || !ki_n64_stage_copy_source_ready(stage)) {
        return KI_STAGE_COPY_UNAVAILABLE;
    }
    const surface_t *source = (stage->scroll & 7) ? &stage->interpolated : &stage->image;
    if (!source->buffer || !fb->buffer || source->width != 320 || source->height != 240 ||
        source->stride != 640 || fb->width != 320 || fb->height != 240 || fb->stride != 640 ||
        surface_get_format(source) != FMT_RGBA16 || surface_get_format(fb) != FMT_RGBA16 ||
        (PhysicalAddr(source->buffer) & 7) || (PhysicalAddr(fb->buffer) & 63)) {
        return KI_STAGE_COPY_UNAVAILABLE;
    }
    if (copy &&
        (source == &stage->interpolated || stage->arena == KI1_STAGE_ALTAR ||
         stage->arena == KI1_STAGE_MOUNTAIN_TEMPLE) &&
        copy(source->buffer, fb, game)) {
        return KI_STAGE_COPY_PREPARED;
    }
    return copy_raw_frame(fb, source, game, prepare) ? KI_STAGE_COPY_PREPARED : KI_STAGE_COPY_RDP;
}

void ki_n64_arena_back(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g) {
    ki_n64_arena_back_with_copy(r, fb, g, NULL, NULL);
}

/* The renderer restored both clipped edges. Transfer only the visible source rows. */
static bool draw_warehouse_shake_rows(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *game,
                                      void (*prepare)(surface_t *, const KiGame *)) {
    if (!prepare || r->arena != KI1_STAGE_INDUSTRIAL_WAREHOUSE || !game->simulation.shake_active ||
        ki_feedback_region_mode || (r->flat.scroll & 7) || !ki_stage_nearest_active() ||
        !fb->buffer || KI_SURFACE_BGR(fb) || surface_get_format(fb) != FMT_RGBA16 ||
        fb->width != 320 || fb->height != 240 || fb->stride != 640 || !r->flat.image.buffer) {
        return false;
    }
    const int shift = r->flat.vertical_offset;
    if (shift <= -240 || shift >= 240) {
        return false;
    }
    const unsigned count = (240 - abs(shift)) * fb->stride;
    const uintptr_t src =
        PhysicalAddr(r->flat.image.buffer) + (shift < 0 ? -shift * fb->stride : 0);
    const uintptr_t dst = PhysicalAddr(fb->buffer) + (shift > 0 ? shift * fb->stride : 0);
    if ((src | dst) & 15) {
        return false;
    }
    if (!warehouse_shake_overlay) {
        if (!ki_n64_rsp_overlay_slot_available()) {
            return false;
        }
        warehouse_shake_overlay = rspq_overlay_register(&rsp_warehouse_shake_rows);
    }
    rspq_write(warehouse_shake_overlay, 0, src, dst, count);
    const rspq_syncpoint_t done = rspq_syncpoint_new();
    rspq_flush();
    prepare(fb, game);
    rspq_syncpoint_wait(done);
    return true;
}

bool ki_n64_arena_back_with_copy(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g,
                                 bool (*copy)(const uint16_t *, surface_t *, const KiGame *),
                                 void (*prepare)(surface_t *, const KiGame *)) {
    assertf(r->loaded && g->simulation.stage == r->arena && !ki_arena_is_projected(r->arena),
            "Arena/game mismatch or projected split draw");
    if (ki_arena_is_layered(r->arena)) {
        distinct_planes(r->coliseum.bgr, CachedAddr(fb->buffer), 76800 * 2);
        distinct_planes(r->coliseum.scratch, CachedAddr(fb->buffer), 76800 * 2);
        ki_coliseum_back(&r->coliseum, CachedAddr(fb->buffer), g);
    } else {
        r->flat.vertical_offset = (g->simulation.camera_y_q8 - 218112) / 256;
        if (draw_warehouse_shake_rows(r, fb, g, prepare)) {
            return true;
        }
        if (r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE &&
            ki_n64_stage_queue_warehouse_warp(&r->flat, fb)) {
            return finish_backdrop(fb, g, prepare);
        }
        const bool prepare_raw_copy =
            r->arena == KI1_STAGE_BOXING_GYM || r->arena == KI1_STAGE_CASTLE_INTERIOR ||
            r->arena == KI1_STAGE_CHICAGO_ALLEY || r->arena == KI1_STAGE_MOUNTAIN_TEMPLE ||
            r->arena == KI1_STAGE_TIGER_SHRINE || r->arena == KI1_STAGE_ALTAR ||
            r->arena == KI1_STAGE_SKULL_CHAMBER || r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE;
        const KiStageCopyResult result =
            ki_stage_copy_raw(&r->flat, fb, g, copy, prepare_raw_copy ? prepare : NULL);
        if (result != KI_STAGE_COPY_UNAVAILABLE) {
            return result == KI_STAGE_COPY_PREPARED;
        }
        rdpq_attach(fb, NULL);
        const bool direct_warp = ki_n64_stage_has_direct_warp(&r->flat);
        ki_stage_draw(&r->flat);
        const bool prepare_fractional =
            (r->flat.scroll & 7) &&
            (direct_warp || r->flat.vertical_offset || r->arena == KI1_STAGE_BOXING_GYM ||
             r->arena == KI1_STAGE_CHICAGO_ALLEY || r->arena == KI1_STAGE_CASTLE_ENTRANCE ||
             r->arena == KI1_STAGE_MOUNTAIN_SHRINE || r->arena == KI1_STAGE_ALTAR ||
             r->arena == KI1_STAGE_SKULL_CHAMBER || r->arena == KI1_STAGE_LAVA_BRIDGE ||
             r->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE);
        return finish_backdrop(fb, g, prepare_fractional ? prepare : NULL);
    }
    return false;
}

void ki_n64_arena_front(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g) {
    if (ki_arena_is_layered(r->arena)) {
        ki_coliseum_front(&r->coliseum, CachedAddr(fb->buffer), g);
    }
}

void ki_n64_arena_finish(KiN64ArenaRenderer *r, surface_t *fb) {
    if (r->arena != KI1_STAGE_COLISEUM && r->arena != KI1_STAGE_DESERT_ROOFTOP &&
        r->arena != KI1_STAGE_SKY_PLATFORM && r->arena != KI1_STAGE_CHICAGO_ROOFTOP) {
        return;
    }
    uint16_t *p = CachedAddr(fb->buffer);
    for (unsigned y = 0; y < 240; ++y) {
        for (unsigned x = 313; x < 320; ++x) {
            p[y * 320 + x] = 1;
        }
    }
    if (r->arena == KI1_STAGE_DESERT_ROOFTOP || r->arena == KI1_STAGE_CHICAGO_ROOFTOP ||
        r->arena == KI1_STAGE_COLISEUM) {
        data_cache_writeback_invalidate_all();
    } else {
        data_cache_hit_writeback(p, 76800 * 2);
    }
}

void ki_n64_arena_serial_profile(KiN64ArenaRenderer *r, bool enabled) {
    if (!ki_arena_uses_software_renderer(r->arena)) {
        ki_stage_set_serial_profile(&r->flat, enabled);
    }
}

static int projected_actors_on(surface_t *surface, const KiGame *g, unsigned flags,
                               KiN64ArenaRenderer *r, bool prepared,
                               KiChicagoRooftopAdapter *monitor) {
    const bool bgr = (flags & 1u) != 0;
    const bool fall_victim = (flags & KI_PROJECTED_ACTORS_FALL_VICTIM) != 0;
    uint16_t *p = surface->buffer;
    /* Existing fighter draw_begin invalidates its input. Publish dirty CPU
     * background pixels before that cache handoff, including BGR fall canvas. */
    if ((r->arena >= KI1_STAGE_CASTLE_ROOFTOP && r->arena <= KI1_STAGE_SKY_PLATFORM) && !bgr &&
        !g->simulation.stage_fall_scene.disabled) {
        data_cache_writeback_invalidate_all();
    } else {
        data_cache_hit_writeback(p, 153600);
    }
    if (fall_victim || g->simulation.stage_fall_scene.disabled) {
        if (fall_victim || g->simulation.stage_fall_scene.draw_body) {
            assertf(r->fall_view, "Missing retained fall view");
            memcpy(r->fall_view, &g->simulation, sizeof *r->fall_view);
            r->fall_view->fighters[0].shadow_hidden = r->fall_view->fighters[1].shadow_hidden =
                true;
            ki_fighters_present(g);
            ki_fighters_draw_begin(surface, r->fall_view);
            ki_fighters_draw_player(surface, r->fall_view, r->fall_view->stage_fall_player);
            ki_fighters_draw_end(surface);
        }
        if (monitor && fall_victim) {
            ki_chicago_rooftop_capture_monitor(monitor, g, p, true);
        }
        return 1;
    }
    if (!bgr && !g->simulation.stage_fall_ticks) {
        ki_n64_fighters_tint_native(surface, &g->combat.finishing,
                                    g->combat.announcer.danger_dialog);
    } else {
        ki_fighters_tint(surface, &g->combat.finishing, g->combat.announcer.danger_dialog);
    }
    if (!prepared) {
        ki_fighters_present(g);
    }
    ki_hit_effects_draw_state(surface, &g->simulation, &g->effects);
    if (monitor) {
        ki_chicago_rooftop_capture_monitor(monitor, g, p, false);
    }
    ki_fighters_finish(surface, &g->combat.finishing);
    return 1;
}

static int projected_actors(uint16_t *p, const KiGame *g, unsigned flags, void *context) {
    surface_t surface = ki_n64_cpu_surface(p, flags & 1u);
    return projected_actors_on(&surface, g, flags, context, false, NULL);
}

typedef struct {
    KiN64ArenaRenderer *arena;
    surface_t surface;
    bool prepared;
    KiChicagoRooftopAdapter *monitor;
} RooftopActors;

void ki_fighters_prepare_early(surface_t *frame, const KiGame *game);

static void prepare_rooftop_actors(uint16_t *pixels, const KiGame *game, void *context) {
    RooftopActors *actors = context;
    actors->surface = ki_n64_cpu_surface(pixels, 0);
    ki_fighters_prepare_early(&actors->surface, game);
    actors->prepared = true;
}

static int draw_rooftop_actors(uint16_t *pixels, const KiGame *game, unsigned flags,
                               void *context) {
    RooftopActors *actors = context;
    bool prepared = actors->prepared;
    if (prepared) {
        assert(flags == 0 && actors->surface.buffer == pixels);
        actors->prepared = false;
    } else {
        actors->surface = ki_n64_cpu_surface(pixels, flags & 1u);
    }
    return projected_actors_on(&actors->surface, game, flags, actors->arena, prepared,
                               actors->monitor);
}

int ki_n64_layered_actors(uint16_t *p, const KiGame *g, unsigned phase, void *context) {
    (void)context;
    surface_t surface = ki_n64_cpu_surface(p, 1);
    if (g->simulation.stage == KI1_STAGE_CANYON && !g->combat.finishing.flash_draw) {
        // Publish the background before the fighters acquire it. The final
        // conversion publishes the front layer when there is no flash.
        if (phase == 0) {
            data_cache_writeback_invalidate_all();
        }
    } else {
        data_cache_hit_writeback(p, 153600);
    }
    if (phase == 0) {
        ki_fighters_tint(&surface, &g->combat.finishing, g->combat.announcer.danger_dialog);
        ki_fighters_present(g);
        ki_hit_effects_draw_state(&surface, &g->simulation, &g->effects);
    } else {
        ki_fighters_finish(&surface, &g->combat.finishing);
    }
    return 1;
}

static bool arena_compose(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g, bool live) {
    if (ki_arena_is_layered(r->arena)) {
        assertf(r->loaded && g->simulation.stage == r->arena, "Layered scene not resident");
        distinct_planes(r->coliseum.bgr, CachedAddr(fb->buffer), 153600);
        distinct_planes(r->coliseum.scratch, CachedAddr(fb->buffer), 153600);
        if (!ki_coliseum_compose(&r->coliseum, CachedAddr(fb->buffer), g, ki_n64_layered_actors,
                                 r)) {
            ki_n64_fatal("Layered BGR composition failed");
        }
        return true;
    }
    if (!ki_arena_is_projected(r->arena)) {
        return false;
    }
    assertf(r->loaded && g->simulation.stage == r->arena, "Projected scene not resident");
    if (r->arena == KI1_STAGE_CHICAGO_ROOFTOP) {
        uint16_t *pixels = CachedAddr(fb->buffer);
        bool known = false;
        for (unsigned i = 0; i < 3; ++i) {
            known |= r->chicago_rooftop_frames[i] == pixels;
        }
        if (!known) {
            memset(pixels, 0, 153600);
            for (unsigned i = 0; i < 3; ++i) {
                if (!r->chicago_rooftop_frames[i]) {
                    r->chicago_rooftop_frames[i] = pixels;
                    break;
                }
            }
        }
        if (!ki_chicago_rooftop_display_allow(r->chicago_rooftop_display, pixels, 153600)) {
            ki_n64_fatal("Moonlit display allocation overlaps resident owners");
        }
        bool reused =
            !ki_chicago_rooftop_rdp_fast &&
            ki_chicago_rooftop_layers == KI_CHICAGO_ROOFTOP_ALL_LAYERS &&
            ki_chicago_rooftop_display_copy(r->chicago_rooftop_display, pixels, g, projected_actors,
                                            r, r->chicago_rooftop_epoch);
        if (!reused) {
            RooftopActors actors = {.arena = r, .monitor = r->chicago_rooftop};
            const bool normal_actors = !g->combat.finishing.tint &&
                                       !g->combat.finishing.tint_target &&
                                       !g->combat.finishing.flash_draw;
            const bool prepare =
                !ki_feedback_region_mode && (normal_actors || (g->simulation.stage_fall_ticks &&
                                                               r->chicago_rooftop->painter_ready));
            KiChicagoRooftopActorsPrepare before = prepare ? prepare_rooftop_actors : NULL;
            if (!r->chicago_rooftop ||
                !(live ? ki_chicago_rooftop_compose_live(r->chicago_rooftop, pixels, g,
                                                         draw_rooftop_actors, before, &actors)
                       : ki_chicago_rooftop_compose_with_prepare(r->chicago_rooftop, pixels, g,
                                                                 draw_rooftop_actors, before,
                                                                 &actors))) {
                ki_n64_fatal("Moonlit visible composition failed");
            }
        }
        if (g->simulation.tick <= 3 || g->simulation.tick % 60 == 0) {
            debugf("MOONLIT_DISPLAY tick=%lu reused=%u epoch=%llu\n",
                   (unsigned long)g->simulation.tick, reused,
                   (unsigned long long)r->chicago_rooftop_epoch);
        }
    } else if (r->arena == KI1_STAGE_DESERT_ROOFTOP) {
        if (!r->projected ||
            !ki_projected_compose(r->projected, CachedAddr(fb->buffer), g, projected_actors, r)) {
            ki_n64_fatal("Sunset composition failed");
        }
    } else if (r->arena == KI1_STAGE_CASTLE_ROOFTOP) {
        RooftopActors actors = {.arena = r};
        const bool prepare = !ki_feedback_region_mode && !g->combat.finishing.tint &&
                             !g->combat.finishing.tint_target && !g->combat.finishing.flash_draw;
        if (!r->castle_rooftop ||
            !ki_castle_rooftop_compose(r->castle_rooftop, CachedAddr(fb->buffer), g,
                                       draw_rooftop_actors, prepare ? prepare_rooftop_actors : NULL,
                                       &actors)) {
            ki_n64_fatal("Storm composition failed");
        }
    } else {
        assertf(r->sky_platform, "Sky composition needs binding");
        if (g->simulation.stage_fall_scene.disabled && r->sky_platform->mode == 1) {
            ki_sky_platform_geometry_release();
            ki_sky_platform_release_indexed_block();
            rspq_wait();
            ki_n64_prepare_spark_texture(NULL, 0, NULL, 0);
            uint64_t start = get_ticks();
            const bool indexed = r->sky_platform->fall_backdrop.palette != NULL;
            size_t capacity =
                indexed ? sizeof(KiFallAsset)
                        : offsetof(KiFallAsset, first) + r->sky_platform_cache.output_capacity;
            size_t view = align8(64 + capacity);
            assertf(view + sizeof(KiSimulation) <= r->bank_capacity,
                    "Sky fall phase capacity exceeded");
            KiFallAsset *fall = (void *)(r->bank + 64);
            bool bound =
                indexed ? ki_fall_metadata_apply(fall, &r->sky_platform_cache.metadata)
                        : ki_n64_fall_cache_decode(&r->sky_platform_cache, fall, capacity, false);
            if (!bound) {
                ki_n64_fatal("Sky fall cache expansion failed");
            }
            r->sky_platform->fall = fall;
            r->sky_platform->fall_pixels_ready = !indexed;
            r->sky_platform->mode = 2;
            r->fall_view = (void *)(r->bank + view);
            debugf("SKY_FALL_BIND decode_us=%u packet_reads=0 lossless_cache=1 bank_used=%u "
                   "capacity=%u indexed=%u\n",
                   (unsigned)TIMER_MICROS(get_ticks() - start),
                   (unsigned)(view + sizeof(KiSimulation)), r->bank_capacity, (unsigned)indexed);
        }
        if (!ki_sky_platform_compose(r->sky_platform, CachedAddr(fb->buffer), g, projected_actors,
                                     r)) {
            ki_n64_fatal("Sky composition failed");
        }
    }
    return true;
}

bool ki_n64_arena_compose(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g) {
    return arena_compose(r, fb, g, false);
}

bool ki_n64_arena_compose_live(KiN64ArenaRenderer *r, surface_t *fb, const KiGame *g) {
    return arena_compose(r, fb, g, true);
}

void ki_n64_arena_invalidate_live_scene(KiN64ArenaRenderer *r) {
    if (r->arena == KI1_STAGE_CHICAGO_ROOFTOP && r->chicago_rooftop) {
        r->chicago_rooftop->validated_game = NULL;
    }
}

#include "platform/n64/src/arenas/layered/render_panorama.h"

/* Frontend palettes/source contents are immutable for a fight; invalidate
 * explicitly when applied. Reset/close/rebind also terminate that lifetime.
 * Between full tick publication and display, main only pumps audio/records.
 * projected_actors reads Game/resident assets; LRU telemetry is executed work. */
void ki_n64_chicago_rooftop_inputs_changed(KiN64ArenaRenderer *r) {
    if (r->arena != KI1_STAGE_CHICAGO_ROOFTOP || !r->chicago_rooftop_display) {
        return;
    }
    ++r->chicago_rooftop_epoch;
    ki_chicago_rooftop_display_invalidate(r->chicago_rooftop_display);
}

void ki_n64_chicago_rooftop_tick_begin(KiN64ArenaRenderer *r, const KiGame *g) {
    if (r->arena != KI1_STAGE_CHICAGO_ROOFTOP) {
        return;
    }
    ki_chicago_rooftop_display_invalidate(r->chicago_rooftop_display);
    if (!r->loaded || !r->chicago_rooftop ||
        !ki_chicago_rooftop_tick_begin(r->chicago_rooftop, g)) {
        ki_n64_fatal("Moonlit tick begin failed");
    }
    ki_render_profile_reset();
}

void ki_n64_chicago_rooftop_tick_end(KiN64ArenaRenderer *r, KiGame *g) {
    if (r->arena != KI1_STAGE_CHICAGO_ROOFTOP) {
        return;
    }
    if (!(ki_chicago_rooftop_layers & (1u << KI_CHICAGO_ROOFTOP_MONITOR))) {
        if (!ki_chicago_rooftop_tick_end(r->chicago_rooftop, g, projected_actors, r)) {
            ki_n64_fatal("Moonlit tick failed");
        }
        return;
    }
    uint64_t start = get_ticks();
    if (!ki_chicago_rooftop_display_tick_end(r->chicago_rooftop_display, g, projected_actors, r,
                                             r->chicago_rooftop_epoch)) {
        ki_n64_fatal("Moonlit feedback tick failed");
    }
    if (!g->simulation.stage_fall_scene.disabled) {
        assertf(g->projected_scene7.feedback_installed &&
                    g->projected_scene7.feedback_tick == g->simulation.tick,
                "Moonlit feedback did not advance");
        if (g->simulation.tick <= 3 || g->simulation.tick % 60 == 0) {
            debugf(
                "MOONLIT_LAB_TICK tick=%lu feedback_tick=%u rows=%u feedback_us=%u every_tick=1\n",
                (unsigned long)g->simulation.tick, g->projected_scene7.feedback_tick,
                ki_feedback_region_rows, (unsigned)TIMER_MICROS(get_ticks() - start));
            debugf("MOONLIT_PANORAMA tick=%lu calls=%u rows=%u visible_rows=%u wrap_rows=%u "
                   "mode_rows=%u commands=%u dma_bytes=%u rejected=%u\n",
                   (unsigned long)g->simulation.tick, ki_render_panorama.calls,
                   ki_render_panorama.rows, ki_render_panorama.visible_rows,
                   ki_render_panorama.wrap_rows, ki_render_panorama.mode_rows,
                   ki_render_panorama.commands, ki_render_panorama.dma_bytes,
                   ki_render_panorama.rejected);
        }
    }
}
