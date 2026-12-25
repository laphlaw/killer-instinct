#include <libdragon.h>
#include <string.h>
#include "canyon_sky.h"
#include "canyon_layers.h"
#include "canyon_quality.h"
#include "core/effects/hit_effects_render.h"

enum {
    WIDTH = 320,
    HEIGHT = 240,
    SKY_ROWS = 80,
    FRAMES = 100,
    INDEXED_ROWS = 50,
    GROUP_FRAMES = 20,
    GROUPS = FRAMES / GROUP_FRAMES,
    IMAGE_BYTES = WIDTH * INDEXED_ROWS,
    PALETTE_BYTES = 512,
    BUNDLE_OFFSET = 336,
    SKY_TABLE = BUNDLE_OFFSET + 64
};

typedef struct {
    char magic[4];
    uint32_t bytes, rows, group_count, tail_palette, tail_directory, images, group_directory;
} SkyHeader;

typedef struct {
    uint32_t regions, count;
} SkyGroup;

typedef struct {
    uint16_t x, y, width, rows;
    uint32_t palette, image_offset;
} SkyRegion;

_Static_assert(sizeof(SkyHeader) == 32 && sizeof(SkyGroup) == 8 && sizeof(SkyRegion) == 16,
               "Canyon sky file layout");

static const uint8_t *bound_bundle;
static const SkyHeader *packed_sky;
static uint16_t *rgba_palettes;
static const SkyGroup *rgba_group;

enum { TAIL_STREAM_BYTES = 1472 };

_Static_assert(WIDTH == 320 && SKY_ROWS - INDEXED_ROWS == 30 &&
                   KI_CANYON_PANORAMA_TOP - 8 - SKY_ROWS == 9,
               "Canyon tail overlay output layout");
DEFINE_RSP_UCODE(rsp_canyon_tail);
static uint32_t tail_overlay;
static _Alignas(16) uint8_t tail_stream[TAIL_STREAM_BYTES];

static void convert_palette(uint16_t *out, const uint16_t *in) {
    for (unsigned j = 0; j < 256; ++j) {
        out[j] = ki_fx_rgba(in[j]);
    }
}

static uint16_t *cached_group_palettes(const uint8_t *bank, const SkyGroup *group,
                                       const SkyRegion *regions) {
    if (!rgba_palettes || group->count > KI_CANYON_SKY_PALETTE_REGIONS) {
        return NULL;
    }
    uint16_t *palettes = rgba_palettes + 256;
    if (rgba_group != group) {
        for (unsigned i = 0; i < group->count; ++i) {
            convert_palette(palettes + i * 256, (const uint16_t *)(bank + regions[i].palette));
        }
        rgba_group = group;
    }
    return palettes;
}

static bool span(size_t bytes, uint32_t offset, size_t size, unsigned align) {
    return !(offset & (align - 1)) && offset <= bytes && size <= bytes - offset;
}

void ki_n64_canyon_sky_unbind(void) {
    if (tail_overlay) {
        rspq_wait();
        rspq_overlay_unregister(tail_overlay);
        tail_overlay = 0;
    }
    bound_bundle = NULL;
    packed_sky = NULL;
    rgba_palettes = NULL;
    rgba_group = NULL;
}

