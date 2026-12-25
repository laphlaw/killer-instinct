#include "flat_stage.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "platform/n64/src/io/assets.h"
#include "stage_decode_rsp.h"
#include "core/stages.h"
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "stage_raw.h"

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

static void stage_cache_load(KiStage *stage) {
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
    const uint32_t *descriptors = (const uint32_t *)(stage->cache + header[9]);
    for (unsigned i = 0; i < arena->frames; ++i) {
        const uint32_t *d = descriptors + i * 4;
        assertf(d[0] < 8 &&
                    ((d[1] == 0 && d[2] == 0) || (d[2] == 2700 && d[1] + 2700 * 4 <= header[2])),
                "Invalid Glacius frame descriptor %u", i);
    }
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
        stage->half_pixels = memalign(16, HALF_PLANE_BYTES);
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
    KI_BOOT_TRACE("08R: RSP init returned", 0);
    sys_get_heap_stats(&after);
    debugf("Arena cache id=%u bytes=%d heap_before=%d heap_after=%d heap_free=%d fragmented=%d\n",
           stage->arena, stage->cache_bytes, before.used, after.used, after.free, after.fragmented);
}

#include "stage_references.h"

static void stage_decode(KiStage *stage, unsigned frame) {
    uint32_t start = TICKS_READ();
    const uint32_t *header = (const uint32_t *)stage->cache;
    const uint32_t *d = (const uint32_t *)(stage->cache + header[9]) + frame * 4;
    const uint16_t *keys = (const uint16_t *)(stage->cache + header[7]);
    uint16_t *pixels = CachedAddr(stage->image.buffer);
    uint16_t *half = stage->half_pixels + HALF_GUARD_PIXELS;
    stage_decode_references(stage, d);
    stage->metrics.references_us = TIMER_MICROS(TICKS_READ() - start);
    start = TICKS_READ();
    stage_decode_rsp_decode(keys, stage->references, pixels, half);
    stage->metrics.rsp_enqueue_us = TIMER_MICROS(TICKS_READ() - start);
    if (stage->serial_profile) {
        rspq_wait();
        stage->metrics.rsp_completed_us = TIMER_MICROS(TICKS_READ() - start);
    }
    ++stage->metrics.decodes;
    /* RSP decode and the following RDP warp stay queued while the CPU advances
     * animation. The next changed scroll waits before reusing these buffers. */
    uint16_t first = keys[stage->references[0]];
    uint16_t last = keys[stage->references[4799] + 3 * STAGE_WIDTH + 3];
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
    stage_decode_rsp_close();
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
            stage_raw_piece(source, dx, dy, sx, sy, n, height);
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

static bool stage_interpolate_raw(KiStage *stage, unsigned fraction) {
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
    stage_raw_emit(0xe7000000, 0);
    stage_raw_emit(0xe8000000, 0);
    stage_raw_active = false;
    if (stage_raw_count > stage_raw_max_words) {
        stage_raw_max_words = stage_raw_count;
    }
    if (!stage_raw_overflow) {
        rdpq_attach(&stage->interpolated, NULL);
        rdpq_set_mode_copy(false);
        data_cache_hit_writeback(stage_raw_words, stage_raw_count * 8);
        rdpq_exec(stage_raw_words, stage_raw_count * 8);
        rdpq_detach();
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
    return false;
}

static void stage_interpolate(KiStage *stage, unsigned fraction) {
    if (stage_interpolate_raw(stage, fraction)) {
        return;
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
    rspq_block_begin_reuse(stage->warp_commands);
    rdpq_attach(&stage->interpolated, NULL);
    rdpq_set_mode_copy(false);
    for (int ty = 0; ty < 30; ++ty) {
        for (int tx = 0; tx < 40;) {
            int first = tx, half_offset = (stage->motion[ty * 40 + tx] * (int)fraction) >> 3;
            while (++tx < 40 &&
                   ((stage->motion[ty * 40 + tx] * (int)fraction) >> 3) == half_offset) {
            }
            bool is_half = half_offset & 1;
            stage_blit_shift(is_half ? &half_source : &stage->image, &edges[is_half ? 0 : 2],
                             &edges[is_half ? 1 : 3], first * 8, ty * 8, (tx - first) * 8,
                             half_offset >> 1);
        }
    }
    /* Compose once per changed scroll. Normal rendering remains one full-screen
     * blit, and idle frames do not replay hundreds of small texture commands. */
    rdpq_detach();
    stage->warp_commands = rspq_block_end();
    stage->metrics.warp_cpu_us = TIMER_MICROS(TICKS_READ() - start);
    start = TICKS_READ();
    rspq_block_run(stage->warp_commands);
    if (stage->serial_profile) {
        rspq_wait();
        stage->metrics.warp_completed_us = TIMER_MICROS(TICKS_READ() - start);
    }
    ++stage->metrics.warps;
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

void ki_stage_prepare(KiStage *stage, unsigned scroll) {
    const KiArenaSpec *arena = ki_arena_spec(stage->arena);
    assertf(arena, "Unsupported arena");
    scroll = ki_arena_normalize(arena, scroll);
    stage->metrics.references_us = stage->metrics.rsp_enqueue_us = 0;
    stage->metrics.rsp_completed_us = stage->metrics.warp_cpu_us = 0;
    stage->metrics.warp_completed_us = stage->metrics.prior_gpu_wait_us = 0;
    if (stage->scroll == (int)scroll) {
        return;
    }
    uint32_t start = TICKS_READ();
    rspq_wait();
    stage->metrics.prior_gpu_wait_us = TIMER_MICROS(TICKS_READ() - start);
    int frame = scroll / 8;
    if (stage->frame != frame) {
        stage_decode(stage, frame);
    }
    if (scroll & 7) {
        stage_interpolate(stage, scroll & 7);
    }
    stage->frame = frame;
    stage->scroll = scroll;
}

bool ki_n64_stage_copy_source_ready(const KiStage *stage) {
    (void)stage;
    return false;
}

void ki_stage_draw(const KiStage *stage) {
    rdpq_set_mode_copy(false);
    /* Original 0x8800cda0 adds signed shake byte * 640 to the framebuffer
     * destination. Uncovered scanlines retain that framebuffer's prior contents. */
    rdpq_tex_blit((stage->scroll & 7) ? &stage->interpolated : &stage->image, 0,
                  stage->vertical_offset, NULL);
}

void ki_stage_close(KiStage *stage) {
    stage_cache_free(stage);
}
