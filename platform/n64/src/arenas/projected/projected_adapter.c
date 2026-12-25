#include "core/inline.h"
#include "projected_history.h"
#include "projected_adapter.h"
#include "platform/n64/src/diagnostics/profiling/feedback_region.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include <string.h>
#include <stdint.h>
#include "platform/n64/src/render/display/frame_color.h"
#include "platform/n64/src/arenas/desert_rooftop/desert_rooftop_layers.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"
#include "platform/n64/src/render/display/packed_color.h"
#include "core/effects/hit_effects_render.h"
#include "core/stages.h"
#include "platform/n64/src/render/sprites/scaled_sprite_rows.h"
#include <libdragon.h>
#include "platform/n64/src/audio/audio.h"

unsigned ki_desert_rooftop_layers = (1u << KI_DESERT_ROOFTOP_LAYER_COUNT) - 1;
bool ki_desert_rooftop_rdp = true;
bool ki_desert_rooftop_compact_geometry = true;
bool ki_desert_rooftop_original_walls;
bool ki_desert_rooftop_shaped_walls = true;

enum { PROJECTED_BOUND8 = 0x4b493038, PIXELS = 320 * 240 };

static void begin_display(surface_t *target, uint16_t *pixels) {
    *target = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
}

static void clear_display(void) {
    rdpq_mode_push();
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
    rdpq_fill_rectangle(0, 0, 320, 240);
    rdpq_mode_pop();
}

static const unsigned sizes[20] = {64, 16, 16, 16, 16, 16, 16, 64, 16, 16,
                                   16, 16, 16, 16, 16, 16, 16, 16, 16, 16};

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t)7;
}

static int bound(const KiProjectedAdapter *a) {
    return a && a->binding == PROJECTED_BOUND8;
}

static void to_rgba(const uint16_t *source, uint16_t *output) {
    for (unsigned i = 0; i < PIXELS; ++i) {
        unsigned c = source[i];
        output[i] = ((c & 31) << 11) | ((c & 992) << 1) | ((c >> 9) & 62) | 1;
    }
}

static void to_bgr(const uint16_t *source, uint16_t *output) {
    for (unsigned i = 0; i < PIXELS; ++i) {
        unsigned c = source[i];
        output[i] = ((c >> 11) & 31) | ((c >> 1) & 992) | ((c & 62) << 9);
    }
}