bool ki_n64_canyon_sky_bind(const uint8_t *bank, size_t bytes, uint16_t *palette_cache) {
    ki_n64_canyon_sky_unbind();
    if (!bank || bytes < SKY_TABLE + 4 || memcmp(bank, "KILS", 4)) {
        return false;
    }
    const uint8_t *entry = bank + SKY_TABLE;
    uint32_t address =
        entry[0] | (uint32_t)entry[1] << 8 | (uint32_t)entry[2] << 16 | (uint32_t)entry[3] << 24;
    if (address < 0x88600000) {
        return false;
    }
    uint32_t offset = address - 0x88600000 + BUNDLE_OFFSET;
    if (!span(bytes, offset, sizeof(SkyHeader), 16) || ((uintptr_t)bank & 15)) {
        return false;
    }
    const uint8_t *data = bank + offset;
    const SkyHeader *header = (const SkyHeader *)data;
    size_t size = header->bytes;
    if (memcmp(header->magic, "KCX9", 4) || size > bytes - offset || bytes - offset - size >= 512 ||
        header->rows != INDEXED_ROWS || header->group_count != GROUPS ||
        !span(size, header->tail_palette, PALETTE_BYTES, 8) ||
        !span(size, header->tail_directory, (FRAMES + 1) * sizeof(uint32_t), 4) ||
        !span(size, header->images, FRAMES * IMAGE_BYTES, 8) ||
        !span(size, header->group_directory, GROUPS * sizeof(SkyGroup), 4)) {
        return false;
    }

    const uint32_t *tails = (const uint32_t *)(data + header->tail_directory);
    if (tails[0] != header->images + FRAMES * IMAGE_BYTES || tails[FRAMES] != size) {
        return false;
    }
    for (unsigned frame = 0; frame < FRAMES; ++frame) {
        if (tails[frame] >= tails[frame + 1] || tails[frame + 1] > size ||
            (tails[frame + 1] - tails[frame]) % 2) {
            return false;
        }
        unsigned words = 0;
        for (uint32_t i = tails[frame]; i < tails[frame + 1]; i += 2) {
            words += data[i] + 1;
        }
        if (words != (SKY_ROWS - INDEXED_ROWS) * WIDTH) {
            return false;
        }
    }

    const SkyGroup *groups = (const SkyGroup *)(data + header->group_directory);
    for (unsigned group = 0; group < GROUPS; ++group) {
        if (!groups[group].count || groups[group].count > INDEXED_ROWS ||
            !span(size, groups[group].regions, groups[group].count * sizeof(SkyRegion), 4)) {
            return false;
        }
        const SkyRegion *regions = (const SkyRegion *)(data + groups[group].regions);
        uint64_t covered[INDEXED_ROWS] = {0};
        unsigned image_offset = 0;
        for (unsigned i = 0; i < groups[group].count; ++i) {
            const SkyRegion *r = &regions[i];
            if (!r->width || !r->rows || ((r->x | r->width) & 7) || r->x + r->width > WIDTH ||
                r->y + r->rows > INDEXED_ROWS || !span(size, r->palette, PALETTE_BYTES, 8) ||
                r->image_offset != image_offset) {
                return false;
            }
            const uint64_t mask = ((UINT64_C(1) << (r->width / 8)) - 1) << (r->x / 8);
            for (unsigned y = r->y; y < r->y + r->rows; ++y) {
                if (covered[y] & mask) {
                    return false;
                }
                covered[y] |= mask;
            }
            image_offset += r->width * r->rows;
        }
        if (image_offset != IMAGE_BYTES) {
            return false;
        }
    }

    if (palette_cache) {
        assert(!((uintptr_t)palette_cache & 15));
        rgba_palettes = palette_cache;
        convert_palette(rgba_palettes, (const uint16_t *)(data + header->tail_palette));
        tail_overlay = rspq_overlay_register(&rsp_canyon_tail);
    }
    packed_sky = header;
    bound_bundle = bank + BUNDLE_OFFSET;
    return true;
}

bool ki_n64_canyon_sky_bound(const KiLayeredAsset *asset) {
    return packed_sky && asset->bundle == bound_bundle;
}

