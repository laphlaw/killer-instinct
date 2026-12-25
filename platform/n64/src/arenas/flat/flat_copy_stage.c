#include "packed_stage_draw.h"
static void ki_packed_warp_prepare(unsigned arena);
static void ki_packed_warp_release(void);
#include "flat_stage_load_audio.h"
#include "platform/n64/tools/background_half_domain.h"
#include "background_controls.h"
extern void stage_decode_rsp_domain_set(const uint16_t *, unsigned);
#include "flat_stage.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/render/display/surface_format.h"
#include "stage_decode_rsp.h"
#include "core/render_rows.h"
#include "core/stages.h"
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#define KI_STAGE_RAW_DYNAMIC 1
#include "stage_raw.h"
#include "packed_stage_warp_commands.h"

enum {
    STAGE_WIDTH = 320,
    STAGE_HEIGHT = 240,
    STAGE_PIXELS = 320 * 240,
    HALF_GUARD_PIXELS = 64,
    HALF_PLANE_BYTES = KI_STAGE_MEDIA_SCRATCH_BYTES
};

static uint16_t arcade_half_pixel(uint16_t left, uint16_t right) {
    unsigned a = ((left >> 11) & 31) | ((left >> 1) & 0x3E0) | ((left & 0x3E) << 9);
    unsigned b = ((right >> 11) & 31) | ((right >> 1) & 0x3E0) | ((right & 0x3E) << 9);
    unsigned average = (((a + 0x421) & 0x7BDE) + (b & 0x7BDE)) >> 1;
    return ((average & 31) << 11) | ((average & 0x3E0) << 1) | ((average >> 9) & 0x3E) | 1;
}

/* Private one-live-world metadata; no shared KiStage ABI change. */
typedef struct {
    const KiStage *owner;
    const void *bank, *image, *half;
    int list_scroll, cache_scroll, requested;
    bool ready, first;
    unsigned stable_draws;
    unsigned deferred_words;
    unsigned shifted_words;
    bool deferred_used;
    bool deferred_repeated;
    int forecast_frame, forecast_scroll;
    uint16_t forecast_first, forecast_last;
    bool forecast_valid, forecast_repeated;
} DwState;

static DwState dw;

static void warehouse_invalidate_forecast(void) {
    dw.forecast_valid = false;
}

static unsigned danger_back_level;
/* One plus the packed tint delta identifies a finisher-owned half plane. */
static unsigned finisher_back_key;
static bool danger_view_changed, danger_cache_interpolated;
static const KiStage *stage_alpha_owner;
static bool stage_keys_opaque;
static unsigned dw_enabled = 1, dw_force, dw_count[10];

static void danger_reset_cache(void) {
    danger_back_level = 0;
    finisher_back_key = 0;
    danger_cache_interpolated = false;
}

static void danger_reclaim_interpolated(void) {
    if (danger_cache_interpolated) {
        danger_reset_cache();
    }
}

static bool dw_same(const KiStage *s) {
    return dw.owner == s && dw.bank == s->cache && dw.image == s->image.buffer &&
           dw.half == s->half_pixels;
}

static void dw_bind(const KiStage *s) {
    dw = (DwState){.owner = s,
                   .bank = s->cache,
                   .image = s->image.buffer,
                   .half = s->half_pixels,
                   .list_scroll = -1,
                   .cache_scroll = -1,
                   .requested = -1,
                   .forecast_scroll = -1};
    ++dw_count[6];
}

void ki_stage_direct_force_overflow(unsigned on) {
    dw_force = on != 0;
}

void ki_stage_direct_stats(unsigned *out, unsigned n) {
    assert(n <= 10);
    memcpy(out, dw_count, n * sizeof(*out));
}

extern void nearest_stage_bank(KiStage *);
extern void nearest_stage_init(void);
extern void nearest_stage_sync(KiStage *);
extern void nearest_stage_decode(const uint16_t *, const uint32_t *, uint16_t *, uint16_t *);
extern void nearest_stage_close(void);
extern unsigned ki_stage_nearest_active(void);