void ki_desert_rooftop_prepare_materials(KiProjectedAdapter *a, uint16_t *output) {
    for (unsigned bank = 0; bank < 2; ++bank) {
        for (unsigned slot = 0; slot < 8; ++slot) {
            ki_pack4_copy(output + (bank * 8 + slot) * 4096, a->materials->texture[bank][slot],
                          4096, 0);
        }
        ki_n64_audio_load_service();
    }
    data_cache_hit_writeback(output, sizeof a->materials->texture);
    a->materials_rgba = output;
    uint16_t *tiles = output + sizeof a->materials->texture / sizeof *output;
    for (unsigned i = 0; i < 16; ++i) {
        uint16_t *tile = tiles + i * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
        const uint16_t *words = output + i * 4096;
        for (unsigned y = 0; y < KI_DESERT_ROOFTOP_MATERIAL_SIZE; ++y) {
            for (unsigned x = 0; x < KI_DESERT_ROOFTOP_MATERIAL_SIZE; ++x) {
                tile[y * KI_DESERT_ROOFTOP_MATERIAL_SIZE + x] = words[y * 2 * 64 + x * 2];
            }
        }
        if ((i & 3) == 3) {
            ki_n64_audio_load_service();
        }
    }
    /* Bake the trim and lamps into the fast wall tile at stage load. The
     * roof edge maps to the last rows of this tile. */
    uint16_t *wall = tiles + KI_DESERT_ROOFTOP_WALL_TILE * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
    memcpy(wall, tiles, KI_DESERT_ROOFTOP_MATERIAL_TEXELS * sizeof *wall);
    for (int y = 24; y < 31; ++y) {
        for (int x = 1; x < 31; ++x) {
            uint16_t *pixel = &wall[y * KI_DESERT_ROOFTOP_MATERIAL_SIZE + x];
            if ((y == 29 || y == 27) && ((x >= 4 && x <= 13) || (x >= 18 && x <= 27))) {
                *pixel = (31 << 11) | ((y == 29 ? 23 : 16) << 6) | 1;
                continue;
            }
            int distance = abs(x - 16);
            if (abs(x - 2) < distance) {
                distance = abs(x - 2);
            }
            if (abs(x - 29) < distance) {
                distance = abs(x - 29);
            }
            int glow = 12 - distance * 5 - abs(y - 28) * 3;
            if (glow <= 0) {
                continue;
            }
            unsigned red = (*pixel >> 11) + glow * 2;
            unsigned green = ((*pixel >> 6) & 31) + glow;
            *pixel =
                ((red < 31 ? red : 31) << 11) | ((green < 31 ? green : 31) << 6) | (*pixel & 63);
        }
    }
    for (unsigned tile = KI_DESERT_ROOFTOP_SHAPED_CORNER_TILE;
         tile < KI_DESERT_ROOFTOP_SHAPED_ROOF_TILE; ++tile) {
        uint16_t *panel = tiles + tile * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
        bool corner = tile == KI_DESERT_ROOFTOP_SHAPED_CORNER_TILE;
        bool left = tile == KI_DESERT_ROOFTOP_SHAPED_LEFT_TILE;
        for (unsigned y = 0; y < 32; ++y) {
            unsigned source_row = 62 - y * 61 / 31;
            for (unsigned x = 0; x < 32; ++x) {
                unsigned slot = corner ? 3 : ((x < 16) == left ? 1 : 2);
                unsigned u = corner ? x * 61 / 31 : (left ? x % 16 : 15 - x % 16) * 61 / 15;
                panel[y * 32 + x] = output[slot * 4096 + source_row * 64 + 1 + u];
            }
        }
    }
    /* Bake the original palette-shaded floor into the merged roof tile. */
    uint16_t *roof = tiles + KI_DESERT_ROOFTOP_SHAPED_ROOF_TILE * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
    uint8_t covered[KI_DESERT_ROOFTOP_MATERIAL_TEXELS] = {0};
    for (unsigned y = 0; y < 32; ++y) {
        for (unsigned x = 0; x < 32; ++x) {
            roof[y * 32 + x] = output[(4 + y * 24 % 56) * 64 + 4 + x * 24 % 56];
        }
    }

    static const unsigned triangles[2][3] = {{0, 1, 2}, {0, 3, 2}};
    for (unsigned i = 0; i < a->graph->primitive_count; ++i) {
        const KiProjectedDrawPrimitive *face = &a->graph->primitive[i];
        if (face->kind != 2 || face->palette != 7) {
            continue;
        }
        for (unsigned t = 0; t < 2; ++t) {
            const unsigned *order = triangles[t];
            const float *v0 = a->seed.world[face->point[order[0]]];
            const float *v1 = a->seed.world[face->point[order[1]]];
            const float *v2 = a->seed.world[face->point[order[2]]];
            float dx1 = v1[0] - v0[0], dz1 = v1[2] - v0[2];
            float dx2 = v2[0] - v0[0], dz2 = v2[2] - v0[2];
            float det = dx1 * dz2 - dx2 * dz1;
            if (fabsf(det) < 1e-9f) {
                continue;
            }
            for (unsigned y = 0; y < 32; ++y) {
                float z = ((y + 0.5f) / 16 - 1) * 1.72f - v0[2];
                for (unsigned x = 0; x < 32; ++x) {
                    unsigned at = y * 32 + x;
                    if (covered[at]) {
                        continue;
                    }
                    float px = ((x + 0.5f) / 16 - 1) * 1.72f - v0[0];
                    float w1 = (px * dz2 - dx2 * z) / det;
                    float w2 = (dx1 * z - px * dz1) / det;
                    float w0 = 1 - w1 - w2;
                    if (w0 < -1e-6f || w1 < -1e-6f || w2 < -1e-6f) {
                        continue;
                    }
                    int shade =
                        (int)floorf(w0 * face->shade[order[0]] + w1 * face->shade[order[1]] +
                                    w2 * face->shade[order[2]]);
                    roof[at] = ki_projected_bgr_to_rgba(
                        a->palette7.colors[KI_PROJECTED_PALETTE7_PREFIX_WORDS + 7 * 128 + shade]);
                    covered[at] = 1;
                }
                if ((y & 7) == 7) {
                    ki_n64_audio_load_service();
                }
            }
        }
    }
    for (unsigned tile = KI_DESERT_ROOFTOP_WALL_STONE_TILE;
         tile <= KI_DESERT_ROOFTOP_CORNER_STONE_TILE; ++tile) {
        const uint16_t *source =
            output + (tile == KI_DESERT_ROOFTOP_CORNER_STONE_TILE ? 6 : 0) * 4096;
        uint16_t *stone = tiles + tile * KI_DESERT_ROOFTOP_MATERIAL_TEXELS;
        for (unsigned y = 0; y < 32; ++y) {
            for (unsigned x = 0; x < 32; ++x) {
                stone[y * 32 + x] = source[(62 - y * 61 / 31) * 64 + 1 + x * 61 / 31];
            }
        }
    }
    data_cache_hit_writeback(tiles, KI_DESERT_ROOFTOP_TILE_COUNT *
                                        KI_DESERT_ROOFTOP_MATERIAL_TEXELS * sizeof *tiles);
    a->tile_materials = tiles;
}