static void queue_indexed_sky(const surface_t *target, int top, unsigned frame,
                              const uint16_t *panorama, unsigned shift, uint16_t *palette_scratch,
                              bool sky_enabled, bool keep_attached) {
    const uint8_t *data = (const uint8_t *)packed_sky;
    const SkyGroup *groups = (const SkyGroup *)(data + packed_sky->group_directory);
    const SkyGroup *group = &groups[frame / GROUP_FRAMES];
    const SkyRegion *regions = (const SkyRegion *)(data + group->regions);
    const uint8_t *image = data + packed_sky->images + frame * IMAGE_BYTES;
    if (sky_enabled && palette_scratch) {
        uint16_t *cached = cached_group_palettes(data, group, regions);
        if (cached) {
            palette_scratch = cached;
        } else {
            for (unsigned i = 0; i < group->count; ++i) {
                convert_palette(palette_scratch + i * 256,
                                (const uint16_t *)(data + regions[i].palette));
            }
        }
    }
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
    rdpq_mode_push();
    const int panorama_top = top + KI_CANYON_PANORAMA_TOP - 8;
    if (palette_scratch) {
        const int top_end = sky_enabled ? top - 8 : panorama_top;
        const int panorama_end = panorama ? panorama_top + KI_CANYON_PANORAMA_ROWS : panorama_top;
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        // The CPU concurrently writes the unindexed sky rows.
        if (top_end > 0) {
            rdpq_fill_rectangle(0, 0, WIDTH, top_end);
        }
        if (panorama_end < HEIGHT) {
            rdpq_fill_rectangle(0, panorama_end, WIDTH, HEIGHT);
        }
    }
    if (sky_enabled) {
        ki_trial_copy();
        rdpq_mode_tlut(TLUT_RGBA16);
        for (unsigned i = 0; i < group->count; ++i) {
            const SkyRegion *r = &regions[i];
            uint16_t *palette =
                palette_scratch ? palette_scratch + i * 256 : (uint16_t *)(data + r->palette);
            rdpq_tex_upload_tlut(palette, 0, 256);
            const unsigned rows_per_tile = 2048 / r->width;
            for (unsigned row = 0; row < r->rows; row += rows_per_tile) {
                unsigned rows = r->rows - row;
                if (rows > rows_per_tile) {
                    rows = rows_per_tile;
                }
                const uint8_t *source = image + r->image_offset + row * r->width;
                surface_t tile = surface_make_linear((void *)source, FMT_CI8, r->width, rows);
                int y = top + r->y + row;
                rdpq_tex_upload(TILE0, &tile, NULL);
                rdpq_texture_rectangle_raw(TILE0, r->x, y, r->x + r->width, y + rows, 0, 0, 1, 1);
            }
        }
    }
    if (panorama) {
        ki_trial_copy();
        rdpq_mode_tlut(TLUT_NONE);
        unsigned rows = HEIGHT - panorama_top;
        if (rows > KI_CANYON_PANORAMA_ROWS) {
            rows = KI_CANYON_PANORAMA_ROWS;
        }
        surface_t source = surface_make_linear((void *)panorama, FMT_RGBA16,
                                               KI_CANYON_PANORAMA_WIDTH, KI_CANYON_PANORAMA_ROWS);
        rdpq_tex_blit(&source, 0, panorama_top,
                      &(rdpq_blitparms_t){.s0 = shift, .width = WIDTH, .height = rows});
    }
    rdpq_mode_pop();
    if (!keep_attached) {
        rdpq_detach();
    }
    rspq_flush();
}

static void queue_horizon(const KiCanyonHorizon *horizon, unsigned shift, int shake, float scale) {
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    ki_trial_combiner();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_alphacompare(1);
    for (unsigned band = 0; band < KI_CANYON_HORIZON_BANDS; ++band) {
        unsigned width = horizon->bands[band].width;
        if (width <= shift) {
            continue;
        }
        unsigned row = band * KI_CANYON_HORIZON_BAND_ROWS;
        unsigned rows = KI_CANYON_HORIZON_ROWS - row;
        if (rows > KI_CANYON_HORIZON_BAND_ROWS) {
            rows = KI_CANYON_HORIZON_BAND_ROWS;
        }
        unsigned visible = width - shift;
        if (visible > WIDTH) {
            visible = WIDTH;
        }
        surface_t source = surface_make_linear(
            (void *)(horizon->pixels + horizon->bands[band].offset), FMT_RGBA32, width, rows);
        rdpq_tex_blit(
            &source, 0, (KI_CANYON_HORIZON_TOP + shake + (int)row) * scale,
            &(rdpq_blitparms_t){.s0 = shift, .width = visible, .scale_x = scale, .scale_y = scale});
    }
    rdpq_mode_pop();
}

static void (*canyon_after_sky)(void);

void ki_n64_canyon_after_sky_submit(void (*work)(void)) {
    assert(!canyon_after_sky || !work);
    canyon_after_sky = work;
}