static void stage_cache_load(KiStage *stage) {
    danger_reset_cache();
    memset(&dw, 0, sizeof dw);
    const KiArenaSpec *arena = ki_arena_spec(stage->arena);
    assertf(arena, "Unsupported arena");
    heap_stats_t before, after;
    sys_get_heap_stats(&before);
    uint32_t load_start = TICKS_READ();
    if (!stage->cache) {
        stage->cache = ki_n64_asset_load(arena->path, &stage->cache_bytes);
    }
    stage->metrics.load_us = TIMER_MICROS(TICKS_READ() - load_start);
    assertf(stage->cache && stage->cache_bytes >= 64, "Arena cache header is missing");
    KI_BOOT_TRACE("08H: Before bank validation", stage->cache_bytes);
    const uint32_t *header = (const uint32_t *)stage->cache;
    assertf(header[0] == 0x4B494743 && header[1] == 2 && header[2] == (unsigned)stage->cache_bytes,
            "Invalid Glacius cache version or size");
    assertf(header[3] == STAGE_WIDTH && header[4] == STAGE_HEIGHT && header[5] == 8 &&
                header[6] == arena->frames && header[11] == arena->maps && header[12] == 1200 &&
                header[13] == 2700 && header[14] == STAGE_PIXELS,
            "Invalid Glacius cache dimensions");
    assertf(header[7] + 8 * STAGE_PIXELS * 2 <= header[2] &&
                header[9] + arena->frames * 16 <= header[2] &&
                header[10] + arena->maps * 1200 <= header[2],
            "Glacius cache sections are incomplete");
    /* Validate all8keyframes once per bank load; never alter retail pixels. */
    uint64_t domain_begin = get_ticks();
    const uint16_t *domain_keys = (const uint16_t *)(stage->cache + header[7]);
    uint64_t all_alpha;
    KiN64BackgroundHalfDomain domain =
        ki_stage_load_key_domain(domain_keys, 8u * STAGE_PIXELS, &all_alpha);
    stage_alpha_owner = stage;
    stage_keys_opaque = (all_alpha & UINT64_C(0x0001000100010001)) == UINT64_C(0x0001000100010001);
    stage_decode_rsp_domain_set(domain_keys, domain.violations == 0);
    debugf("BG_HALF_DOMAIN arena=%u examined=%u violations=%u fast_command=%u scan_us=%llu\n",
           stage->arena, (unsigned)domain.examined, (unsigned)domain.violations,
           domain.violations ? 0u : 6u,
           (unsigned long long)TIMER_MICROS(get_ticks() - domain_begin));
    const uint32_t *descriptors = (const uint32_t *)(stage->cache + header[9]);
    for (unsigned i = 0; i < arena->frames; ++i) {
        const uint32_t *d = descriptors + i * 4;
        assertf(d[0] < 8 &&
                    ((d[1] == 0 && d[2] == 0) || (d[2] == 2700 && d[1] + 2700 * 4 <= header[2])),
                "Invalid Glacius frame descriptor %u", i);
    }
    nearest_stage_bank(stage);
    if (stage->workspace) {
        stage->image = stage->workspace->image;
        stage->interpolated = stage->workspace->interpolated;
        stage->half_pixels = stage->workspace->half_pixels;
        stage->references = stage->workspace->references;
    } else {
        KI_BOOT_TRACE("08I: Before image allocation", 153600);
        stage->image = surface_alloc(FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
        KI_BOOT_TRACE("08J: Before second image", 153600);
        stage->interpolated = surface_alloc(FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
        KI_BOOT_TRACE("08K: Before half plane", HALF_PLANE_BYTES);
        /* Retain the original half-plane guards, plus512bytes. While the arena
         * is closed, UI lossless full-frame decoding borrows this same allocation. */
        stage->half_pixels = memalign(64, HALF_PLANE_BYTES);
        KI_BOOT_TRACE("08L: Before reference buffer", 4800 * sizeof(uint32_t));
        stage->references = memalign(16, 4800 * sizeof(uint32_t));
    }
    assertf(stage->image.buffer && stage->interpolated.buffer && stage->half_pixels &&
                stage->references,
            "Not enough Expansion Pak RAM for Glacius stage");
    KI_BOOT_TRACE("08M: Before cache writeback", 8 * STAGE_PIXELS * sizeof(uint16_t));
    data_cache_hit_writeback(stage->cache + header[7], 8 * STAGE_PIXELS * sizeof(uint16_t));
    KI_BOOT_TRACE("08N: Before RSP init", 0);
    stage_decode_rsp_init();
    nearest_stage_init();
    KI_BOOT_TRACE("08R: RSP init returned", 0);
    ki_packed_warp_prepare(stage->arena);
    sys_get_heap_stats(&after);
    debugf("Arena cache id=%u bytes=%d heap_before=%d heap_after=%d heap_free=%d fragmented=%d\n",
           stage->arena, stage->cache_bytes, before.used, after.used, after.free, after.fragmented);
}

#include "stage_references.h"

static bool stage_copy_stored_key(const uint16_t *key, uint16_t *pixels) {
    if (!ki_stage_nearest_active() || ((PhysicalAddr(key) | PhysicalAddr(pixels)) & 15)) {
        return false;
    }
    /* The bank was published on load. Release the destination before DMA.
     * Nearest sampling only needs this image and the outer guards. */
    data_cache_writeback_invalidate_all();
    if (!stage_decode_rsp_queue_published_copy(key, pixels, NULL)) {
        return false;
    }
    rspq_flush();
    return true;
}

static void stage_decode(KiStage *stage, unsigned frame) {
    uint32_t start = TICKS_READ();
    const uint32_t *header = (const uint32_t *)stage->cache;
    const uint32_t *d = (const uint32_t *)(stage->cache + header[9]) + frame * 4;
    const uint16_t *keys = (const uint16_t *)(stage->cache + header[7]);
    const uint16_t *key = keys + d[0] * STAGE_PIXELS;
    uint16_t *pixels = CachedAddr(stage->image.buffer);
    uint16_t *half = stage->half_pixels + HALF_GUARD_PIXELS;
    uint16_t first, last;
    if (dw.forecast_valid && dw.forecast_frame == (int)frame && ki_stage_nearest_active()) {
        /* stage_prepare fenced the decoder. The old current image becomes the
         * next scratch destination. The retained workspace still owns both. */
        surface_t prior = stage->image;
        stage->image = stage->interpolated;
        stage->interpolated = prior;
        dw.image = stage->image.buffer;
        first = dw.forecast_first;
        last = dw.forecast_last;
    } else {
        if (!d[1] && stage_copy_stored_key(key, pixels)) {
            /* A descriptor without references names a complete image. */
            first = key[0];
            last = key[STAGE_PIXELS - 1];
        } else {
            stage_decode_references(stage, d);
            stage->metrics.references_us = TIMER_MICROS(TICKS_READ() - start);
            start = TICKS_READ();
            nearest_stage_decode(keys, stage->references, pixels, half);
            first = keys[stage->references[0]];
            last = keys[stage->references[4799] + 3 * STAGE_WIDTH + 3];
        }
        stage->metrics.rsp_enqueue_us = TIMER_MICROS(TICKS_READ() - start);
        if (stage->serial_profile) {
            rspq_wait();
            stage->metrics.rsp_completed_us = TIMER_MICROS(TICKS_READ() - start);
        }
    }
    warehouse_invalidate_forecast();
    ++stage->metrics.decodes;
    /* RSP decode and the following RDP warp stay queued while the CPU advances
     * animation. The next changed scroll waits before reusing these buffers. */
    uint16_t left = arcade_half_pixel(first, first), right = arcade_half_pixel(last, last);
    for (int i = 0; i < HALF_GUARD_PIXELS; ++i) {
        stage->half_pixels[i] = left;
        half[STAGE_PIXELS + i] = right;
        half[STAGE_PIXELS + HALF_GUARD_PIXELS + i] = first;
        half[STAGE_PIXELS + 2 * HALF_GUARD_PIXELS + i] = last;
    }
    stage->motion =
        frame < header[11] ? (const int8_t *)(stage->cache + header[10] + frame * 1200) : NULL;
    data_cache_hit_writeback(stage->half_pixels, HALF_GUARD_PIXELS * sizeof(uint16_t));
    data_cache_hit_writeback(half + STAGE_PIXELS, 3 * HALF_GUARD_PIXELS * sizeof(uint16_t));
}

static void stage_cache_free(KiStage *stage) {
    if (stage_alpha_owner == stage) {
        stage_alpha_owner = NULL;
    }
    danger_reset_cache();
    nearest_stage_close();
    if (dw.owner == stage) {
        memset(&dw, 0, sizeof dw);
    }
    if (stage->warp_commands) {
        rspq_block_free(stage->warp_commands);
    }
    stage->warp_commands = NULL;
    if (!stage->borrowed_cache) {
        free(stage->cache);
    }
    stage->cache = NULL;
    stage->cache_bytes = 0;
    if (!stage->workspace) {
        free(stage->references);
        free(stage->half_pixels);
    }
    stage->references = NULL;
    stage->half_pixels = NULL;
    stage->motion = NULL;
    if (stage->image.buffer) {
        data_cache_hit_invalidate(CachedAddr(stage->image.buffer), STAGE_PIXELS * sizeof(uint16_t));
        if (!stage->workspace) {
            surface_free(&stage->image);
        }
    }
    if (stage->interpolated.buffer) {
        data_cache_hit_invalidate(CachedAddr(stage->interpolated.buffer),
                                  STAGE_PIXELS * sizeof(uint16_t));
        if (!stage->workspace) {
            surface_free(&stage->interpolated);
        }
    }
    memset(&stage->image, 0, sizeof stage->image);
    memset(&stage->interpolated, 0, sizeof stage->interpolated);
}

/* KI shifts flat image addresses, so a strip can wrap into an adjacent
 * scanline. Split that strip at source-row boundaries before giving it to RDP.
 * Only addresses outside the entire image clamp to the first/last pixel. */
/* Fixed-format unscaled RGBA16 copies; each piece fits the 4 KiB TMEM. */
static void stage_copy_piece(const surface_t *source, int dx, int dy, int sx, int sy, int width,
                             int height) {
    if (stage_raw_active) {
        while (width > 0) {
            int n = width > 240 ? 240 : width;
            ki_packed_warp_piece(NULL, source, dx, dy, sx, sy, n, height);
            dx += n;
            sx += n;
            width -= n;
        }
        return;
    }
    while (width > 0) {
        int count = width > 240 ? 240 : width;
        rdpq_set_texture_image(source);
        rdpq_set_tile(TILE0, FMT_RGBA16, 0, (count * 2 + 7) & ~7, NULL);
        rdpq_load_tile(TILE0, sx, sy, sx + count, sy + height);
        rdpq_set_tile_size(TILE0, sx, sy, sx + count, sy + height);
        rdpq_texture_rectangle(TILE0, dx, dy, dx + count, dy + height, sx, sy);
        dx += count;
        sx += count;
        width -= count;
    }
}

static void stage_blit_shift(const surface_t *source, const surface_t *left, const surface_t *right,
                             int x, int y, int width, int offset) {
    int sx = x + offset, row_delta = 0;
    if (sx < 0) {
        sx += STAGE_WIDTH;
        --row_delta;
    }
    if (sx >= STAGE_WIDTH) {
        sx -= STAGE_WIDTH;
        ++row_delta;
    }
    while (width > 0) {
        int count = STAGE_WIDTH - sx;
        if (count > width) {
            count = width;
        }
        int sy = y + row_delta, dy = y, height = 8;
        if (sy < 0) {
            stage_copy_piece(left, x, dy, 0, 0, count, 1);
            ++sy;
            ++dy;
            --height;
        }
        int bottom = sy + height > STAGE_HEIGHT;
        if (bottom) {
            --height;
        }
        if (height > 0) {
            stage_copy_piece(source, x, dy, sx, sy, count, height);
        }
        if (bottom) {
            stage_copy_piece(right, x, dy + height, 0, 0, count, 1);
        }
        x += count;
        width -= count;
        sx = 0;
        ++row_delta;
    }
}

#include "packed_stage_warp.h"
extern unsigned ki_stage_nearest_available(const KiStage *stage);

typedef enum {
    STAGE_WARP_BUFFERED,
    STAGE_WARP_DIRECT,
    STAGE_WARP_SHIFTED,
} StageWarpMode;

static bool stage_interpolate_raw(KiStage *stage, unsigned fraction, StageWarpMode mode) {
    if (!stage_raw_words) {
        return false;
    }
    /* This checks the canonical flat bank independently of the sampling mode. */
    const bool direct = dw_enabled && ki_stage_nearest_available(stage);
    uint32_t raw_start = TICKS_READ();
    uint16_t *raw_half = stage->half_pixels + HALF_GUARD_PIXELS;
    surface_t raw_source = surface_make_linear(raw_half, FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
    surface_t raw_edges[4] = {
        surface_make_linear(stage->half_pixels, FMT_RGBA16, HALF_GUARD_PIXELS, 1),
        surface_make_linear(raw_half + STAGE_PIXELS, FMT_RGBA16, HALF_GUARD_PIXELS, 1),
        surface_make_linear(raw_half + STAGE_PIXELS + HALF_GUARD_PIXELS, FMT_RGBA16,
                            HALF_GUARD_PIXELS, 1),
        surface_make_linear(raw_half + STAGE_PIXELS + 2 * HALF_GUARD_PIXELS, FMT_RGBA16,
                            HALF_GUARD_PIXELS, 1)};
    stage_raw_count = stage_raw_pieces = 0;
    stage_raw_active = true;
    stage_raw_overflow = false;
    const bool packed_plan =
        ki_stage_nearest_active() &&
        ki_packed_warp_emit_view(
            stage->arena, &stage->image, &raw_edges[2], &raw_edges[3], dw.requested,
            mode == STAGE_WARP_DIRECT || stage->arena != KI1_STAGE_INDUSTRIAL_WAREHOUSE);

    if (!packed_plan && ki_stage_nearest_active()) {
        for (int y = 0; y < 30; ++y) {
            for (int x = 0; x < 40;) {
                int first = x, offset = ((stage->motion[y * 40 + x] * (int)fraction) >> 3) >> 1;
                while (++x < 40 &&
                       (((stage->motion[y * 40 + x] * (int)fraction) >> 3) >> 1) == offset) {
                }
                stage_blit_shift(&stage->image, &raw_edges[2], &raw_edges[3], first * 8, y * 8,
                                 (x - first) * 8, offset);
            }
        }
    } else if (!packed_plan) {
        for (int y = 0; y < 30; ++y) {
            for (int x = 0; x < 40;) {
                int first = x, offset = (stage->motion[y * 40 + x] * (int)fraction) >> 3;
                while (++x < 40 && ((stage->motion[y * 40 + x] * (int)fraction) >> 3) == offset) {
                }
                bool half = offset & 1;
                stage_blit_shift(half ? &raw_source : &stage->image, &raw_edges[half ? 0 : 2],
                                 &raw_edges[half ? 1 : 3], first * 8, y * 8, (x - first) * 8,
                                 offset >> 1);
            }
        }
    }
    stage_raw_emit(0xe7000000, 0);
    stage_raw_emit(0xe8000000, 0);
    stage_raw_active = false;
    if (stage_raw_count > stage_raw_max_words) {
        stage_raw_max_words = stage_raw_count;
    }
    if (dw_force && direct) {
        stage_raw_overflow = true;
    }
    if (!stage_raw_overflow) {
        data_cache_hit_writeback(stage_raw_words, stage_raw_count * 8);
        if (direct) {
            dw.ready = true;
            dw.first = true;
            dw.list_scroll = dw.requested;
            dw.cache_scroll = -1;
            /* Previous Y is a scheduling hint only. Actual draw Y remains exact. */
            if (stage->vertical_offset != 0) {
                warehouse_invalidate_forecast();
                rdpq_attach(&stage->interpolated, NULL);
                rdpq_set_mode_copy(false);
                rdpq_exec(stage_raw_words, stage_raw_count * 8);
                rdpq_detach();
                dw.cache_scroll = dw.requested;
                dw.first = false;
                ++dw_count[1];
                ++dw_count[7];
            }
        } else if (mode == STAGE_WARP_DIRECT && packed_plan) {
            /* Nearest sampling uses the outer guards only. Keep the commands
             * inside the half plane until the framebuffer is attached. */
            dw.deferred_words = stage_raw_count;
            dw.deferred_used = false;
            dw.deferred_repeated = false;
        } else if (mode == STAGE_WARP_SHIFTED && ki_stage_nearest_active() &&
                   (packed_plan ||
                    stage_raw_count ==
                        stage_raw_pieces * (WARP_LOAD_WORDS + WARP_RECT_WORDS) + 2) &&
                   stage_raw_words == (uint64_t *)(stage->half_pixels + HALF_GUARD_PIXELS)) {
            /* Keep the unshifted packets in the half plane for a clipped draw at the current Y. */
            dw.shifted_words = stage_raw_count;
            dw.cache_scroll = -1;
            dw.ready = false;
            dw.first = true;
        } else {
            warehouse_invalidate_forecast();
            rdpq_attach(&stage->interpolated, NULL);
            rdpq_set_mode_copy(false);
            rdpq_exec(stage_raw_words, stage_raw_count * 8);
            rdpq_detach();
            dw.cache_scroll = dw.requested;
            dw.ready = false;
        }
        stage->metrics.warp_cpu_us = TIMER_MICROS(TICKS_READ() - raw_start);
        raw_start = TICKS_READ();
        if (stage->serial_profile) {
            rspq_wait();
            stage->metrics.warp_completed_us = TIMER_MICROS(TICKS_READ() - raw_start);
        }
        ++stage->metrics.warps;
        ++stage_raw_calls;
        if (stage_raw_calls == 1 || stage_raw_calls == 300) {
            debugf("STAGE_RAW_ACTIVE calls=%u pieces=%u bytes=%u fallback=%u resident=%u\n",
                   stage_raw_calls, stage_raw_pieces, stage_raw_count * 8, stage_raw_fallbacks,
                   (unsigned)sizeof stage_raw_words);
        }
        return true;
    }
    ++stage_raw_fallbacks;
    if (direct) {
        ++dw_count[5];
        dw.ready = false;
        dw.first = false;
    }
    return false;
}

static void stage_interpolate(KiStage *stage, unsigned fraction, StageWarpMode mode) {
    if (ki_n64_bg_controls_get(KI_BG_RAW) &&
        stage_interpolate_raw(stage, fraction, STAGE_WARP_BUFFERED)) {
        return;
    }
    if (!stage_raw_words && ki_n64_bg_controls_error() && !dw_force &&
        ki_n64_bg_controls_get(KI_BG_DIRECT) && ki_stage_nearest_active() && stage->half_pixels) {
        /* Nearest whole-pixel sampling leaves the half-image interior free for warp commands. */
        _Static_assert(KI_STAGE_RAW_WORDS * 8 <= STAGE_PIXELS * 2, "Raw warp fits half plane");
        assert(!dw_enabled);
        stage_raw_words = (uint64_t *)(stage->half_pixels + HALF_GUARD_PIXELS);
        bool emitted = stage_interpolate_raw(stage, fraction, mode);
        stage_raw_words = NULL;
        if (emitted) {
            return;
        }
    }
    uint16_t *half = stage->half_pixels + HALF_GUARD_PIXELS;
    surface_t half_source = surface_make_linear(half, FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
    surface_t edges[4] = {
        surface_make_linear(stage->half_pixels, FMT_RGBA16, HALF_GUARD_PIXELS, 1),
        surface_make_linear(half + STAGE_PIXELS, FMT_RGBA16, HALF_GUARD_PIXELS, 1),
        surface_make_linear(half + STAGE_PIXELS + HALF_GUARD_PIXELS, FMT_RGBA16, HALF_GUARD_PIXELS,
                            1),
        surface_make_linear(half + STAGE_PIXELS + 2 * HALF_GUARD_PIXELS, FMT_RGBA16,
                            HALF_GUARD_PIXELS, 1),
    };
    /* update (or the verification loop) already finished the previous block.
     * Recording avoids filling the tiny live queue while RSP decodes the stage;
     * attach/detach addresses are stable, and flush is ignored during recording. */
    uint32_t start = TICKS_READ();
    rspq_wait(); /* Keep the bounded live fallback that avoids Industrial Warehouse OOM. */
    warehouse_invalidate_forecast();
    rdpq_attach(&stage->interpolated, NULL);
    rdpq_set_mode_copy(false);
    for (int ty = 0; ty < 30; ++ty) {
        for (int tx = 0; tx < 40;) {
            int first = tx, half_offset = (stage->motion[ty * 40 + tx] * (int)fraction) >> 3;
            if (ki_stage_nearest_active()) {
                int pixel = half_offset >> 1;
                while (++tx < 40 &&
                       (((stage->motion[ty * 40 + tx] * (int)fraction) >> 3) >> 1) == pixel) {
                }
                stage_blit_shift(&stage->image, &edges[2], &edges[3], first * 8, ty * 8,
                                 (tx - first) * 8, pixel);
            } else {
                while (++tx < 40 &&
                       ((stage->motion[ty * 40 + tx] * (int)fraction) >> 3) == half_offset) {
                }
                bool is_half = half_offset & 1;
                stage_blit_shift(is_half ? &half_source : &stage->image, &edges[is_half ? 0 : 2],
                                 &edges[is_half ? 1 : 3], first * 8, ty * 8, (tx - first) * 8,
                                 half_offset >> 1);
            }
        }
    }
    /* Compose once per changed scroll. Normal rendering remains one full-screen
     * blit, and idle frames do not replay hundreds of small texture commands. */
    rdpq_detach();
    rspq_flush();
    stage->metrics.warp_cpu_us = TIMER_MICROS(TICKS_READ() - start);
    start = TICKS_READ();
    /* Live fallback has already submitted its commands. */
    if (stage->serial_profile) {
        rspq_wait();
        stage->metrics.warp_completed_us = TIMER_MICROS(TICKS_READ() - start);
    }
    ++stage->metrics.warps;
    dw.cache_scroll = dw.requested;
    dw.ready = false;
}

void ki_stage_init_arena(KiStage *stage, unsigned arena) {
    assertf(ki_arena_spec(arena), "Unsupported arena");
    memset(stage, 0, sizeof(*stage));
    stage->arena = arena;
    stage->frame = stage->scroll = -1;
    stage_cache_load(stage);
}

void ki_stage_retain_workspace(KiStage *stage, KiStageWorkspace *workspace) {
    assertf(stage && workspace && !stage->workspace && !workspace->image.buffer &&
                stage->image.buffer && stage->interpolated.buffer && stage->half_pixels &&
                stage->references,
            "Invalid workspace adoption");
    workspace->image = stage->image;
    workspace->interpolated = stage->interpolated;
    workspace->half_pixels = stage->half_pixels;
    workspace->references = stage->references;
    stage->workspace = workspace;
}

void ki_stage_init_arena_buffer_workspace(KiStage *stage, unsigned arena, void *bank, int bytes,
                                          KiStageWorkspace *workspace) {
    assertf(ki_arena_spec(arena) && bank && bytes >= 64, "Invalid borrowed arena bank");
    assertf(!workspace || (workspace->image.buffer && workspace->interpolated.buffer &&
                           workspace->half_pixels && workspace->references),
            "Incomplete retained workspace");
    memset(stage, 0, sizeof *stage);
    stage->arena = arena;
    stage->frame = stage->scroll = -1;
    stage->workspace = workspace;
    stage->cache = bank;
    stage->cache_bytes = bytes;
    stage->borrowed_cache = true;
    stage_cache_load(stage);
}

void ki_stage_init_arena_buffer(KiStage *stage, unsigned arena, void *bank, int bytes) {
    ki_stage_init_arena_buffer_workspace(stage, arena, bank, bytes, NULL);
}

void ki_stage_init(KiStage *stage) {
    ki_stage_init_arena(stage, KI1_STAGE_MOUNTAIN_TEMPLE);
}

unsigned ki_stage_camera_scroll(unsigned arena, int32_t camera_x_q8) {
    assertf(ki_arena_spec(arena), "Unsupported arena");
    return ki_arena_scroll(ki_arena_spec(arena), camera_x_q8);
}

void ki_stage_set_serial_profile(KiStage *stage, bool enabled) {
    rspq_wait();
    stage->serial_profile = enabled;
}

static uint8_t *bg_raw_allocation;

bool ki_n64_bg_controls_raw_allocated(void) {
    return stage_raw_words != NULL;
}

bool ki_n64_bg_raw_storage(unsigned on) {
    if (on) {
        if (stage_raw_words) {
            return true;
        }
        uint8_t *p = memalign(64, KI_STAGE_RAW_WORDS * 8 + 128);
        if (!p) {
            return false;
        }
        memset(p, 0xa9, 64);
        memset(p + 64 + KI_STAGE_RAW_WORDS * 8, 0xa9, 64);
        data_cache_hit_writeback(p, 64);
        data_cache_hit_writeback(p + 64 + KI_STAGE_RAW_WORDS * 8, 64);
        bg_raw_allocation = p;
        stage_raw_words = (uint64_t *)(p + 64);
        return true;
    }
    if (!bg_raw_allocation) {
        return true;
    }
    rdpq_sync_full(NULL, NULL);
    rspq_wait();
    for (unsigned i = 0; i < 64; ++i) {
        assert(bg_raw_allocation[i] == 0xa9 &&
               bg_raw_allocation[64 + KI_STAGE_RAW_WORDS * 8 + i] == 0xa9);
    }
    free(bg_raw_allocation);
    bg_raw_allocation = NULL;
    stage_raw_words = NULL;
    memset(&dw, 0, sizeof dw);
    return true;
}

static const KiStage *bg_control_owner;
static unsigned bg_control_seen;

static void bg_control_sync(KiStage *s) {
    if (ki_n64_bg_controls_get(KI_BG_RAW) && !stage_raw_words) {
        (void)ki_n64_bg_controls_try_set(KI_BG_RAW, 1);
    }
    unsigned e = ki_n64_bg_controls_epoch();
    if (bg_control_owner == s && bg_control_seen == e) {
        return;
    }
    rspq_wait();
    memset(&dw, 0, sizeof dw);
    s->frame = s->scroll = -1;
    dw_enabled = ki_n64_bg_controls_get(KI_BG_RAW) && ki_n64_bg_controls_get(KI_BG_DIRECT);
    bg_control_owner = s;
    bg_control_seen = e;
}

static bool warehouse_warp_pending(const KiStage *stage) {
    return dw.deferred_words && dw_same(stage) && dw.requested == stage->scroll;
}

static void warehouse_warp_execute(const KiStage *stage) {
    rdpq_set_mode_copy(false);
    rdpq_exec(stage->half_pixels + HALF_GUARD_PIXELS, dw.deferred_words * 8);
}

static void warehouse_warp_materialize(const KiStage *stage) {
    if (warehouse_warp_pending(stage)) {
        danger_reclaim_interpolated();
        warehouse_invalidate_forecast();
        rdpq_attach(&stage->interpolated, NULL);
        warehouse_warp_execute(stage);
        rdpq_detach();
        dw.cache_scroll = stage->scroll;
        dw.deferred_words = 0;
    }
}

static void stage_prepare(KiStage *stage, unsigned scroll, StageWarpMode mode) {
    bg_control_sync(stage);
    nearest_stage_sync(stage);
    const KiArenaSpec *arena = ki_arena_spec(stage->arena);
    assertf(arena, "Unsupported arena");
    scroll = ki_arena_normalize(arena, scroll);
    stage->metrics.references_us = stage->metrics.rsp_enqueue_us = 0;
    stage->metrics.rsp_completed_us = stage->metrics.warp_cpu_us = 0;
    stage->metrics.warp_completed_us = stage->metrics.prior_gpu_wait_us = 0;
    bool owned = dw_same(stage) && stage->frame >= 0 && stage->scroll >= 0;
    danger_view_changed = !owned || stage->scroll != (int)scroll;
    if (mode != STAGE_WARP_DIRECT) {
        warehouse_invalidate_forecast();
        dw.forecast_scroll = -1;
    }
    if (stage->scroll == (int)scroll && owned) {
        if (mode != STAGE_WARP_DIRECT) {
            warehouse_warp_materialize(stage);
        }
        return;
    }
    danger_reset_cache();
    uint32_t start = TICKS_READ();
    rspq_wait();
    stage->metrics.prior_gpu_wait_us = TIMER_MICROS(TICKS_READ() - start);
    if (!owned) {
        dw_bind(stage);
    }
    /* The previous warp has finished reading the scratch plane. A new view
     * may replace both the commands and their decoded image. */
    dw.deferred_words = dw.shifted_words = 0;
    dw.requested = (int)scroll;
    dw.ready = false;
    dw.first = false;
    dw.cache_scroll = -1;
    dw.stable_draws = 0;
    int frame = scroll / 8;
    if (stage->frame != frame) {
        stage_decode(stage, frame);
    }
    if (scroll & 7) {
        stage_interpolate(stage, scroll & 7, mode);
    }
    stage->frame = frame;
    stage->scroll = scroll;
}

void ki_stage_prepare(KiStage *stage, unsigned scroll) {
    /* Exact nearest-sampled strips can draw directly whether they came from
     * a ROM table or were generated from the camera motion. */
    const bool direct = stage->arena != KI1_STAGE_INDUSTRIAL_WAREHOUSE && !stage->serial_profile;
    stage_prepare(stage, scroll, direct ? STAGE_WARP_SHIFTED : STAGE_WARP_BUFFERED);
}

void ki_n64_stage_prepare_warehouse(KiStage *stage, unsigned scroll) {
    assert(stage->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE);
    stage_prepare(stage, scroll, stage->serial_profile ? STAGE_WARP_BUFFERED : STAGE_WARP_DIRECT);
}

void ki_n64_stage_prepare_shaking_warehouse(KiStage *stage, unsigned scroll) {
    assert(stage->arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE);
    stage_prepare(stage, scroll, stage->serial_profile ? STAGE_WARP_BUFFERED : STAGE_WARP_SHIFTED);
}

bool ki_n64_stage_queue_warehouse_warp(KiStage *stage, surface_t *fb) {
    if (!warehouse_warp_pending(stage)) {
        return false;
    }
    const bool repeated = dw.deferred_used;
    if ((repeated && (!dw.forecast_valid || dw.deferred_repeated)) || stage->vertical_offset ||
        ki_feedback_region_mode || !ki_stage_nearest_active() || !fb->buffer ||
        KI_SURFACE_BGR(fb) || surface_get_format(fb) != FMT_RGBA16 || fb->width != STAGE_WIDTH ||
        fb->height != STAGE_HEIGHT || fb->stride != STAGE_WIDTH * sizeof(uint16_t) ||
        (PhysicalAddr(fb->buffer) & 63)) {
        warehouse_warp_materialize(stage);
        return false;
    }
    rdpq_attach(fb, NULL);
    warehouse_warp_execute(stage);
    dw.deferred_repeated = repeated;
    dw.deferred_used = true;
    return true;
}

void ki_n64_stage_forecast_warehouse(KiStage *stage, bool eligible) {
    if (stage->arena != KI1_STAGE_INDUSTRIAL_WAREHOUSE || !dw_same(stage)) {
        return;
    }
    const int scroll = stage->scroll;
    const int previous = dw.forecast_scroll;
    const bool free_plane = !(scroll & 7) || (warehouse_warp_pending(stage) && dw.deferred_used);
    if (!eligible || !ki_stage_nearest_active() || stage->serial_profile || stage->frame < 0 ||
        scroll < 0 || !free_plane) {
        warehouse_invalidate_forecast();
        dw.forecast_scroll = -1;
        dw.forecast_repeated = false;
        return;
    }
    dw.forecast_scroll = scroll;
    if (previous < 0) {
        return;
    }
    if (scroll == previous) {
        if (dw.forecast_repeated) {
            warehouse_invalidate_forecast();
        }
        dw.forecast_repeated = true;
        return;
    }
    dw.forecast_repeated = false;
    const int direction = scroll > previous ? 1 : -1;
    const int next = stage->frame + direction;
    const unsigned remaining = direction > 0 ? 8 - (scroll & 7) : 1 + (scroll & 7);
    const uint32_t *header = (const uint32_t *)stage->cache;
    if (dw.forecast_valid && dw.forecast_frame == next) {
        return;
    }
    warehouse_invalidate_forecast();
    if (remaining > 5 || next < 0 || next >= (int)header[6]) {
        return;
    }

    /* The world pass has fenced its framebuffer work. Wait before replacing
     * the shared references, which are decoder input until the queue retires. */
    rspq_wait();
    const uint32_t *descriptor = (const uint32_t *)(stage->cache + header[9]) + next * 4;
    const uint16_t *keys = (const uint16_t *)(stage->cache + header[7]);
    stage_decode_references(stage, descriptor);
    dw.forecast_first = keys[stage->references[0]];
    dw.forecast_last = keys[stage->references[4799] + 3 * STAGE_WIDTH + 3];
    danger_reclaim_interpolated();
    nearest_stage_decode(keys, stage->references, CachedAddr(stage->interpolated.buffer),
                         stage->half_pixels + HALF_GUARD_PIXELS);
    finisher_back_key = 0;
    dw.forecast_frame = next;
    dw.forecast_valid = true;
}

bool ki_n64_stage_has_direct_warp(const KiStage *stage) {
    return dw.shifted_words && dw_same(stage) && dw.requested == stage->scroll;
}

static bool draw_shifted_warp(const KiStage *stage) {
    if (!ki_n64_stage_has_direct_warp(stage)) {
        return false;
    }
    uint16_t *words = stage->half_pixels + HALF_GUARD_PIXELS;
    const int shift = stage->vertical_offset;
    const surface_t *target = rdpq_get_attached();
    const bool compatible = target && !ki_feedback_region_mode && !KI_SURFACE_BGR(target) &&
                            surface_get_format(target) == FMT_RGBA16 &&
                            target->width == STAGE_WIDTH && target->height == STAGE_HEIGHT &&
                            target->stride == STAGE_WIDTH * sizeof(uint16_t);
    if (!shift && compatible && dw.first && stage->arena != KI1_STAGE_INDUSTRIAL_WAREHOUSE &&
        PhysicalAddr(target->buffer) != PhysicalAddr(words)) {
        rdpq_exec(words, dw.shifted_words * 8);
        dw.first = false;
        return true;
    }
    if (shift && shift > -STAGE_HEIGHT && shift < STAGE_HEIGHT && compatible) {
        surface_t shifted = *target;
        shifted.buffer = (void *)((uintptr_t)target->buffer + (intptr_t)shift * target->stride);
        rdpq_set_color_image(&shifted);
        rdpq_set_scissor(0, shift < 0 ? -shift : 0, STAGE_WIDTH,
                         shift > 0 ? STAGE_HEIGHT - shift : STAGE_HEIGHT);
        rdpq_exec(words, dw.shifted_words * 8);
        rdpq_set_color_image(target);
        rdpq_set_scissor(0, 0, STAGE_WIDTH, STAGE_HEIGHT);
        return true;
    }
    warehouse_invalidate_forecast();
    danger_reclaim_interpolated();
    rdpq_attach(&stage->interpolated, NULL);
    rdpq_set_mode_copy(false);
    rdpq_exec(words, dw.shifted_words * 8);
    rdpq_detach();
    dw.cache_scroll = stage->scroll;
    dw.shifted_words = 0;
    return false;
}

void ki_stage_draw(const KiStage *stage) {
    warehouse_warp_materialize(stage);
    rdpq_set_mode_copy(false);
    if (draw_shifted_warp(stage)) {
        return;
    }
    if (dw_enabled && (stage->scroll & 7) && dw_same(stage) && dw.ready &&
        dw.list_scroll == stage->scroll) {
        if (stage->vertical_offset == 0 && (dw.first || dw.cache_scroll != stage->scroll)) {
            if (!dw.first) {
                ++dw_count[8];
            }
            rdpq_exec(stage_raw_words, stage_raw_count * 8);
            dw.first = false;
            ++dw_count[0];
            return;
        }
        if (stage->vertical_offset) {
            ++dw_count[4];
        }
        if (dw.cache_scroll != stage->scroll) {
            /* Nested attach restores the caller's persistent framebuffer pointer;
             * no local surface address escapes into SDK attachment state. */
            warehouse_invalidate_forecast();
            danger_reclaim_interpolated();
            rdpq_attach(&stage->interpolated, NULL);
            rdpq_set_mode_copy(false);
            rdpq_exec(stage_raw_words, stage_raw_count * 8);
            rdpq_detach();
            dw.cache_scroll = stage->scroll;
            dw.first = false;
            ++dw_count[1];
        }
        ++dw_count[2];
    } else if (!(stage->scroll & 7)) {
        ++dw_count[3];
    }
    /* Original 0x8800cda0 adds signed shake byte * 640 to the framebuffer
     * destination. Uncovered scanlines retain that framebuffer's prior contents. */
    rdpq_tex_blit((stage->scroll & 7) ? &stage->interpolated : &stage->image, 0,
                  stage->vertical_offset, NULL);
}

void ki_stage_close(KiStage *stage) {
    ki_packed_warp_release();
    stage_cache_free(stage);
}

#include "core/render/fighters.h"

bool ki_n64_danger_tint_to(const uint16_t *, uint16_t *, unsigned);
static unsigned danger_back_hits, danger_back_misses, danger_direct_misses;

unsigned ki_stage_danger_direct_misses(void) {
    return danger_direct_misses;
}

void ki_stage_danger_back_stats(unsigned out[2]) {
    out[0] = danger_back_hits;
    out[1] = danger_back_misses;
}

bool ki_n64_danger_tint_queue(const uint16_t *, uint16_t *, unsigned);
static unsigned danger_prefetched;

unsigned ki_stage_danger_prefetched(void) {
    return danger_prefetched;
}

void ki_stage_danger_prefetch(KiStage *stage, unsigned scroll, int vertical_offset,
                              unsigned danger) {
    if (!danger || vertical_offset || ki_feedback_region_mode || !ki_stage_nearest_active() ||
        !dw_same(stage) || stage->frame < 0 || stage->scroll != (int)scroll ||
        !stage->half_pixels) {
        return;
    }
    unsigned level = danger & 63;
    if (level >= 32) {
        level ^= 63;
    }
    level >>= 2;
    if (!level || danger_back_level == level) {
        return;
    }
    bool fractional = stage->scroll & 7;
    if (fractional && dw.cache_scroll != stage->scroll) {
        return;
    }

    uint16_t *pixels = stage->half_pixels + HALF_GUARD_PIXELS;
    if (PhysicalAddr(pixels) & 63) {
        return;
    }
    const surface_t *source = fractional ? &stage->interpolated : &stage->image;
    /* Previous frame publication has completed its stage draw. Preserve
     * that guarantee when background preparation used an RDP warp. */
    rdpq_sync_full(NULL, NULL);
    rspq_wait();
    if (ki_n64_danger_tint_queue(source->buffer, pixels, level)) {
        danger_back_level = level;
        finisher_back_key = 0;
        danger_cache_interpolated = false;
        ++danger_prefetched;
    }
}

/* The copy cycle uses an inclusive far edge and a horizontal texture step
 * four times the one-cycle step. Source loads, wrap pieces and guards are
 * identical. Validate the packet before changing it, then undo the changes
 * once the RDP has finished reading it. */
static bool danger_warp_rectangles(uint64_t *commands, unsigned words, bool tint) {
    const uint32_t source_step = tint ? 0x10000400 : 0x04000400;
    const unsigned edge = tint ? 4 : 0;
    unsigned rectangles = 0;
    for (unsigned i = 0; i < words; ++i) {
        const uint64_t word = commands[i];
        if (word >> 56 == 0xe4) {
            const unsigned left = (word >> 12) & 0xfff, top = word & 0xfff;
            const unsigned right = (word >> 44) & 0xfff, bottom = (word >> 32) & 0xfff;
            if (++i == words || (uint32_t)commands[i] != source_step ||
                ((left | top | right | bottom) & 3) || left + 4 > right + edge ||
                top + 4 > bottom + edge || right + edge > STAGE_WIDTH * 4 ||
                bottom + edge > STAGE_HEIGHT * 4) {
                return false;
            }
            ++rectangles;
        }
    }
    if (!rectangles) {
        return false;
    }
    const uint64_t far_edge = UINT64_C(0x0000400400000000);
    for (unsigned i = 0; i < words; ++i) {
        if (commands[i] >> 56 == 0xe4) {
            commands[i] = tint ? commands[i] + far_edge : commands[i] - far_edge;
            ++i;
            commands[i] =
                (commands[i] & UINT64_C(0xffffffff00000000)) | (tint ? 0x04000400 : 0x10000400);
        }
    }
    data_cache_hit_writeback(commands, words * sizeof(*commands));
    return true;
}

static bool danger_draw_cache(KiStage *stage, const surface_t *fb, surface_t *cached,
                              unsigned level, const KiGame *game) {
    const KiFinishingState *finish = &game->combat.finishing;
    if ((!danger_view_changed && !danger_cache_interpolated) || stage_alpha_owner != stage ||
        !stage_keys_opaque || dw.forecast_valid || dw.deferred_words || stage->serial_profile ||
        game->simulation.stage_fall_ticks || game->simulation.stage_fall_scene.disabled ||
        finish->type || finish->scene.phase || finish->flash_draw || KI_SURFACE_BGR(fb) ||
        surface_get_format(fb) != FMT_RGBA16 || fb->width != STAGE_WIDTH ||
        fb->height != STAGE_HEIGHT || fb->stride != STAGE_WIDTH * sizeof(uint16_t) ||
        (PhysicalAddr(fb->buffer) & 63)) {
        return false;
    }

    const bool fractional = stage->scroll & 7;
    const bool materialized = !fractional || dw.cache_scroll == stage->scroll;
    const surface_t *source = fractional ? &stage->interpolated : &stage->image;
    const uintptr_t source_addr = PhysicalAddr(source->buffer);
    if (!source_addr || (source_addr & 15) || source_addr == PhysicalAddr(cached->buffer)) {
        return false;
    }
    surface_t destination = *cached;
    uint64_t *commands = NULL;
    unsigned words = 0;
    if (!materialized) {
        if (!dw.first) {
            return false;
        }
        if (dw.shifted_words) {
            commands = (uint64_t *)(stage->half_pixels + HALF_GUARD_PIXELS);
            words = dw.shifted_words;
        } else if (dw.ready && dw.list_scroll == stage->scroll) {
            commands = stage_raw_words;
            words = stage_raw_count;
        }
        const uintptr_t packet = PhysicalAddr(commands);
        if (!packet || (packet & 7) || words > KI_STAGE_RAW_WORDS ||
            (packet < source_addr + STAGE_PIXELS * sizeof(uint16_t) &&
             packet + words * sizeof(*commands) > source_addr) ||
            !danger_warp_rectangles(commands, words, true)) {
            return false;
        }
        /* The half plane may own the live warp commands. A tinted draw in the
         * interpolation plane leaves the untinted packet intact for reuse. */
        destination = stage->interpolated;
    }

    rdpq_attach(&destination, NULL);
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_set_env_color(RGBA32(0, level * 8, level * 8, 255));
    rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, ENV, PRIM_ALPHA, 0), (0, 0, 0, 1)));
    if (commands) {
        rdpq_exec(commands, words * sizeof(*commands));
    } else {
        rdpq_tex_blit(source, 0, 0, NULL);
    }
    rdpq_mode_pop();
    rdpq_detach_wait();
    if (commands) {
        const bool restored = danger_warp_rectangles(commands, words, false);
        assertf(restored, "Could not restore the nearest-stage warp packet");
        (void)restored;
    }
    danger_cache_interpolated = commands != NULL;
    *cached = destination;
    return true;
}

bool ki_stage_danger_back(KiStage *stage, surface_t *fb, int vertical_offset, unsigned danger,
                          const KiGame *game,
                          bool (*copy)(const uint16_t *, surface_t *, const KiGame *),
                          void (*prepare)(surface_t *, const KiGame *), bool *fighters_prepared) {
    if (vertical_offset || !danger || ki_feedback_region_mode || !ki_stage_nearest_active() ||
        !dw_same(stage) || stage->frame < 0 || stage->scroll < 0 || !stage->half_pixels) {
        return false;
    }

    unsigned level = danger & 63;
    if (level >= 32) {
        level ^= 63;
    }
    level >>= 2;
    if (!level) {
        return false;
    }
    /* Nearest whole-pixel sampling still reads the outer guard bands.
     * Cache the tinted background inside them. See platform/n64/optimizations.md#n64-01b. */
    uint16_t *pixels = stage->half_pixels + HALF_GUARD_PIXELS;
    if (PhysicalAddr(pixels) & 63) {
        return false;
    }
    surface_t cached = surface_make_linear(pixels, FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
    finisher_back_key = 0;
    stage->vertical_offset = 0;
    const bool fractional = stage->scroll & 7;
    const bool materialized = !fractional || dw.cache_scroll == stage->scroll;
    const bool direct_castle = stage->arena == KI1_STAGE_CASTLE_INTERIOR && !materialized;
    if (danger_back_level == level && (!direct_castle || danger_cache_interpolated)) {
        if (danger_cache_interpolated) {
            cached = stage->interpolated;
        }
        ++danger_back_hits;
    } else if (danger_draw_cache(stage, fb, &cached, level, game)) {
        danger_back_level = level;
        ++danger_back_misses;
    } else {
        if (direct_castle) {
            /* Preserve the direct-to-display path for unsupported moving warps. */
            return false;
        }
        danger_cache_interpolated = false;
        const surface_t *source = fractional ? &stage->interpolated : &stage->image;
        if (materialized) {
            /* A live fallback warp can still be pending after preparation. */
            rdpq_sync_full(NULL, NULL);
            rspq_wait();
            /* A changing camera or tint level misses the backdrop cache.
             * Tint directly into the display buffer and overlap pose setup. */
            if (prepare && fb->width == STAGE_WIDTH && fb->height == STAGE_HEIGHT &&
                fb->stride == STAGE_WIDTH * sizeof(uint16_t) &&
                surface_get_format(fb) == FMT_RGBA16 &&
                ki_n64_danger_tint_queue(source->buffer, fb->buffer, level)) {
                rspq_syncpoint_t tinted = rspq_syncpoint_new();
                prepare(fb, game);
                rspq_syncpoint_wait(tinted);
                *fighters_prepared = true;
                return true;
            }
        }
        if (materialized && ki_n64_danger_tint_to(source->buffer, pixels, level)) {
            ++danger_direct_misses;
        } else {
            data_cache_hit_invalidate(pixels, STAGE_PIXELS * sizeof(*pixels));
            rdpq_attach(&cached, NULL);
            ki_stage_draw(stage);
            rdpq_detach_wait();
            KiFinishingState tint = {0};
            ki_fighters_tint(&cached, &tint, danger);
        }
        danger_back_level = level;
        ++danger_back_misses;
    }
    /* The tinted image is complete. Let the copy and fighter preparation
     * run together before the sprite painter starts. */
    if (copy && copy(cached.buffer, fb, game)) {
        *fighters_prepared = true;
        return true;
    }
    rdpq_attach(fb, NULL);
    rdpq_set_mode_copy(false);
    rdpq_tex_blit(&cached, 0, 0, NULL);
    rdpq_detach_wait();
    return true;
}

bool ki_stage_finisher_back(KiStage *stage, surface_t *fb, int vertical_offset, const KiGame *game,
                            bool (*copy)(const uint16_t *, surface_t *, const KiGame *)) {
    const KiFinishingState *finish = &game->combat.finishing;
    if (vertical_offset <= -STAGE_HEIGHT || vertical_offset >= STAGE_HEIGHT || !finish->type ||
        finish->tint > 32 || !finish->tint || ki_feedback_region_mode ||
        !ki_stage_nearest_active() || !dw_same(stage) || stage->frame < 0 || stage->scroll < 0 ||
        !stage->half_pixels || danger_view_changed || stage->serial_profile || dw.shifted_words ||
        dw.deferred_words || dw.forecast_valid || game->simulation.stage_fall_ticks ||
        game->simulation.stage_fall_scene.disabled || KI_SURFACE_BGR(fb) ||
        surface_get_format(fb) != FMT_RGBA16 || fb->width != STAGE_WIDTH ||
        fb->height != STAGE_HEIGHT || fb->stride != STAGE_WIDTH * sizeof(uint16_t) ||
        (PhysicalAddr(fb->buffer) & 63)) {
        return false;
    }

    const bool fractional = stage->scroll & 7;
    if (fractional && (dw.cache_scroll != stage->scroll || danger_cache_interpolated)) {
        return false;
    }
    uint16_t *pixels = stage->half_pixels + HALF_GUARD_PIXELS;
    if (PhysicalAddr(pixels) & 63) {
        return false;
    }
    const unsigned delta = ki_fighter_tint_delta(finish->tint, finish->tint_mask);
    if (!delta) {
        return false;
    }
    const unsigned key = delta + 1;
    if (finisher_back_key != key) {
        /* Nearest whole-pixel sampling frees the half-pixel image for the tinted backdrop.
         * Use the ordinary pre-actor tint so its packed color math is shared. */
        const surface_t *source = fractional ? &stage->interpolated : &stage->image;
        surface_t cached = surface_make_linear(pixels, FMT_RGBA16, STAGE_WIDTH, STAGE_HEIGHT);
        danger_reset_cache();
        data_cache_hit_invalidate(pixels, STAGE_PIXELS * sizeof(*pixels));
        rdpq_attach(&cached, NULL);
        rdpq_set_mode_copy(false);
        rdpq_tex_blit(source, 0, 0, NULL);
        rdpq_detach_wait();
        ki_fighters_tint(&cached, finish, 0);
        finisher_back_key = key;
    }
    stage->vertical_offset = vertical_offset;
    return copy(pixels, fb, game);
}

static unsigned zero_danger_fast_frames;

unsigned ki_stage_zero_danger_stats(void) {
    return zero_danger_fast_frames;
}

bool ki_stage_zero_danger_alpha(const KiStage *stage, surface_t *fb, unsigned danger) {
    unsigned level = danger & 63;
    if (level >= 32) {
        level ^= 63;
    }
    if (!danger || level >= 4 || ki_feedback_region_mode || !ki_stage_nearest_active() ||
        stage_alpha_owner != stage || !stage_keys_opaque || !dw_same(stage) || stage->frame < 0 ||
        stage->scroll < 0 || KI_SURFACE_BGR(fb) || fb->width != 320 || fb->height != 240 ||
        fb->stride != 640) {
        return false;
    }

    /* The flat backdrop has just overwritten every covered row. Its bank
     * and the nearest whole-pixel edge samples already carry the normalized alpha bit. */
    int y = stage->vertical_offset;
    if (y <= -240 || y >= 240) {
        return false;
    }
    if (y) {
        unsigned first = y < 0 ? 240 + y : 0;
        unsigned rows = y < 0 ? -y : y;
        uint16_t *pixels = CachedAddr(fb->buffer);
        uint64_t *words = (uint64_t *)(pixels + first * 320);
        if ((uintptr_t)words & 15) {
            return false;
        }
        data_cache_hit_invalidate(words, rows * 640);
        for (unsigned i = 0; i < rows * 80; ++i) {
            words[i] |= UINT64_C(0x0001000100010001);
        }
        data_cache_hit_writeback(words, rows * 640);
    }
    ++zero_danger_fast_frames;
    return true;
}

bool ki_n64_stage_copy_source_ready(const KiStage *stage) {
    if (stage->vertical_offset || stage->frame < 0 || stage->scroll < 0) {
        return false;
    }
    return !(stage->scroll & 7) || (dw_same(stage) && dw.cache_scroll == stage->scroll);
}

/* Keep a completed warp in the retained image plane after the camera settles.
 * Altar uses the retained plane sooner to shorten repeats of its direct warp. */
bool ki_n64_stage_materialize_stable(KiStage *stage, bool eligible) {
    if (!eligible || !ki_stage_nearest_active() || !dw_enabled || !stage_raw_words ||
        !dw_same(stage) || !dw.ready || !(stage->scroll & 7) || dw.list_scroll != stage->scroll) {
        dw.stable_draws = 0;
        return false;
    }
    const unsigned stable_draws = stage->arena == KI1_STAGE_ALTAR ? 2 : 8;
    if (dw.stable_draws < stable_draws) {
        ++dw.stable_draws;
        return false;
    }
    /* The ordinary draws above already fenced earlier RDP consumers. */
    if (dw.cache_scroll == stage->scroll) {
        return !dw.first;
    }
    warehouse_invalidate_forecast();
    danger_reclaim_interpolated();
    rdpq_attach(&stage->interpolated, NULL);
    rdpq_set_mode_copy(false);
    rdpq_exec(stage_raw_words, stage_raw_count * 8);
    rdpq_detach();
    dw.cache_scroll = stage->scroll;
    dw.first = false;
    return false; /* The matching same-frame RDP backdrop draw also fences this write. */
}