void ki_desert_rooftop_prepare_panorama(KiProjectedAdapter *a, uint16_t *output) {
    const unsigned width = KI_DESERT_ROOFTOP_PANORAMA_WIDTH;
    const uint8_t *row = a->asset->bundle + a->screen.background;
    for (unsigned y = 0; y < KI_DESERT_ROOFTOP_PANORAMA_HEIGHT; ++y, row += (width + 4) * 2) {
        for (unsigned x = 0; x < width; ++x) {
            unsigned c = row[x * 2] | (unsigned)row[x * 2 + 1] << 8;
            output[y * width + x] = ((c & 31) << 11) | ((c & 992) << 1) | ((c >> 9) & 62) | 1;
        }
        if ((y & 15) == 15) {
            ki_n64_audio_load_service();
        }
    }
    data_cache_hit_writeback(output, KI_DESERT_ROOFTOP_PANORAMA_BYTES);
    a->panorama_rgba = output;
}

void ki_desert_rooftop_prepare_screen_effects(KiProjectedAdapter *a, uint64_t *output) {
    enum { GROUPS = KI_DESERT_ROOFTOP_EFFECT_ROWS * KI_DESERT_ROOFTOP_EFFECT_GROUPS };

    for (unsigned phase = 0; phase < KI_DESERT_ROOFTOP_EFFECT_PHASES; ++phase) {
        const uint8_t *input = a->asset->bundle + a->screen.overlay[phase];
        for (unsigned group = 0; group < GROUPS; ++group) {
            uint64_t color = 0;
            for (unsigned lane = 0; lane < 4; ++lane) {
                unsigned pixel = input[0] | (unsigned)input[1] << 8;
                if (pixel & 0x8000) {
                    return;
                }
                color = (color << 16) | pixel;
                input += 2;
            }
            output[phase * GROUPS + group] = color;
        }
        for (unsigned row = 0; row < KI_DESERT_ROOFTOP_EFFECT_ROWS; ++row) {
            const uint64_t *source =
                output + phase * GROUPS + row * KI_DESERT_ROOFTOP_EFFECT_GROUPS;
            unsigned first = 0, last = KI_DESERT_ROOFTOP_EFFECT_GROUPS;
            while (first < last && !source[first]) {
                ++first;
            }
            while (last > first && !source[last - 1]) {
                --last;
            }
            a->screen_effect_bounds[phase][row] = first | last << 8;
        }
        ki_n64_audio_load_service();
    }
    a->screen_effects_bgr = output;
}

static void draw_screen_effects(uint16_t *pixels, const KiProjectedAdapter *adapter,
                                const KiProjectedScreen8 *screen) {
    enum { HEIGHT = KI_DESERT_ROOFTOP_EFFECT_ROWS, GROUPS = KI_DESERT_ROOFTOP_EFFECT_GROUPS };

    for (unsigned i = 0; i < 3; ++i) {
        int left = screen->center[i] - 160;
        int top = screen->y[i];
        if (top + HEIGHT <= 0 || top > 239 - HEIGHT || left >= 320 || left + 320 <= 0) {
            continue;
        }
        int aligned = left & ~3;
        int start = aligned < 0 ? -aligned / 4 : 0;
        int end = aligned > 0 ? GROUPS - aligned / 4 : GROUPS;
        unsigned phase = (unsigned)screen->center[i] & 3;
        const uint64_t *texture = adapter->screen_effects_bgr + phase * HEIGHT * GROUPS;
        for (int row = top < 0 ? -top : 0; row < HEIGHT; ++row) {
            unsigned bounds = adapter->screen_effect_bounds[phase][row];
            int first = bounds & 255, last = bounds >> 8;
            if (first < start) {
                first = start;
            }
            if (last > end) {
                last = end;
            }
            const uint64_t *source = texture + row * GROUPS;
            uint16_t *output = pixels + (top + row) * 320;
            for (int group = first; group < last; ++group) {
                uint64_t color = source[group];
                if (!color) {
                    continue;
                }
                uint16_t *pixel = output + aligned + group * 4;
                uint64_t rgba;
                memcpy(&rgba, pixel, sizeof rgba);
                uint64_t dest = ki_pack4_bgr(rgba);
                /* Both operands are 15-bit, so their sum cannot carry across
                 * pixels. The original packed saturation is lane-order independent. */
                uint64_t sum = dest + color;
                uint64_t carry = (dest ^ color ^ sum) & UINT64_C(0x8420842084208420);
                rgba = ki_pack4_rgba((sum - carry) | (carry - (carry >> 5)));
                memcpy(pixel, &rgba, sizeof rgba);
            }
        }
    }
}