static void finish_horizon(const KiCanyonHorizon *horizon, unsigned shift, int shake) {
    queue_horizon(horizon, shift, shake, 1.0f);
    if (canyon_after_sky) {
        rdpq_detach();
        rspq_flush();
        canyon_after_sky();
        rspq_wait();
    } else {
        rdpq_detach_wait();
    }
    static bool reported;
    if (!reported) {
        debugf("CANYON_HORIZON_RDP_DRAW shift=%u\n", shift);
        reported = true;
    }
}

static void sample_sky(surface_t *target, const KiLayeredView *view, unsigned quality) {
    const uint8_t *data = (const uint8_t *)packed_sky;
    const unsigned frame = view->sky_frame;
    const SkyGroup *groups = (const SkyGroup *)(data + packed_sky->group_directory);
    const SkyGroup *group = &groups[frame / GROUP_FRAMES];
    const SkyRegion *regions = (const SkyRegion *)(data + group->regions);
    const uint8_t *image = data + packed_sky->images + frame * IMAGE_BYTES;
    const int top = 8 + (view->shake >> 1);
    const int end = ki_canyon_scaled_ceil(top + KI_CANYON_PANORAMA_TOP - 8, quality);
    uint16_t *pixels = target->buffer;
    int source_y[180];
    unsigned source_x[240];
    assert(end <= (int)(sizeof source_y / sizeof *source_y) && target->width <= 240);
    for (unsigned x = 0; x < target->width; ++x) {
        source_x[x] = x * 4 / quality;
    }
    for (int y = 0; y < end; ++y) {
        int row = y * 4 / (int)quality - top;
        if (row >= -8 && row < 4) {
            row = (row + 8) / 3;
        }
        if (row >= SKY_ROWS) {
            row = SKY_ROWS - 1;
        }
        source_y[y] = row;
    }

    uint16_t colors[256];
    for (unsigned i = 0; i < group->count; ++i) {
        const SkyRegion *r = &regions[i];
        const uint16_t *palette = (const uint16_t *)(data + r->palette);
        for (unsigned p = 0; p < 256; ++p) {
            colors[p] = ki_fx_rgba(palette[p]);
        }
        const unsigned x0 = ki_canyon_scaled_ceil(r->x, quality);
        const unsigned x1 = ki_canyon_scaled_ceil(r->x + r->width, quality);
        for (int y = 0; y < end; ++y) {
            int row = source_y[y] - r->y;
            if ((unsigned)row >= r->rows) {
                continue;
            }
            const uint8_t *in = image + r->image_offset + row * r->width;
            uint16_t *out = pixels + y * WIDTH;
            for (unsigned x = x0; x < x1; ++x) {
                out[x] = colors[in[source_x[x] - r->x]];
            }
        }
    }

    const uint32_t *offsets = (const uint32_t *)(data + packed_sky->tail_directory);
    const uint16_t *palette = (const uint16_t *)(data + packed_sky->tail_palette);
    for (unsigned i = 0; i < 256; ++i) {
        colors[i] = ki_fx_rgba(palette[i]);
    }
    const uint8_t *run = data + offsets[frame];
    unsigned run_end = run[0] + 1;
    for (int y = 0; y < end; ++y) {
        if (source_y[y] < INDEXED_ROWS) {
            continue;
        }
        const unsigned start = (source_y[y] - INDEXED_ROWS) * WIDTH;
        uint16_t *out = pixels + y * WIDTH;
        for (unsigned x = 0; x < target->width; ++x) {
            const unsigned sample = start + source_x[x];
            while (sample >= run_end) {
                run += 2;
                run_end += run[0] + 1;
            }
            out[x] = colors[run[1]];
        }
    }
}