void ki_desert_rooftop_prepare_flying(KiProjectedAdapter *a, uint8_t *output) {
    unsigned used = 0;
    for (unsigned i = 0; i < 62; ++i) {
        const uint8_t *raw = a->asset->bundle + a->world.frame[i];
        const unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
        const unsigned pitch = ((width + 1) / 2 + 7) & ~7u, rows = (height + 1) / 2;
        if (used + pitch * rows > KI_DESERT_ROOFTOP_FLYING_BYTES) {
            return;
        }
        uint8_t *image = output + used;
        memset(image, 0, pitch * rows);
        const uint8_t *row = raw + 8;
        const uint8_t *limit = a->asset->bundle + a->world.end[i];
        for (unsigned y = 0; y < height; ++y) {
            if (row >= limit || !*row || *row > limit - row) {
                return;
            }
            const uint8_t *end = row + *row;
            unsigned x = 0;
            for (const uint8_t *p = row + 1; p < end;) {
                if (end - p < 3) {
                    return;
                }
                x += p[1];
                unsigned count = p[2];
                p += 3;
                if (x + count > width || count > (unsigned)(end - p)) {
                    return;
                }
                /* Keep the first opaque sample in each 2x2 footprint. */
                for (unsigned j = 0; j < count; ++j) {
                    uint8_t *texel = image + (y / 2) * pitch + (x + j) / 2;
                    if (!*texel) {
                        *texel = (p[j] >> 1) + 1;
                    }
                }
                p += count;
                x += count;
            }
            row = end;
        }
        a->flying_textures[i] = (KiDesertRooftopFlyingTexture){used, pitch, rows};
        used += pitch * rows;
        if ((i & 7) == 7) {
            ki_n64_audio_load_service();
        }
    }
    a->flying_palette[0] = 0;
    for (unsigned i = 0; i < 128; ++i) {
        a->flying_palette[i + 1] = ki_projected_bgr_to_rgba(a->world.palette[i]);
    }
    data_cache_hit_writeback(output, used);
    data_cache_hit_writeback(a->flying_palette, sizeof a->flying_palette);
    a->flying_pixels = output;
}

static void queue_flying_objects(const KiProjectedAdapter *a, const KiProjectedScene8 *scene) {
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_dithering(DITHER_NONE_NONE);
    rdpq_mode_alphacompare(1);
    rdpq_mode_tlut(TLUT_RGBA16);
    bool palette_loaded = false;
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *object = scene->objects.object[i].value;
        assert(object[3] >= 0 && object[3] < KI_DESERT_ROOFTOP_POINTS - 1 && object[4] >= 0 &&
               object[4] < 124 && !(object[4] & 1) && object[11] == 1);
        unsigned frame = (unsigned)object[4] / 2;
        const int32_t *point = scene->projected[object[3]];
        assert(point[2] <= 144500000);
        const int scale = point[2] >> 9;
        if (scale <= 0) {
            continue;
        }
        const uint8_t *raw = a->asset->bundle + a->world.frame[frame];
        int width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
        int xq = (point[0] >> 8) * 16 + 2048 - (int16_t)ki_fx_le16(raw) * scale;
        int yq = (point[1] >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * scale;
        float left = xq / 4096.0f, bottom = (yq >> 12) + 1;
        float factor = scale / 4096.0f;
        float top = bottom - height * factor;
        if (left >= 320 || left + width * factor <= 0 || top >= 240 || bottom <= 0) {
            continue;
        }
        if (!palette_loaded) {
            rdpq_tex_upload_tlut((uint16_t *)a->flying_palette, 0, 136);
            palette_loaded = true;
        }
        KiDesertRooftopFlyingTexture frame_texture = a->flying_textures[frame];
        surface_t texture = surface_make_linear((void *)(a->flying_pixels + frame_texture.offset),
                                                FMT_CI8, frame_texture.pitch, frame_texture.rows);
        rdpq_tex_blit(&texture, left, top,
                      &(rdpq_blitparms_t){
                          .width = (width + 1) / 2,
                          .scale_x = factor * 2,
                          .scale_y = factor * 2,
                      });
    }
    rdpq_mode_pop();
}

static bool draw_flying_objects(uint16_t *pixels, KiProjectedAdapter *a,
                                const KiProjectedScene8 *scene, bool shadows) {
    for (unsigned i = 0; i < 4; ++i) {
        const int32_t *object = scene->objects.object[i].value;
        if (object[3] < 0 || object[3] >= KI_DESERT_ROOFTOP_POINTS - 1 || object[4] < 0 ||
            object[4] >= 124 || (object[4] & 1) || object[11] != 1) {
            return false;
        }
        unsigned frame = (unsigned)object[4] / 2;
        const uint8_t *raw = a->asset->bundle + a->world.frame[frame];
        size_t bytes = a->world.end[frame] - a->world.frame[frame];
        for (unsigned shadow = 0; shadow < (shadows ? 2u : 1u); ++shadow) {
            const int32_t *point = scene->projected[object[3] + shadow];
            if (point[2] > 144500000) {
                return false;
            }
            int scale = (point[2] >> 8) >> 1;
            if (scale <= 0) {
                continue;
            }
            if (shadow) {
                ki_projected_world8_shadow_rgba(pixels, raw, bytes, point, scale);
            } else {
                KiHitEffectVisual visual = {point[0], point[1], scale, scale, 1, 0};
                KiScaledSpriteFrame shape = a->flying_shapes[frame];
                if (!ki_draw_scaled_sprite_interior(pixels, &visual, raw, bytes, a->world.palette,
                                                    0, 320, 240, &shape)) {
                    ki_hit_effect_draw_raw(pixels, &visual, raw, a->world.palette);
                }
                a->flying_shapes[frame] = shape;
            }
        }
    }
    return true;
}

static void draw_panorama(const uint16_t *texture, const KiProjectedScreen8 *screen) {
    const int top = 8 + screen->vertical_shift;
    const int first = top > 0 ? top : 0;
    int solid = 240 + screen->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    if (solid > 240) {
        solid = 240;
    }
    int pan = screen->pan % KI_DESERT_ROOFTOP_PANORAMA_WIDTH;
    if (pan < 0) {
        pan += KI_DESERT_ROOFTOP_PANORAMA_WIDTH;
    }

    surface_t source =
        surface_make_linear((void *)texture, FMT_RGBA16, KI_DESERT_ROOFTOP_PANORAMA_WIDTH,
                            KI_DESERT_ROOFTOP_PANORAMA_HEIGHT);
    rdpq_mode_push();
    if (first > 0) {
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, 320, first);
    }
    if (solid < 240) {
        rdpq_set_mode_fill(RGBA32(0, 8, 0, 255));
        rdpq_fill_rectangle(0, solid, 320, 240);
    }
    if (first < solid) {
        int width = KI_DESERT_ROOFTOP_PANORAMA_WIDTH - pan;
        if (width > 320) {
            width = 320;
        }
        rdpq_set_mode_copy(false);
        rdpq_tex_blit(&source, 0, first,
                      &(rdpq_blitparms_t){
                          .s0 = pan,
                          .t0 = first - top,
                          .width = width,
                          .height = solid - first,
                      });
        if (width < 320) {
            rdpq_tex_blit(&source, width, first,
                          &(rdpq_blitparms_t){
                              .t0 = first - top,
                              .width = 320 - width,
                              .height = solid - first,
                          });
        }
    }
    rdpq_mode_pop();
}

int ki_projected_bind8(KiProjectedAdapter *a, void *image, size_t ni, void *interpolated, size_t nt,
                       void *half, size_t nh, void *references, size_t nr, const uint8_t *bundle,
                       size_t bytes, const uint8_t *palette, size_t palette_bytes) {
    if (!a) {
        return 0;
    }
    a->binding = 0;
    if (!image || !interpolated || !half || !references || ((uintptr_t)image & 7) ||
        ((uintptr_t)interpolated & 7) || ((uintptr_t)half & 7) || ((uintptr_t)references & 7) ||
        ni < PIXELS * 2 ||
        nt < align8(sizeof(KiProjectedDrawAsset)) + sizeof(KiProjectedDrawState) ||
        nh < align8(sizeof(KiProjectedMaterials)) + sizeof(KiProjectedScene) ||
        nr < sizeof(KiProjectedAsset)) {
        return 0;
    }
    memset(a, 0, sizeof *a);
    a->bgr = image;
    a->asset = references;
    a->graph = interpolated;
    a->state = (void *)((uint8_t *)interpolated + align8(sizeof *a->graph));
    a->materials = half;
    a->scene = (void *)((uint8_t *)half + align8(sizeof *a->materials));
    memset(a->scene, 0, sizeof *a->scene);
    if (!ki_projected_asset_open(a->asset, bundle, bytes, 8) ||
        !ki_projected_draw_asset_open(a->graph, a->asset) ||
        !ki_projected_draw_actor_tail8(a->graph) || !ki_projected_scene8_boot(&a->seed, a->asset)) {
        return 0;
    }
    ki_n64_audio_load_service();
    if (!ki_projected_materials_open(a->materials, a->asset)) {
        return 0;
    }
    ki_n64_audio_load_service();
    if (!ki_projected_screen8_open(&a->screen, a->asset) ||
        !ki_projected_world8_open(&a->world, a->asset) ||
        !ki_projected_palette7_open(&a->palette7, palette, palette_bytes)) {
        return 0;
    }
    ki_projected_palettes8(a->palette);
    a->binding = PROJECTED_BOUND8;
    return 1;
}

int ki_projected_attach_fall(KiProjectedAdapter *a, KiFallAsset *cache, const void *packet,
                             size_t bytes) {
    if (!bound(a)) {
        return 0;
    }
    a->fall = NULL;
    if (!cache || !ki_fall_open(cache, packet, bytes, 8)) {
        return 0;
    }
    a->fall = cache;
    return 1;
}