void ki_n64_canyon_sky_draw_low(surface_t *target, const KiLayeredView *view,
                                const uint16_t *panorama, unsigned shift, unsigned layers,
                                const KiCanyonHorizon *horizon, unsigned quality) {
    assert(packed_sky && (unsigned)view->sky_frame < FRAMES && quality >= 1 && quality <= 3);
    sys_hw_memset(target->buffer, 0, target->stride * target->height);
    if (ki_canyon_layer_enabled(layers, KI_CANYON_SKY)) {
        sample_sky(target, view, quality);
    }
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
    const int shake = view->shake >> 1;
    const float scale = quality * 0.25f;
    if (ki_canyon_layer_enabled(layers, KI_CANYON_PANORAMA)) {
        rdpq_mode_push();
        rdpq_set_mode_standard();
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_dithering(DITHER_NONE_NONE);
        const unsigned rows = shake > 0 ? KI_CANYON_PANORAMA_ROWS - shake : KI_CANYON_PANORAMA_ROWS;
        surface_t source = surface_make_linear((void *)panorama, FMT_RGBA16,
                                               KI_CANYON_PANORAMA_WIDTH, KI_CANYON_PANORAMA_ROWS);
        rdpq_tex_blit(
            &source, 0, (KI_CANYON_PANORAMA_TOP + shake) * scale,
            &(rdpq_blitparms_t){
                .s0 = shift, .width = WIDTH, .height = rows, .scale_x = scale, .scale_y = scale});
        rdpq_mode_pop();
    }
    if (horizon) {
        queue_horizon(horizon, shift, shake, scale);
    }
    rdpq_detach_wait();
}

typedef uint32_t SkyPair __attribute__((may_alias));

static void fill_run(uint16_t *out, unsigned count, uint16_t color) {
    if ((uintptr_t)out & 2) {
        *out++ = color;
        --count;
    }
    const uint32_t pair = (uint32_t)color << 16 | color;
    for (; count >= 2; count -= 2, out += 2) {
        *(SkyPair *)out = pair;
    }
    if (count) {
        *out = color;
    }
}

static bool queue_tail(const uint8_t *runs, unsigned bytes, uint16_t *out,
                       const uint16_t *palette) {
    if (!tail_overlay || !bytes || bytes > sizeof tail_stream) {
        return false;
    }

    // The bank validates even-sized runs totaling exactly 30 rows at bind.
    // Stage the DMA so alignment padding never reads past the source frame.
    unsigned transfer = (bytes + 7) & ~7u;
    memcpy(tail_stream, runs, bytes);
    memset(tail_stream + bytes, 0, transfer - bytes);
    data_cache_hit_writeback(tail_stream, transfer);
    rspq_write(tail_overlay, 0, PhysicalAddr(tail_stream), PhysicalAddr(palette), PhysicalAddr(out),
               transfer);
    return true;
}