int ki_projected_reset(KiProjectedAdapter *a, KiGame *g, unsigned p1, unsigned p2, unsigned cpu) {
    if (!bound(a) || !g) {
        return 0;
    }
    KiProjectedRetained *r = &a->retained;
    r->layered = g->layered_scene;
    r->canyon = g->canyon_scene;
    r->motion = g->simulation.projected_motion;
    r->scene9 = g->projected_scene;
    r->scene7 = g->projected_scene7;
    r->scene6 = g->projected_scene6;
    r->flash = g->projected_flash;
    if (!ki_game_reset_desert_rooftop_players_from(g, p1, p2, cpu, &r->motion)) {
        return 0;
    }
    g->layered_scene = r->layered;
    g->canyon_scene = r->canyon;
    g->projected_scene = r->scene9;
    g->projected_scene7 = r->scene7;
    g->projected_scene6 = r->scene6;
    g->projected_flash = r->flash;
    return ki_game_desert_rooftop_scene_init(g, &a->seed);
}

bool ki_desert_rooftop_full_redraw(const KiProjectedAdapter *a, const KiGame *g) {
    return bound(a) && g->simulation.stage == KI1_STAGE_DESERT_ROOFTOP &&
           g->projected_scene8.initialized && !g->simulation.stage_fall_scene.disabled &&
           (!ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_GEOMETRY) ||
            (ki_desert_rooftop_rdp && a->materials_rgba)) &&
           (!ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_BACKDROP) ||
            (a->panorama_rgba && g->projected_scene8.screen.vertical_shift < 232)) &&
           (!ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_SCREEN_EFFECTS) || a->screen_effects_bgr);
}

/* The fall scene that replaces Desert Rooftop: background, actors, overlay. */
KI_ALWAYS_INLINE int desert_rooftop_fall_scene(KiProjectedAdapter *a, uint16_t *pixels,
                                               const KiGame *g, KiProjectedActorsDraw actors,
                                               void *context, KiProjectedConvert convert) {
    if (!a->fall) {
        return 0;
    }
    const KiProjectedFallScene *fall = &g->simulation.stage_fall_scene;
    if (!ki_feedback_region_mode && ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FALL_BACKGROUND)) {
        const uint16_t *source = ki_fall_background_pixels(a->fall, fall);
        if (source && KI_SP_VALUE(8, KI_SP_TO_RGBA, ki_n64_bgr555_to_rgba5551(source, pixels))) {
            if (!actors(pixels, g, 0, context) ||
                (ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FALL_OVERLAY) &&
                 !ki_fall_overlay_rgba(pixels, a->fall, fall))) {
                return 0;
            }
            data_cache_writeback_invalidate_all();
            return 1;
        }
    }
    if (!ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FALL_BACKGROUND)) {
        memset(a->bgr, 0, PIXELS * 2);
    } else if (!ki_fall_background(a->bgr, a->fall, fall)) {
        return 0;
    }
    if (!actors(a->bgr, g, 1, context)) {
        return 0;
    }
    if (ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FALL_OVERLAY) &&
        !ki_fall_overlay(a->bgr, a->fall, fall)) {
        return 0;
    }
    KI_SP_VOID(8, KI_SP_TO_RGBA, convert(a->bgr, pixels));
    return 1;
}

/* The software canvas: the incoming frame history, the backdrop and the screen
 * overlays. Returns 0 on failure. */
KI_ALWAYS_INLINE int desert_rooftop_history(KiProjectedAdapter *a, uint16_t *pixels,
                                            const KiProjectedScene8 *z) {
    /* Source partial screen writes require the incoming frame history. */
    KI_SP_VOID(8, KI_SP_TO_BGR,
               ki_n64_projected_history(a->bgr, pixels, KI1_STAGE_DESERT_ROOFTOP,
                                        z->screen.vertical_shift, 0,
                                        a->inverse ? a->inverse : to_bgr));
    if (!ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_BACKDROP)) {
        memset(a->bgr, 0, PIXELS * 2);
    } else if (!KI_SP_VALUE(8, KI_SP_SCREEN_BACKGROUND,
                            ki_projected_screen8_background(a->bgr, &a->screen, &z->screen))) {
        return 0;
    }
    if (ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_SCREEN_EFFECTS)) {
        for (unsigned i = 0; i < 3; ++i) {
            if (!KI_SP_VALUE(8, KI_SP_SCREEN_OVERLAY,
                             ki_projected_screen8_overlay(a->bgr, &a->screen, &z->screen, i))) {
                return 0;
            }
        }
    }
    return 1;
}

/* The simplified surfaces project their own corners. Root 2 still reads the
 * original points for the four corner details. */
KI_ALWAYS_INLINE void desert_rooftop_project_corners(KiProjectedAdapter *a, const KiGame *g,
                                                     const KiProjectedScene8 *z,
                                                     KiProjectedScene *scene) {
    const KiProjectedDrawNode *root = &a->graph->node[a->graph->root[2]];
    float corners[16][3];
    int32_t projected[16][3];
    uint16_t indices[16];
    unsigned count = 0;
    assert(root->count == 4);
    for (unsigned i = 0; i < root->count; ++i) {
        const KiProjectedDrawGroup *group = &a->graph->group[a->graph->link[root->first + i]];
        assert(group->count == 1);
        const KiProjectedDrawPrimitive *p =
            &a->graph->primitive[a->graph->group_link[group->first]];
        for (unsigned j = 0; j < 4; ++j) {
            indices[count] = p->point[j];
            memcpy(corners[count], z->world[p->point[j]], sizeof corners[count]);
            memcpy(projected[count], scene->projected[p->point[j]], sizeof projected[count]);
            ++count;
        }
    }
    ki_layered_project_count(&g->simulation.projected_motion.camera, corners, projected, count);
    for (unsigned i = 0; i < count; ++i) {
        memcpy(scene->projected[indices[i]], projected[i], sizeof projected[i]);
    }
}

/* The flying objects: queued or drawn directly, or drawn into the software
 * canvas with their shadows. Returns 0 on failure. */