static bool draw_sky(uint16_t *pixels, const KiLayeredAsset *asset, const KiLayeredView *view,
                     const uint16_t *panorama, unsigned shift, uint16_t *palette_scratch,
                     bool sky_enabled, const KiCanyonHorizon *horizon) {
    if (!ki_n64_canyon_sky_bound(asset)) {
        return false;
    }
    assert(asset->fields[7] == 8 && asset->fields[8] == SKY_ROWS && asset->fields[9] == FRAMES &&
           asset->fields[10] == 2 && asset->fields[13] == 1 && !asset->fields[14] &&
           !asset->fields[15]);
    assert(!((uintptr_t)pixels & 63) && (unsigned)view->sky_frame < FRAMES &&
           (unsigned)view->sky_phase < 2);
    const int top = 8 + (view->shake >> 1);
    assert(top >= 0 && top + SKY_ROWS + 10 <= HEIGHT);
    const unsigned frame = view->sky_frame;
    const int shake = view->shake >> 1;
    surface_t target = surface_make_linear(pixels, FMT_RGBA16, WIDTH, HEIGHT);
    queue_indexed_sky(&target, top, frame, panorama, shift, palette_scratch, sky_enabled,
                      horizon != NULL);
    if (!sky_enabled) {
        if (horizon) {
            finish_horizon(horizon, shift, shake);
        } else {
            rspq_wait();
        }
        return true;
    }

    // The indexed pass relinquishes the framebuffer and publishes the palette.
    // Its RDP writes exclude the tail rows through the start of the panorama.
    const uint8_t *data = (const uint8_t *)packed_sky;
    const uint32_t *offsets = (const uint32_t *)(data + packed_sky->tail_directory);
    const uint8_t *runs = data + offsets[frame];
    const uint8_t *end = data + offsets[frame + 1];
    uint16_t *out = pixels + (top + INDEXED_ROWS) * WIDTH;
    static _Alignas(16) uint16_t pulse_palette[256];
    const uint16_t *tail_palette = rgba_palettes;
    if (ki_trial_danger && rgba_palettes) {
        for (unsigned i = 0; i < 256; ++i) {
            unsigned p = rgba_palettes[i];
            unsigned green = p >> 6 & 31, blue = p >> 1 & 31;
            green = green > ki_trial_danger ? green - ki_trial_danger : 0;
            blue = blue > ki_trial_danger ? blue - ki_trial_danger : 0;
            pulse_palette[i] = (p & 0xf801u) | (green << 6) | (blue << 1);
        }
        data_cache_hit_writeback(pulse_palette, sizeof pulse_palette);
        tail_palette = pulse_palette;
    }
    const bool rsp_tail = horizon && palette_scratch && rgba_palettes &&
                          queue_tail(runs, (unsigned)(end - runs), out, tail_palette);
    if (!rsp_tail) {
        const uint16_t *palette = (const uint16_t *)(data + packed_sky->tail_palette);
        const bool convert_tail = palette_scratch && !rgba_palettes;
        if (palette_scratch && rgba_palettes) {
            palette = tail_palette;
        }
        for (; runs < end; runs += 2) {
            const unsigned count = runs[0] + 1;
            unsigned color = palette[runs[1]];
            fill_run(out, count, convert_tail ? ki_fx_rgba(color) : color);
            out += count;
        }
        const unsigned extension = palette_scratch ? KI_CANYON_PANORAMA_TOP - 8 - SKY_ROWS : 10;
        for (unsigned row = 0; row < extension; ++row) {
            memcpy(out + row * WIDTH, out - WIDTH, WIDTH * 2);
        }
    }
    if (horizon) {
        // The original horizon reads the tail after the synchronous RSP DMA.
        // Publish only the CPU fallback's writes before that blend.
        if (!rsp_tail) {
            data_cache_hit_writeback_invalidate(pixels + (KI_CANYON_HORIZON_TOP + shake) * WIDTH,
                                                KI_CANYON_HORIZON_ROWS * WIDTH * 2);
        }
        finish_horizon(horizon, shift, shake);
    } else {
        rspq_wait();
    }

    // Preserve the original ordered row copies, including overlapping rows.
    int dest = top - 8;
    for (int row = 0; row < 4; ++row) {
        for (unsigned repeat = 0; repeat < 3; ++repeat, ++dest) {
            if (dest >= 0 && dest != top + row) {
                memcpy(pixels + dest * WIDTH, pixels + (top + row) * WIDTH, WIDTH * 2);
            }
        }
    }
    return true;
}

bool ki_n64_canyon_sky_draw(uint16_t *pixels, const KiLayeredAsset *asset,
                            const KiLayeredView *view) {
    return draw_sky(pixels, asset, view, NULL, 0, NULL, true, NULL);
}

bool ki_n64_canyon_sky_draw_rgba(uint16_t *pixels, const KiLayeredAsset *asset,
                                 const KiLayeredView *view, const uint16_t *panorama,
                                 unsigned shift, uint16_t *palette_scratch, unsigned layers,
                                 const KiCanyonHorizon *horizon) {
    assert(panorama && !((uintptr_t)panorama & 63) && palette_scratch &&
           !((uintptr_t)palette_scratch & 7) && shift <= KI_CANYON_PANORAMA_WIDTH - WIDTH);
    return draw_sky(pixels, asset, view,
                    ki_canyon_layer_enabled(layers, KI_CANYON_PANORAMA) ? panorama : NULL, shift,
                    palette_scratch, ki_canyon_layer_enabled(layers, KI_CANYON_SKY), horizon);
}

unsigned ki_trial_danger;

void ki_trial_combiner(void) {
    if (!ki_trial_danger) {
        return;
    }
    rdpq_set_env_color(RGBA32(0, ki_trial_danger * 8, ki_trial_danger * 8, 255));
    rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, ENV, PRIM_ALPHA, 0), (0, 0, 0, TEX0)));
}

void ki_trial_copy(void) {
    if (!ki_trial_danger) {
        rdpq_set_mode_copy(false);
        return;
    }
    rdpq_set_mode_standard();
    rdpq_mode_dithering(DITHER_NONE_NONE);
    ki_trial_combiner();
}