KI_ALWAYS_INLINE int desert_rooftop_flying_objects(KiProjectedAdapter *a, uint16_t *pixels,
                                                   const KiProjectedScene8 *z,
                                                   KiProjectedScene *scene, const uint16_t *canvas,
                                                   bool compact, bool flying_queued) {
    if (canvas == pixels) {
        if (!flying_queued &&
            !KI_SP_VALUE(8, KI_SP_WORLD_OBJECTS, draw_flying_objects(pixels, a, z, !compact))) {
            return 0;
        }
    } else {
        scene->point_count = KI_DESERT_ROOFTOP_POINTS;
        memcpy(scene->projected, z->projected, sizeof z->projected);
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned shadow = 0; shadow < 2; ++shadow) {
                if (!KI_SP_VALUE(8, KI_SP_WORLD_OBJECTS,
                                 ki_projected_world8_draw(a->bgr, &a->world, &z->objects, scene, i,
                                                          shadow))) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

int ki_projected_compose(KiProjectedAdapter *a, uint16_t *pixels, const KiGame *g,
                         KiProjectedActorsDraw actors, void *context) {
    if (!bound(a) || !pixels || !g || !actors || g->simulation.stage != KI1_STAGE_DESERT_ROOFTOP ||
        !g->projected_scene8.initialized) {
        return 0;
    }
    KiProjectedConvert convert = a->convert ? a->convert : to_rgba;
    if (g->simulation.stage_fall_scene.disabled) {
        return desert_rooftop_fall_scene(a, pixels, g, actors, context, convert);
    }
    const KiProjectedScene8 *z = &g->projected_scene8;
    uint16_t *canvas = a->bgr;
    surface_t direct_target;
    bool direct_attached = false;
    const KiProjectedScreen8 *screen = &z->screen;
    bool backdrop = ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_BACKDROP);
    bool effects = ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_SCREEN_EFFECTS);
    bool geometry = ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_GEOMETRY);
    /* Once the camera drops below the deck, the shell can cover the fighter
     * still on the roof. The falling fighter is outside the shell. */
    bool actors_behind_roof =
        geometry && ki_projected_fall_below_deck(g->simulation.stage_fall_ticks,
                                                 g->simulation.projected_motion.origin[1]);
    bool compact = geometry && ki_desert_rooftop_rdp && ki_desert_rooftop_compact_geometry;
    bool flying_queued = false;
    if (ki_desert_rooftop_full_redraw(a, g)) {
        canvas = pixels;
        begin_display(&direct_target, pixels);
        direct_attached = true;
        if (backdrop) {
            KI_SP_VOID(8, KI_SP_SCREEN_BACKGROUND, draw_panorama(a->panorama_rgba, screen));
        } else {
            KI_SP_VOID(8, KI_SP_CLEAR, clear_display());
        }
        if (effects && !compact) {
            KI_SP_VOID(8, KI_SP_SCREEN_BACKGROUND, rdpq_detach_wait());
            direct_attached = false;
            KI_SP_VOID(8, KI_SP_SCREEN_OVERLAY, draw_screen_effects(pixels, a, screen));
        }
    }
    KiProjectedScene *scene = a->scene;
    if (canvas == a->bgr) {
        if (!desert_rooftop_history(a, pixels, z)) {
            return 0;
        }
    }
    if (actors_behind_roof) {
        if (direct_attached) {
            KI_SP_VOID(8, KI_SP_SCREEN_BACKGROUND, rdpq_detach_wait());
            direct_attached = false;
        }
        if (!KI_SP_VALUE(8, KI_SP_ACTORS, actors(canvas, g, canvas == a->bgr, context))) {
            return 0;
        }
    }
    if (geometry) {
        KiProjectedDrawStats stats = {0};
        scene->point_count = KI_DESERT_ROOFTOP_STATIC_POINTS;
        memcpy(scene->projected, z->projected, sizeof z->projected);
        if (compact && !ki_desert_rooftop_original_walls) {
            if (canvas == pixels) {
                desert_rooftop_project_corners(a, g, z, scene);
            } else {
                ki_layered_project_count(&g->simulation.projected_motion.camera, z->world,
                                         scene->projected, KI_DESERT_ROOFTOP_STATIC_POINTS);
            }
        }
        if (canvas == pixels && compact && !ki_desert_rooftop_original_walls) {
            const KiProjectedDrawNode *root = &a->graph->node[a->graph->root[2]];
            memcpy(a->state->order + root->first, a->graph->link + root->first,
                   root->count * sizeof *a->state->order);
            ki_projected_draw_begin(a->state, a->graph);
        } else {
            ki_projected_draw_state_init(a->state, a->graph);
            const KiProjectedDrawNode *root = &a->graph->node[a->graph->root[0]];
            for (unsigned i = 0; i < 8; ++i) {
                a->state->order[root->first + i] = a->graph->link[root->first + z->order[i]];
            }
        }
        KiProjectedDrawView view = {.palette = (const uint16_t (*)[16])a->palette,
                                    .palette_count = 20,
                                    .palette_stride = 64,
                                    .palette_sizes = sizes,
                                    .palette7 = &a->palette7};
        memcpy(view.origin, g->simulation.projected_motion.origin, sizeof view.origin);
        if (canvas == pixels) {
            ki_desert_rooftop_rdp_begin(pixels, a->materials_rgba, a->tile_materials,
                                        direct_attached);
            direct_attached = false;
        } else if (ki_desert_rooftop_rdp) {
            ki_projected_rdp_begin_bgr(a->bgr, KI1_STAGE_DESERT_ROOFTOP);
        }
        bool ok = true;
        for (unsigned i = 0; i < 3 && ok; ++i) {
            if (i == 0 && canvas == pixels && compact && !ki_desert_rooftop_original_walls &&
                KI_SP_VALUE(8, KI_SP_ROOT0,
                            ki_desert_rooftop_rdp_walls(canvas,
                                                        &g->simulation.projected_motion.camera,
                                                        ki_desert_rooftop_shaped_walls))) {
                continue;
            }
            if (i == 1 && canvas == pixels && compact && ki_desert_rooftop_shaped_walls) {
                continue;
            }
            if (i == 1 && canvas == pixels && compact &&
                KI_SP_VALUE(
                    8, KI_SP_ROOT1,
                    ki_desert_rooftop_rdp_floor(canvas, &g->simulation.projected_motion.camera))) {
                continue;
            }
            ok = KI_SP_VALUE(8, KI_SP_ROOT0 + i,
                             ki_projected_draw_root_materials(canvas, a->graph, a->state, scene,
                                                              &view, a->materials, i, &stats));
        }
        if (ok && canvas == pixels && compact && a->flying_pixels &&
            ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FLYING_OBJECTS)) {
            /* A software geometry fallback may have detached the framebuffer. */
            ki_desert_rooftop_rdp_resume();
            KI_SP_VOID(8, KI_SP_WORLD_OBJECTS, queue_flying_objects(a, z));
            flying_queued = true;
        }
        if (ki_desert_rooftop_rdp &&
            !ki_projected_rdp_end(g->simulation.tick, &stats.edge_writes)) {
            return 0;
        }
        if (!ok) {
            return 0;
        }
    }
    if (direct_attached) {
        KI_SP_VOID(8, KI_SP_SCREEN_BACKGROUND, rdpq_detach_wait());
    }
    if (canvas == pixels && compact && effects) {
        KiProjectedScreen8 unobstructed = *screen;
        int top = (g->simulation.projected_motion.camera.value[11] >> 16) + 128;
        for (unsigned i = 0; i < 3; ++i) {
            if (unobstructed.y[i] + KI_DESERT_ROOFTOP_EFFECT_ROWS > top) {
                unobstructed.y[i] = 240;
            }
        }
        KI_SP_VOID(8, KI_SP_SCREEN_OVERLAY, draw_screen_effects(pixels, a, &unobstructed));
    }
    if (ki_desert_rooftop_layer(KI_DESERT_ROOFTOP_FLYING_OBJECTS)) {
        if (!desert_rooftop_flying_objects(a, pixels, z, scene, canvas, compact, flying_queued)) {
            return 0;
        }
    }
    if (canvas == a->bgr) {
        KI_SP_VOID(8, KI_SP_TO_RGBA, convert(a->bgr, pixels));
    }
    unsigned flags = actors_behind_roof ? KI_PROJECTED_ACTORS_FALL_VICTIM : 0;
    return KI_SP_VALUE(8, KI_SP_ACTORS, actors(pixels, g, flags, context));
}
