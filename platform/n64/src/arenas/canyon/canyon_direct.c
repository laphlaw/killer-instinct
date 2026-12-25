#include <libdragon.h>
#include <string.h>
#include "canyon_direct.h"
#include "canyon_layers.h"
#include "canyon_quality.h"
#include "canyon_sky.h"
#include "core/effects/hit_effects.h"
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/arenas/layered/layered_object_source.h"
#include "core/render/fighters.h"
#include "core/stages.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include "platform/n64/src/render/display/surface_format.h"
#include "platform/n64/src/audio/audio.h"

enum {
    WIDTH = 320,
    HEIGHT = 240,
    BLEND_ROWS = KI_CANYON_HORIZON_ROWS,
    OBJECT_ROWS = 51,
    OBJECT_QUADS = WIDTH / 4
};

enum { ANCHOR_WIDTH = 120, ANCHOR_HEIGHT = 218, ANCHOR_PITCH = 120, ASSET_BASE = 0x88600000u };

static uint32_t read_le32(const uint8_t *p) {
    return ki_fx_le16(p) | (uint32_t)ki_fx_le16(p + 2) << 16;
}

static const uint8_t *panorama_words(const KiLayeredAsset *asset) {
    const uint32_t base = read_le32(asset->bundle + 4);
    assert(base >= 0x88600000);
    unsigned offset = base - 0x88600000;
    assert(offset <= asset->bytes &&
           (BLEND_ROWS + KI_CANYON_PANORAMA_ROWS) * KI_CANYON_PANORAMA_WIDTH * 2 <=
               asset->bytes - offset);
    assert(asset->fields[0] == KI_CANYON_PANORAMA_WIDTH * 2 && asset->fields[1] == BLEND_ROWS &&
           asset->fields[2] == KI_CANYON_PANORAMA_TOP &&
           asset->fields[3] == KI_CANYON_PANORAMA_ROWS && asset->fields[4] == 0 &&
           asset->fields[5] == 60 && asset->fields[6] == BLEND_ROWS);
    return asset->bundle + offset;
}

typedef struct {
    uint16_t first, end, offset;
} BlendSpan;

typedef struct {
    uint16_t x, color;
} BlendEdge;

typedef struct {
    uint16_t span, edge;
} BlendRow;

typedef struct {
    BlendRow rows[BLEND_ROWS + 1];
    BlendSpan spans[80];
    BlendEdge edges[KI_CANYON_PANORAMA_WIDTH];
    uint16_t words[8500];
} CanyonBlend;

typedef struct {
    uint8_t left, right;
} ObjectSpan;

typedef struct {
    uint8_t count;
    ObjectSpan spans[4];
} ObjectRow;

typedef struct {
    const uint8_t *pixels;
    ObjectRow rows[OBJECT_ROWS];
} ObjectImage;

enum { NATIVE_SCENERY_QUADS = 4700 };

typedef struct {
    uint16_t row_start[4][OBJECT_ROWS];
    uint64_t samples[NATIVE_SCENERY_QUADS];
} NativeScenery;

enum { DECK_POSES = 32, DECK_LOGS = 40, DECK_TEXTURE_BYTES = 65536, CI8_TMEM_BYTES = 2048 };

typedef struct {
    uint8_t *pixels;
    int16_t origin_x, origin_y;
    uint16_t width, height, pitch;
    uint16_t original_width, original_height;
    float texel_scale_x, texel_scale_y;
} CanyonSprite;

typedef struct {
    CanyonSprite anchor, deck[DECK_POSES];
    bool anchor_ready, deck_ready, anchor_half, deck_tile_fit;
    const uint8_t *anchor_group, *deck_group;
    unsigned anchor_bytes, deck_bytes;
    _Alignas(16) uint16_t palette[256];
    _Alignas(16) uint8_t anchor_pixels[ANCHOR_HEIGHT * ANCHOR_PITCH];
    _Alignas(16) uint8_t deck_pixels[DECK_TEXTURE_BYTES];
} CanyonTextures;

typedef struct {
    CanyonBlend blend;
    ObjectImage objects[4];
    CanyonTextures textures;
    KiCanyonHorizon horizon;
    bool horizon_ready;
} CanyonDirectWorkspace;

_Static_assert(sizeof(CanyonDirectWorkspace) <= 154112, "Canyon retained workspace");

static CanyonDirectWorkspace *direct_cache;
static const KiColiseumAdapter *prepared;

DEFINE_RSP_UCODE(rsp_coliseum_scenery);
static uint32_t coliseum_scenery_overlay;

typedef struct {
    uintptr_t source, target;
    unsigned bytes, reserved;
} ColiseumRspScenerySpan;

_Static_assert(sizeof(ColiseumRspScenerySpan) == 16, "Reactor scenery command ABI");

/* Canonical variants hold at most 62 nonempty spans each. */
typedef struct {
    ColiseumRspScenerySpan spans[256];
} ColiseumRspSceneryPacket;

static bool coliseum_rsp_scenery(uint16_t *pixels, const NativeScenery *native,
                                 const KiLayeredScene *scene, const ObjectImage images[4],
                                 int shake, bool rear_fence, ColiseumRspSceneryPacket *packet) {
    if (!coliseum_scenery_overlay) {
        return false;
    }
    unsigned spans = 0, first_row = HEIGHT, last_row = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const KiLayeredObject *object = &scene->draw_objects[i];
        assert(object->width == WIDTH && object->height == OBJECT_ROWS);
        int x = object->x - WIDTH / 2, y = object->y;
        if (y + OBJECT_ROWS <= 0 || x >= WIDTH || x + WIDTH <= 0 || y > HEIGHT - 1 - OBJECT_ROWS) {
            continue;
        }
        unsigned variant = (unsigned)object->x & 3;
        const ObjectImage *image = &images[variant];
        x &= ~3;
        const unsigned first_y = y < 0 ? -y : 0;
        const unsigned left = x < 0 ? -x / 4 : 0;
        const unsigned right = x > 0 ? (WIDTH - x) / 4 : OBJECT_QUADS;
        for (unsigned sy = first_y; sy < OBJECT_ROWS; ++sy) {
            unsigned row_y = y + (int)sy + shake;
            const ObjectRow *row = &image->rows[sy];
            if (row_y >= HEIGHT || !row->count) {
                continue;
            }
            if (row_y < first_row) {
                first_row = row_y;
            }
            if (row_y + 1 > last_row) {
                last_row = row_y + 1;
            }
            unsigned index = native->row_start[variant][sy];
            for (unsigned j = 0; j < row->count; ++j) {
                unsigned first = row->spans[j].left, end = row->spans[j].right;
                unsigned span_first = first, sample_base = index;
                index += end - first;
                if (first < left) {
                    first = left;
                }
                if (end > right) {
                    end = right;
                }
                if (first >= end) {
                    continue;
                }
                const uint64_t *source = &native->samples[sample_base + first - span_first];
                const unsigned length = (end - first) * 8;
                unsigned screen_x = x + (int)(first * 4);
                assert(screen_x < WIDTH && screen_x + length / 2 <= WIDTH);
                if (spans == sizeof packet->spans / sizeof packet->spans[0]) {
                    return false;
                }
                packet->spans[spans++] = (ColiseumRspScenerySpan){
                    PhysicalAddr(source), PhysicalAddr(pixels + row_y * WIDTH + screen_x), length,
                    0};
            }
        }
    }
    if (!spans) {
        return false;
    }
    /* Publish earlier CPU plasma and descriptors before the overlay reads.
     * RDP backdrop and deferred audio already passed their ordinary fence. */
    data_cache_writeback_invalidate_all();

    rspq_write(coliseum_scenery_overlay, 0, PhysicalAddr(packet->spans), spans,
               PhysicalAddr(pixels + first_row * WIDTH), (last_row - first_row) * WIDTH * 2);
    /* Rear commands follow the synchronous scenery DMAs in queue order.
     * Without a rear pass the CPU needs the scenery fence here. */
    if (!rear_fence) {
        rspq_wait();
    }
    return true;
}

unsigned ki_n64_canyon_layers =
    KI_CANYON_ALL_LAYERS & ~((1u << KI_CANYON_SCENERY) | (1u << KI_CANYON_BIRDS));
unsigned ki_n64_canyon_quality = 4;
bool ki_n64_canyon_anchors_rdp = true;
bool ki_n64_canyon_deck_rdp = true;
bool ki_n64_canyon_deck_tile_fit = true;
bool ki_n64_canyon_horizon_rdp = true;
bool ki_n64_canyon_rock_half;
bool ki_n64_canyon_ground_shadows = false;

static bool decode_sprite(CanyonSprite *sprite, uint8_t *pixels, size_t capacity,
                          const uint8_t *group, size_t bytes, unsigned frame) {
    unsigned offset = read_le32(group + 8 + frame * 4);
    if (offset > bytes || bytes - offset < 8) {
        return false;
    }
    const uint8_t *raw = group + offset;
    unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    if (!width || !height || width > ANCHOR_WIDTH || height > ANCHOR_HEIGHT) {
        return false;
    }
    unsigned pitch = (width + 7) & ~7u;
    unsigned footprint = pitch * height;
    if (footprint > capacity) {
        return false;
    }
    *sprite = (CanyonSprite){
        .pixels = pixels,
        .origin_x = (int16_t)ki_fx_le16(raw),
        .origin_y = (int16_t)ki_fx_le16(raw + 2),
        .width = width,
        .height = height,
        .pitch = pitch,
        .original_width = width,
        .original_height = height,
        .texel_scale_x = 1.0f,
        .texel_scale_y = 1.0f,
    };
    memset(pixels, 0, footprint);
    const uint8_t *row = raw + 8, *end = group + bytes;
    for (unsigned y = height; y > 0; --y) {
        if (row == end || !*row || *row > end - row) {
            return false;
        }
        const uint8_t *next = row + *row;
        uint8_t *out = pixels + (y - 1) * pitch;
        unsigned x = 0;
        for (const uint8_t *p = row + 1; p < next;) {
            if (next - p < 3) {
                return false;
            }
            unsigned count = p[2];
            x += p[1];
            p += 3;
            const unsigned left = next - p;
            if (count > left || x + count > width) {
                return false;
            }
            for (unsigned i = 0; i < count; ++i) {
                out[x++] = (p[i] >> 1) + 1;
            }
            p += count;
        }
        row = next;
    }
    return true;
}

static void halve_anchor_texture(CanyonSprite *sprite) {
    assert(sprite->width == 106 && sprite->height == 218);
    const unsigned width = sprite->width / 2, height = sprite->height / 2;
    const unsigned pitch = (width + 7) & ~7u;
    // Compact in place. Keep a covered sample from each 2x2 block so the
    // original thin ropes are still visible with a one-bit alpha palette.
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t *top = sprite->pixels + 2 * y * sprite->pitch;
        const uint8_t *bottom = top + sprite->pitch;
        uint8_t *out = sprite->pixels + y * pitch;
        for (unsigned x = 0; x < width; ++x) {
            unsigned i = 2 * x;
            uint8_t sample = top[i];
            if (!sample) {
                sample = top[i + 1];
            }
            if (!sample) {
                sample = bottom[i];
            }
            if (!sample) {
                sample = bottom[i + 1];
            }
            out[x] = sample;
        }
        memset(out + width, 0, pitch - width);
    }
    sprite->width = width;
    sprite->height = height;
    sprite->pitch = pitch;
    sprite->texel_scale_x = sprite->texel_scale_y = 2.0f;
    data_cache_hit_writeback(sprite->pixels, pitch * height);
}

static void prepare_anchor(CanyonTextures *textures, bool half) {
    textures->anchor_half = half;
    textures->anchor_ready =
        textures->anchor_group &&
        decode_sprite(&textures->anchor, textures->anchor_pixels, sizeof textures->anchor_pixels,
                      textures->anchor_group, textures->anchor_bytes, 0);
    if (!textures->anchor_ready) {
        return;
    }
    if (textures->anchor_half) {
        halve_anchor_texture(&textures->anchor);
    } else {
        data_cache_hit_writeback(textures->anchor_pixels, sizeof textures->anchor_pixels);
    }
    debugf("CANYON_ROCK_TEXTURE half=%u width=%u height=%u\n", textures->anchor_half,
           textures->anchor.width, textures->anchor.height);
}

static void fit_deck_texture(CanyonSprite *sprite) {
    const unsigned width = (sprite->width * 7 + 4) / 8;
    const unsigned height = (sprite->height * 7 + 4) / 8;
    const unsigned pitch = (width + 7) & ~7u;
    assert(pitch * height <= CI8_TMEM_BYTES);
    // Point-sample into the start of the decoded texture. Every source read
    // is at or after its destination, so compaction needs no second buffer.
    unsigned columns[ANCHOR_WIDTH];
    for (unsigned x = 0; x < width; ++x) {
        columns[x] = ((2 * x + 1) * sprite->width) / (2 * width);
    }
    for (unsigned y = 0; y < height; ++y) {
        unsigned row = ((2 * y + 1) * sprite->height) / (2 * height);
        const uint8_t *in = sprite->pixels + row * sprite->pitch;
        uint8_t *out = sprite->pixels + y * pitch;
        for (unsigned x = 0; x < width; ++x) {
            out[x] = in[columns[x]];
        }
        memset(out + width, 0, pitch - width);
    }
    sprite->width = width;
    sprite->height = height;
    sprite->pitch = pitch;
    sprite->texel_scale_x = (float)sprite->original_width / width;
    sprite->texel_scale_y = (float)sprite->original_height / height;
}

static void prepare_deck(CanyonTextures *textures, bool fit) {
    textures->deck_tile_fit = fit;
    textures->deck_ready = false;
    if (!textures->deck_group) {
        return;
    }
    unsigned used = 0, reduced = 0;
    for (unsigned i = 0; i < DECK_POSES; ++i) {
        CanyonSprite *sprite = &textures->deck[i];
        if (!decode_sprite(sprite, textures->deck_pixels + used, DECK_TEXTURE_BYTES - used,
                           textures->deck_group, textures->deck_bytes, i)) {
            return;
        }
        if (textures->deck_tile_fit && sprite->pitch * sprite->height > CI8_TMEM_BYTES) {
            fit_deck_texture(sprite);
            ++reduced;
        }
        used += (sprite->pitch * sprite->height + 15) & ~15u;
        if (used > DECK_TEXTURE_BYTES) {
            return;
        }
    }
    textures->deck_ready = true;
    data_cache_hit_writeback(textures->deck_pixels, used);
    debugf("CANYON_DECK_TEXTURES fit=%u reduced=%u bytes=%u\n", textures->deck_tile_fit, reduced,
           used);
}

static void prepare_textures(CanyonTextures *textures, const KiLayeredAsset *asset, bool half,
                             bool fit) {
    textures->anchor_ready = textures->deck_ready = false;
    textures->anchor_half = half;
    textures->deck_tile_fit = fit;
    textures->anchor_group = NULL;
    textures->deck_group = NULL;
    const uint8_t *bank = asset->bundle;
    uint32_t palette = (read_le32(bank) & ~7u) - ASSET_BASE;
    uint32_t deck = read_le32(bank + 8) - ASSET_BASE;
    if (asset->bytes < 256 || palette > asset->bytes - 256 || deck > asset->bytes - 12) {
        return;
    }
    unsigned deck_bytes = read_le32(bank + deck + 4);
    if (deck_bytes > asset->bytes - deck - 12 || deck_bytes < 8 + DECK_POSES * 4) {
        return;
    }
    const uint8_t *anchors = bank + deck + deck_bytes;
    unsigned anchor_bytes = read_le32(anchors + 4);
    memset(textures->palette, 0, sizeof textures->palette);
    for (unsigned i = 0; i < 128; ++i) {
        textures->palette[i + 1] = ki_fx_rgba(ki_fx_le16(bank + palette + i * 2));
    }
    data_cache_hit_writeback(textures->palette, sizeof textures->palette);

    if (anchor_bytes >= 12 && anchor_bytes <= asset->bytes - (anchors - bank)) {
        textures->anchor_group = anchors;
        textures->anchor_bytes = anchor_bytes;
        prepare_anchor(textures, half);
    }

    if (ki_fx_le16(bank + deck + 2) != DECK_POSES) {
        return;
    }
    textures->deck_group = bank + deck;
    textures->deck_bytes = deck_bytes;
    prepare_deck(textures, fit);
}

typedef struct {
    const CanyonSprite *sprite;
    float left, top, scale_x, scale_y;
    bool mirrored;
} CanyonSpriteDraw;

static bool append_sprite(CanyonSpriteDraw *draws, unsigned *count, const CanyonSprite *sprite,
                          const int32_t point[3], bool mirrored, float raster_scale) {
    int scale = point[2] >> 9;
    if (scale < 512 || scale > 32768) {
        return false;
    }
    int facing = mirrored ? -1 : 1;
    int xq = (point[0] >> 8) * 16 + 2048 - facing * sprite->origin_x * scale;
    int yq = (point[1] >> 8) * 16 + 2048 + sprite->origin_y * scale;
    int x = xq >> 12, bottom = (yq >> 12) + 1;
    unsigned phase = (xq & 4095) ^ (mirrored ? 4095 : 0);
    int width = (phase + sprite->original_width * scale) >> 12;
    int height = (sprite->original_height * scale) >> 12;
    int left = mirrored ? x - width + 1 : x;
    if (!width || !height || left >= WIDTH || left + width <= 0 || bottom <= 0 ||
        bottom - height >= HEIGHT) {
        return true;
    }
    float factor = scale * (1.0f / 4096.0f);
    float output_scale = factor * raster_scale;
    draws[(*count)++] =
        (CanyonSpriteDraw){sprite,
                           (mirrored ? x + 1 - sprite->original_width * factor : x) * raster_scale,
                           (bottom - sprite->original_height * factor) * raster_scale,
                           output_scale * sprite->texel_scale_x,
                           output_scale * sprite->texel_scale_y,
                           mirrored};
    return true;
}

static void upload_deck_texture(const surface_t *image) {
    /* Match the SDK whole-surface CI8 LOAD_BLOCK path for pitches below
     * 11 RDP words, where its DXT limit cannot be reached within TMEM. */
    static const rdpq_tileparms_t tile_parms = {0};
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), FMT_RGBA16, image->width / 2,
                               image->height);
    rdpq_set_tile(TILE1, FMT_RGBA16, 0, 0, NULL);
    rdpq_set_tile(TILE0, FMT_CI8, 0, image->stride, &tile_parms);
    rdpq_load_block(TILE1, 0, 0, image->width * image->height / 2, image->stride);
    rdpq_set_tile_size_fx(TILE0, 0, 0, image->width * 4, image->height * 4);
}

static void queue_sprites(CanyonTextures *textures, const CanyonSpriteDraw *draws, unsigned count,
                          bool deck_draw) {
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    ki_trial_combiner();
    rdpq_mode_alphacompare(1);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut(textures->palette, 0, 256);
    const CanyonSprite *resident = NULL;
    for (unsigned i = 0; i < count; ++i) {
        const CanyonSpriteDraw draw = draws[i];
        const CanyonSprite *sprite = draw.sprite;
        surface_t image =
            surface_make_linear(sprite->pixels, FMT_CI8, sprite->pitch, sprite->height);
        if (!draw.mirrored && sprite->pitch * sprite->height <= CI8_TMEM_BYTES) {
            if (resident != sprite) {
                if (deck_draw && sprite->pitch < 88 && sprite->pitch % 8 == 0 &&
                    sprite->height < 512) {
                    upload_deck_texture(&image);
                } else {
                    rdpq_tex_upload(TILE0, &image, NULL);
                }
                resident = sprite;
            }
            rdpq_texture_rectangle_scaled(
                TILE0, draw.left, draw.top, draw.left + sprite->width * draw.scale_x,
                draw.top + sprite->height * draw.scale_y, 0, 0, sprite->width, sprite->height);
        } else {
            rdpq_tex_blit(&image, draw.left, draw.top,
                          &(rdpq_blitparms_t){
                              .width = sprite->width,
                              .flip_x = draw.mirrored,
                              .scale_x = draw.scale_x,
                              .scale_y = draw.scale_y,
                          });
            resident = NULL;
        }
    }
    rdpq_mode_pop();
}

void ki_fighters_prepare_early(KiSurface *frame, const KiGame *game);

static unsigned draw_foreground_rdp(const surface_t *frame, const KiLayeredAsset *asset,
                                    const int32_t points[44][3], unsigned layers, unsigned quality,
                                    surface_t *actor_target, const KiGame *game,
                                    bool *fighters_prepared) {
    CanyonTextures *textures = &direct_cache->textures;
    CanyonSpriteDraw draws[2 + DECK_LOGS];
    unsigned count = 0, handled = 0;
    if (ki_n64_canyon_anchors_rdp && ki_canyon_layer_enabled(layers, KI_CANYON_ANCHORS) &&
        textures->anchor_half != ki_n64_canyon_rock_half) {
        prepare_anchor(textures, ki_n64_canyon_rock_half);
    }
    if (ki_n64_canyon_deck_rdp && ki_canyon_layer_enabled(layers, KI_CANYON_DECK) &&
        textures->deck_tile_fit != ki_n64_canyon_deck_tile_fit) {
        prepare_deck(textures, ki_n64_canyon_deck_tile_fit);
    }
    const float scale = quality * 0.25f;
    if (ki_n64_canyon_anchors_rdp && textures->anchor_ready &&
        ki_canyon_layer_enabled(layers, KI_CANYON_ANCHORS)) {
        if (append_sprite(draws, &count, &textures->anchor, points[2], false, scale) &&
            append_sprite(draws, &count, &textures->anchor, points[3], true, scale)) {
            handled |= 1u << KI_CANYON_ANCHORS;
        } else {
            count = 0;
        }
    }
    const unsigned anchor_draws = count;
    if (ki_n64_canyon_deck_rdp && textures->deck_ready &&
        ki_canyon_layer_enabled(layers, KI_CANYON_DECK)) {
        unsigned i = 4;
        for (; i < 4 + DECK_LOGS; ++i) {
            int column = (points[i][0] >> 16) - 16;
            if (column < 0) {
                column = 0;
            }
            if (column > 287) {
                column = 287;
            }
            unsigned pose = (unsigned)(column / 10) ^ 31;
            if (!append_sprite(draws, &count, &textures->deck[pose], points[i], false, scale)) {
                break;
            }
        }
        if (i == 4 + DECK_LOGS) {
            handled |= 1u << KI_CANYON_DECK;
        } else {
            count = anchor_draws;
        }
    }
    // Rear anchors have to be painted before the deck even when only the deck uses the RDP.
    if ((handled & (1u << KI_CANYON_DECK)) && (layers & (1u << KI_CANYON_ANCHORS)) &&
        !(handled & (1u << KI_CANYON_ANCHORS))) {
        ki_n64_canyon_rgba_foreground(frame->buffer, asset, points, 0, 1u << KI_CANYON_ANCHORS,
                                      quality);
        handled |= 1u << KI_CANYON_ANCHORS;
    }
    if (!count) {
        return handled;
    }

    data_cache_writeback_invalidate_all();
    rdpq_attach(frame, NULL);
    queue_sprites(textures, draws, count, true);
    if (actor_target) {
        rdpq_detach();
        rspq_flush();
        ki_fighters_prepare_early(actor_target, game);
        /* Finish the deck draw before the CPU painters touch the pixels. */
        rspq_wait();
        *fighters_prepared = true;
    } else {
        rdpq_detach_wait();
    }
    static bool reported_anchors, reported_deck;
    if (anchor_draws && !reported_anchors) {
        debugf("CANYON_ROCK_RDP_DRAW anchors=%u\n", anchor_draws);
        reported_anchors = true;
    }
    if (count > anchor_draws && !reported_deck) {
        debugf("CANYON_DECK_RDP_DRAW logs=%u\n", count - anchor_draws);
        reported_deck = true;
    }
    return handled;
}

static void prepare_blend(CanyonBlend *cache, const uint8_t *source) {
    // The first nonzero panorama pixel blends with the sky. All later
    // pixels in that column replace it, even when the source is zero.
    uint8_t seen[KI_CANYON_PANORAMA_WIDTH] = {0};
    unsigned spans = 0, edges = 0, words = 0;
    for (unsigned y = 0; y < BLEND_ROWS; ++y) {
        cache->rows[y] = (BlendRow){spans, edges};
        const uint8_t *raw = source + y * KI_CANYON_PANORAMA_WIDTH * 2;
        unsigned x = 0;
        while (x < KI_CANYON_PANORAMA_WIDTH) {
            if (seen[x]) {
                unsigned start = x, offset = words;
                do {
                    assert(words < sizeof cache->words / sizeof *cache->words);
                    cache->words[words++] = ki_fx_rgba(ki_fx_le16(raw + x++ * 2));
                } while (x < KI_CANYON_PANORAMA_WIDTH && seen[x]);
                assert(spans < sizeof cache->spans / sizeof *cache->spans);
                cache->spans[spans++] = (BlendSpan){start, x, offset};
                continue;
            }
            unsigned color = ki_fx_le16(raw + x * 2);
            if (color) {
                assert(edges < KI_CANYON_PANORAMA_WIDTH);
                cache->edges[edges++] = (BlendEdge){x, color & 0x7bde};
                seen[x] = 1;
            }
            ++x;
        }
    }
    cache->rows[BLEND_ROWS] = (BlendRow){spans, edges};
}

static bool prepare_horizon(KiCanyonHorizon *horizon, const uint8_t *source) {
    bool covered[KI_CANYON_PANORAMA_WIDTH] = {false};
    unsigned extent = 0, offset = 0;
    for (unsigned band = 0; band < KI_CANYON_HORIZON_BANDS; ++band) {
        unsigned row = band * KI_CANYON_HORIZON_BAND_ROWS;
        unsigned rows = KI_CANYON_HORIZON_ROWS - row;
        if (rows > KI_CANYON_HORIZON_BAND_ROWS) {
            rows = KI_CANYON_HORIZON_BAND_ROWS;
        }
        const uint8_t *raw = source + row * KI_CANYON_PANORAMA_WIDTH * 2;
        for (unsigned y = 0; y < rows; ++y) {
            const uint8_t *line = raw + y * KI_CANYON_PANORAMA_WIDTH * 2;
            for (unsigned x = KI_CANYON_PANORAMA_WIDTH; x > extent; --x) {
                if (ki_fx_le16(line + (x - 1) * 2)) {
                    extent = x;
                    break;
                }
            }
        }
        unsigned width = (extent + 3) & ~3u;
        if (offset + width * rows > sizeof horizon->pixels / sizeof horizon->pixels[0]) {
            return false;
        }
        horizon->bands[band].width = width;
        horizon->bands[band].offset = offset;
        for (unsigned y = 0; y < rows; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                unsigned raw_color = ki_fx_le16(raw + (y * KI_CANYON_PANORAMA_WIDTH + x) * 2);
                color_t color = color_from_packed16(ki_fx_rgba(raw_color));
                color.a = covered[x] ? 255 : raw_color ? 128 : 0;
                horizon->pixels[offset++] = color_to_packed32(color);
                covered[x] |= raw_color != 0;
            }
        }
    }
    data_cache_hit_writeback(horizon->pixels, offset * sizeof horizon->pixels[0]);
    return true;
}

static bool prepare_object_rows(ObjectImage images[4], const KiLayeredAsset *asset) {
    const unsigned bytes = OBJECT_ROWS * WIDTH * 2;
    for (unsigned variant = 0; variant < 4; ++variant) {
        const uint32_t address = read_le32(asset->bundle + 0x30 + variant * 4);
        if (address < 0x88600000) {
            return false;
        }
        unsigned offset = address - 0x88600000 + 8;
        if (offset > asset->bytes || bytes > asset->bytes - offset) {
            return false;
        }
        ObjectImage *image = &images[variant];
        image->pixels = asset->bundle + offset;
        for (unsigned y = 0; y < OBJECT_ROWS; ++y) {
            ObjectRow *row = &image->rows[y];
            row->count = 0;
            const uint8_t *line = image->pixels + y * WIDTH * 2;
            for (unsigned col = 0; col < OBJECT_QUADS;) {
                const uint8_t *p = line + col * 8;
                if (!(read_le32(p) | read_le32(p + 4))) {
                    ++col;
                    continue;
                }
                unsigned first = col++;
                while (col < OBJECT_QUADS) {
                    p = line + col * 8;
                    if (!(read_le32(p) | read_le32(p + 4))) {
                        break;
                    }
                    ++col;
                }
                if (row->count == sizeof row->spans / sizeof *row->spans) {
                    return false;
                }
                row->spans[row->count++] = (ObjectSpan){first, col};
            }
        }
    }
    return true;
}

static void release_coliseum_panorama_commands(void);

void ki_n64_canyon_direct_release(void) {
    release_coliseum_panorama_commands();
    if (coliseum_scenery_overlay) {
        rspq_wait();
        rspq_overlay_unregister(coliseum_scenery_overlay);
        coliseum_scenery_overlay = 0;
    }
    prepared = NULL;
    direct_cache = NULL;
}

void ki_n64_canyon_direct_prepare(KiColiseumAdapter *adapter, void *workspace, size_t bytes) {
    ki_n64_canyon_direct_release();
    if (!ki_n64_canyon_sky_bound(&adapter->asset)) {
        return;
    }
    assert(workspace && !((uintptr_t)workspace & 15) && bytes >= sizeof(CanyonDirectWorkspace));
    CanyonDirectWorkspace *cache = workspace;
    if (!prepare_object_rows(cache->objects, &adapter->asset)) {
        return;
    }
    const bool service = ki_n64_audio_load_yields();
    if (service) {
        ki_n64_audio_load_service();
    }
    prepare_textures(&cache->textures, &adapter->asset, ki_n64_canyon_rock_half,
                     ki_n64_canyon_deck_tile_fit);
    if (service) {
        ki_n64_audio_load_service();
    }
    const uint8_t *source = panorama_words(&adapter->asset);
    prepare_blend(&cache->blend, source);
    if (service) {
        ki_n64_audio_load_service();
    }
    cache->horizon_ready = prepare_horizon(&cache->horizon, source);
    if (service) {
        ki_n64_audio_load_service();
    }
    const uint8_t *pan = source + BLEND_ROWS * KI_CANYON_PANORAMA_WIDTH * 2;
    assert(!((uintptr_t)adapter->scratch & 63));
    for (unsigned i = 0; i < KI_CANYON_PANORAMA_ROWS * KI_CANYON_PANORAMA_WIDTH; ++i) {
        unsigned color = ki_fx_le16(pan + i * 2);
        assert(!(color & 0x8000));
        adapter->scratch[i] = ki_fx_rgba(color);
        if (service && (i & 8191u) == 8191u) {
            ki_n64_audio_load_service();
        }
    }
    ki_n64_canyon_rgba_bind(adapter->asset.bundle);
    direct_cache = cache;
    prepared = adapter;
}

static void draw_blend(uint16_t *pixels, int shift, int shake) {
    const CanyonBlend *blend = &direct_cache->blend;
    const int right = shift + WIDTH;
    for (unsigned y = 0; y < BLEND_ROWS; ++y) {
        uint16_t *out = pixels + (KI_CANYON_HORIZON_TOP + shake + y) * WIDTH;
        const BlendRow row = blend->rows[y], next = blend->rows[y + 1];
        for (unsigned i = row.span; i < next.span; ++i) {
            const BlendSpan span = blend->spans[i];
            const int start = span.first < shift ? shift : span.first;
            const int end = span.end > right ? right : span.end;
            if (start < end) {
                memcpy(out + start - shift, blend->words + span.offset + start - span.first,
                       (end - start) * 2);
            }
        }
        for (unsigned i = row.edge; i < next.edge; ++i) {
            const BlendEdge edge = blend->edges[i];
            unsigned x = edge.x - shift;
            if (x < WIDTH) {
                out[x] = ki_fx_rgba((edge.color + (ki_fx_bgr(out[x]) & 0x7bde)) >> 1);
            }
        }
    }
}

typedef uint64_t PixelQuad __attribute__((may_alias));

static inline uint64_t reverse_lanes(uint64_t word) {
    word = word << 32 | word >> 32;
    return ((word & UINT64_C(0xffff0000ffff0000)) >> 16) |
           ((word & UINT64_C(0x0000ffff0000ffff)) << 16);
}

static inline __attribute__((always_inline)) void
paint_objects(uint16_t *rgba, const KiLayeredAsset *asset, const KiLayeredScene *scene,
              const ObjectImage images[4], int shake, const NativeScenery *native) {
    const uint64_t ones = UINT64_C(0x0001000100010001);
    const uint64_t bit15 = UINT64_C(0x8000800080008000);
    const uint64_t carries = UINT64_C(0x8420842084208420);
    uint64_t high_bits = 0;
    unsigned first_row = HEIGHT, last_row = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const KiLayeredObject *o = &scene->draw_objects[i];
        assert(o->width == WIDTH && o->height == OBJECT_ROWS);
        int x = o->x - WIDTH / 2, y = o->y;
        if (y + OBJECT_ROWS <= 0 || x >= WIDTH || x + WIDTH <= 0 || y > HEIGHT - 1 - OBJECT_ROWS) {
            continue;
        }
        unsigned first_y = y < 0 ? -y : 0;
        x &= ~3;
        unsigned left = x < 0 ? -x / 4 : 0;
        unsigned right = x > 0 ? (WIDTH - x) / 4 : OBJECT_QUADS;
        const unsigned variant = (unsigned)o->x & 3;
        const ObjectImage *image = &images[variant];
        const uint64_t *packed =
            ki_n64_layered_object_source_words(asset, image->pixels, OBJECT_ROWS * WIDTH * 2);
        for (unsigned source_y = first_y; source_y < OBJECT_ROWS; ++source_y) {
            unsigned draw_y = y + (int)source_y + shake;
            const ObjectRow *row = &image->rows[source_y];
            if (draw_y >= HEIGHT || !row->count) {
                continue;
            }
            if (draw_y < first_row) {
                first_row = draw_y;
            }
            if (draw_y + 1 > last_row) {
                last_row = draw_y + 1;
            }
            unsigned screen_x = x < 0 ? 0 : x;
            PixelQuad *out = (PixelQuad *)(rgba + draw_y * WIDTH + screen_x);
            const uint8_t *line = image->pixels + source_y * WIDTH * 2;
            unsigned native_offset = native ? native->row_start[variant][source_y] : 0;
            for (unsigned k = 0; k < row->count; ++k) {
                const ObjectSpan span = row->spans[k];
                const unsigned start = span.left < left ? left : span.left;
                const unsigned end = span.right > right ? right : span.right;
                const unsigned first_native = native_offset;
                native_offset += span.right - span.left;
                for (unsigned j = start; j < end; ++j) {
                    const uint64_t input = out[j - left];
                    if (native) {
                        /* With opaque destination lanes and no channel carry,
                         * both color orders add exactly the same source words.
                         * Leave exceptional quads to the original BGR arithmetic. */
                        const uint64_t colors = input & ~ones;
                        const uint64_t add = native->samples[first_native + j - span.left];
                        const uint64_t sum = colors + add;
                        if ((input & ones) == ones && sum >= colors &&
                            !((colors ^ add ^ sum) & UINT64_C(0x0841084108410841))) {
                            out[j - left] = sum | ones;
                            continue;
                        }
                    }
                    const uint8_t *raw = line + j * 8;
                    uint64_t source = packed ? packed[source_y * OBJECT_QUADS + j]
                                             : read_le32(raw) | (uint64_t)read_le32(raw + 4) << 32;
                    uint64_t p = reverse_lanes(input);
                    // Until the last object, alpha carries the inverse of BGR bit 15.
                    uint64_t dst = ((p & UINT64_C(0xf800f800f800f800)) >> 11) |
                                   ((p & UINT64_C(0x07c007c007c007c0)) >> 1) |
                                   ((p & UINT64_C(0x003e003e003e003e)) << 9) |
                                   (((~p) & ones) << 15);
                    uint64_t sum = dst + source;
                    uint64_t carry = (dst ^ source ^ sum) & carries;
                    uint64_t result = (sum - carry) | (carry - (carry >> 5));
                    high_bits |= result & bit15;
                    p = ((result & UINT64_C(0x001f001f001f001f)) << 11) |
                        ((result & UINT64_C(0x03e003e003e003e0)) << 1) |
                        ((result & UINT64_C(0x7c007c007c007c00)) >> 9) |
                        (((~result) & bit15) >> 15);
                    out[j - left] = reverse_lanes(p);
                }
            }
        }
    }
    if (high_bits) {
        PixelQuad *pixels = (PixelQuad *)rgba;
        for (unsigned i = first_row * WIDTH / 4; i < last_row * WIDTH / 4; ++i) {
            pixels[i] |= ones;
        }
    }
}

static void draw_objects(uint16_t *rgba, const KiLayeredAsset *asset, const KiLayeredScene *scene,
                         const ObjectImage images[4], int shake) {
    paint_objects(rgba, asset, scene, images, shake, NULL);
}

static void draw_native_objects(uint16_t *rgba, const KiLayeredAsset *asset,
                                const KiLayeredScene *scene, const ObjectImage images[4], int shake,
                                const NativeScenery *native) {
    assert(native);
    paint_objects(rgba, asset, scene, images, shake, native);
}

static void draw_objects_low(surface_t *target, const KiLayeredScene *scene, int shake,
                             unsigned quality) {
    uint16_t *pixels = target->buffer;
    unsigned columns[240];
    for (unsigned x = 0; x < target->width; ++x) {
        columns[x] = x * 4 / quality;
    }
    for (unsigned i = 0; i < 4; ++i) {
        const KiLayeredObject *o = &scene->draw_objects[i];
        assert(o->width == WIDTH && o->height == OBJECT_ROWS);
        const int left = (o->x - WIDTH / 2) & ~3;
        const int top = o->y + shake;
        int x0 = ki_canyon_scaled_ceil(left, quality);
        int x1 = ki_canyon_scaled_ceil(left + WIDTH, quality);
        int y0 = ki_canyon_scaled_ceil(top, quality);
        int y1 = ki_canyon_scaled_ceil(top + OBJECT_ROWS, quality);
        if (x0 < 0) {
            x0 = 0;
        }
        if (x1 > target->width) {
            x1 = target->width;
        }
        if (y0 < 0) {
            y0 = 0;
        }
        if (y1 > target->height) {
            y1 = target->height;
        }
        if (x0 >= x1 || y0 >= y1) {
            continue;
        }
        const ObjectImage *image = &direct_cache->objects[o->x & 3];
        for (int y = y0; y < y1; ++y) {
            int source_y = y * 4 / (int)quality - top;
            const uint8_t *in = image->pixels + source_y * WIDTH * 2;
            uint16_t *out = pixels + y * WIDTH;
            for (int x = x0; x < x1; ++x) {
                unsigned color = ki_fx_le16(in + ((int)columns[x] - left) * 2);
                if (!color) {
                    continue;
                }
                unsigned previous = ki_fx_bgr(out[x]);
                unsigned sum = previous + color;
                unsigned carry = (previous ^ color ^ sum) & 0x8420;
                out[x] = ki_fx_rgba((sum - carry) | (carry - (carry >> 5)));
            }
        }
    }
}

static void upscale_stage(surface_t *display, const surface_t *source, unsigned quality,
                          bool transparent) {
    data_cache_writeback_invalidate_all();
    rdpq_attach(display, NULL);
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    ki_trial_combiner();
    if (transparent) {
        rdpq_mode_alphacompare(1);
    }
    float scale = 4.0f / quality;
    rdpq_tex_blit(source, 0, 0, &(rdpq_blitparms_t){.scale_x = scale, .scale_y = scale});
    rdpq_mode_pop();
    rdpq_detach_wait();
}

static const void *layered_hud_target;

bool ki_n64_canyon_direct_compose(KiColiseumAdapter *adapter, uint16_t *rgba, const KiGame *game) {
    const KiLayeredScene *scene = &game->layered_scene;
    const KiLayeredView *view = &scene->view;
    const int shift = KI_CANYON_PANORAMA_WIDTH / 2 - view->origin_x;
    if (adapter != prepared || game->simulation.stage != KI1_STAGE_CANYON ||
        ki_feedback_region_mode || ((uintptr_t)rgba & 63) ||
        (unsigned)shift > KI_CANYON_PANORAMA_WIDTH - WIDTH || game->combat.finishing.tint ||
        game->combat.finishing.tint_target || game->combat.finishing.flash_draw) {
        return false;
    }

    const int shake = view->shake >> 1;
    const unsigned layers = ki_n64_canyon_layers;
    const unsigned quality = ki_n64_canyon_quality;
    assert(quality >= 1 && quality <= 4);
    const bool reduced = quality < 4;
    surface_t display_target = surface_make_linear(rgba, FMT_RGBA16, WIDTH, HEIGHT);
    surface_t stage_target =
        reduced ? surface_make(adapter->bgr, FMT_RGBA16, quality * 80, quality * 60, WIDTH * 2)
                : display_target;
    const bool blend = ki_canyon_layer_enabled(layers, KI_CANYON_HORIZON);
    if (reduced && blend && !direct_cache->horizon_ready) {
        return false;
    }
    const KiCanyonHorizon *horizon =
        blend && (ki_n64_canyon_horizon_rdp || reduced) && direct_cache->horizon_ready
            ? &direct_cache->horizon
            : NULL;
    unsigned pulse = game->combat.announcer.danger_dialog & 63;
    ki_trial_danger = (pulse < 32 ? pulse : 63 - pulse) >> 2;
    if (reduced) {
        KI_SP_VOID(5, KI_SP_SKY,
                   ki_n64_canyon_sky_draw_low(&stage_target, view, adapter->scratch, shift, layers,
                                              horizon, quality));
    } else if (!KI_SP_VALUE(5, KI_SP_SKY,
                            ki_n64_canyon_sky_draw_rgba(rgba, &adapter->asset, view,
                                                        adapter->scratch, shift, adapter->bgr,
                                                        layers, horizon))) {
        return false;
    }
    if (blend && !horizon) {
        KI_SP_VOID(5, KI_SP_BLEND, draw_blend(rgba, shift, shake));
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_SCENERY)) {
        if (reduced) {
            KI_SP_VOID(5, KI_SP_OBJECTS, draw_objects_low(&stage_target, scene, shake, quality));
        } else {
            KI_SP_VOID(5, KI_SP_OBJECTS,
                       draw_objects(rgba, &adapter->asset, scene, direct_cache->objects, shake));
        }
    }
    assert(game->canyon_scene.initialized);
    if (ki_canyon_layer_enabled(layers, KI_CANYON_BIRDS)) {
        KI_SP_VOID(5, KI_SP_GEOMETRY,
                   ki_n64_canyon_rgba_geometry(stage_target.buffer, &adapter->asset,
                                               &game->canyon_scene.geometry, quality));
    }

    const int32_t (*points)[3] = game->simulation.stage_points + 1;
    surface_t display = ki_n64_cpu_surface(rgba, 0);
    bool fighters_prepared = false;
    if (layers & KI_CANYON_BACK_LAYERS) {
        KI_SP_VOID(5, KI_SP_BACK_FOREGROUND, {
            unsigned back_layers = layers;
            if (ki_n64_canyon_anchors_rdp || ki_n64_canyon_deck_rdp) {
                back_layers &=
                    ~draw_foreground_rdp(&stage_target, &adapter->asset, points, layers, quality,
                                         reduced ? NULL : &display, game, &fighters_prepared);
            }
            if (back_layers & KI_CANYON_BACK_LAYERS) {
                ki_n64_canyon_rgba_foreground(stage_target.buffer, &adapter->asset, points, 0,
                                              back_layers, quality);
            }
        });
    }
    if (reduced) {
        upscale_stage(&display_target, &stage_target, quality, false);
    }
    KI_SP_VOID(5, KI_SP_ACTORS, {
        data_cache_writeback_invalidate_all();
        if (!ki_trial_danger && game->combat.announcer.danger_dialog) {
            ki_fighters_tint(&display, &game->combat.finishing,
                             game->combat.announcer.danger_dialog);
        }
        ki_trial_danger = 0;
        if (!fighters_prepared) {
            ki_fighters_present(game);
        }
        ki_hit_effects_draw_state(&display, &game->simulation, &game->effects);
    });
    if (ki_canyon_layer_enabled(layers, KI_CANYON_FRONT_ROPES)) {
        KI_SP_VOID(5, KI_SP_FRONT_FOREGROUND, {
            bool drawn = ki_n64_canyon_rgba_foreground(stage_target.buffer, &adapter->asset, points,
                                                       1, layers, quality);
            if (reduced && drawn) {
                upscale_stage(&display_target, &stage_target, quality, true);
            }
            data_cache_writeback_invalidate_all();
        });
    }
    /* Fighter draw_end publishes the actors. The optional front ropes publish their writes above.
     */
    layered_hud_target = rgba;
    return true;
}

enum {
    COLISEUM_WIDTH = 640,
    COLISEUM_PANORAMA_ROWS = 163,
    COLISEUM_HORIZON_ROWS = 60,
    COLISEUM_SKY_ROWS = 60,
    COLISEUM_SKY_TOP = 180,
    COLISEUM_SKY_FRAMES = 40,
    COLISEUM_SKY_PHASES = 4,
    COLISEUM_FRONT_PITCH = 88,
    COLISEUM_FRONT_HEIGHT = 155
};

typedef struct {
    CanyonTextures bridge;
    CanyonSprite rail;
    ObjectImage objects[4];
    int sky_frame, sky_phase;
    bool native_scenery_ready;
    _Alignas(16) uint8_t rail_pixels[COLISEUM_FRONT_PITCH * COLISEUM_FRONT_HEIGHT];

    _Alignas(16) union {
        uint16_t sky_image[WIDTH * COLISEUM_SKY_ROWS];
        NativeScenery native_scenery;
    };

    /* The indexed sky reads its textures directly from the bank. Only that
     * path submits scenery packets. The unindexed sky uses both image planes. */
    _Alignas(16) union {
        uint16_t sky[WIDTH * (COLISEUM_SKY_ROWS + 1)];
        ColiseumRspSceneryPacket scenery_packet;
    };

    _Alignas(16) uint16_t panorama[COLISEUM_WIDTH * COLISEUM_PANORAMA_ROWS];
    _Alignas(16) uint32_t horizon[COLISEUM_WIDTH * COLISEUM_HORIZON_ROWS];
} ColiseumDirectWorkspace;

_Static_assert(sizeof(NativeScenery) <= WIDTH * COLISEUM_SKY_ROWS * sizeof(uint16_t),
               "Native scenery fits the unindexed sky decode plane");
_Static_assert(sizeof(ColiseumRspSceneryPacket) <=
                   WIDTH * (COLISEUM_SKY_ROWS + 1) * sizeof(uint16_t),
               "Scenery packets fit the unindexed sky display plane");

static ColiseumDirectWorkspace *coliseum_cache;
unsigned ki_n64_coliseum_layers = KI_CANYON_ALL_LAYERS & ~(1u << KI_CANYON_SCENERY);
bool ki_n64_coliseum_rdp = true;

static bool coliseum_uses_indexed_sky(const KiLayeredAsset *asset);

static bool prepare_native_scenery(NativeScenery *native, const ObjectImage images[4]) {
    unsigned at = 0;
    for (unsigned variant = 0; variant < 4; ++variant) {
        const ObjectImage *image = &images[variant];
        for (unsigned y = 0; y < OBJECT_ROWS; ++y) {
            const ObjectRow *row = &image->rows[y];
            native->row_start[variant][y] = at;
            const uint8_t *line = image->pixels + y * WIDTH * 2;
            for (unsigned k = 0; k < row->count; ++k) {
                const ObjectSpan span = row->spans[k];
                for (unsigned j = span.left; j < span.right; ++j) {
                    if (at == NATIVE_SCENERY_QUADS) {
                        return false;
                    }
                    uint64_t result = 0;
                    for (unsigned lane = 0; lane < 4; ++lane) {
                        const unsigned raw = ki_fx_le16(line + j * 8 + lane * 2);
                        if (raw & 0x8000) {
                            return false;
                        }
                        result = (result << 16) | (ki_fx_rgba(raw) & ~1u);
                    }
                    native->samples[at++] = result;
                }
            }
        }
    }
    return true;
}

void ki_n64_coliseum_direct_prepare(KiColiseumAdapter *adapter, void *workspace, size_t bytes) {
    ki_n64_canyon_direct_release();
    coliseum_cache = NULL;
    const KiLayeredAsset *asset = &adapter->asset;
    const int16_t fields[] = {1280, 10, 0, 163, 233, 222, -60, 180, 60, 40, 4, 2, 1, 0, 1, 1};
    if (memcmp(asset->fields, fields, sizeof fields) || !workspace ||
        bytes < sizeof(ColiseumDirectWorkspace)) {
        return;
    }
    assert(!((uintptr_t)workspace & 15));
    ColiseumDirectWorkspace *cache = workspace;
    if (!prepare_object_rows(cache->objects, asset)) {
        return;
    }
    // Keep full detail on the rails and fit only oversized deck poses in TMEM.
    prepare_textures(&cache->bridge, asset, false, true);
    if (!cache->bridge.deck_ready || !cache->bridge.anchor_ready) {
        return;
    }
    const uint8_t *front = cache->bridge.anchor_group + cache->bridge.anchor_bytes;
    size_t remaining = asset->bytes - (front - asset->bundle);
    if (remaining < 12) {
        return;
    }
    unsigned front_size = read_le32(front + 4);
    if (front_size < 12 || front_size > remaining ||
        !decode_sprite(&cache->rail, cache->rail_pixels, sizeof cache->rail_pixels, front,
                       front_size, 0)) {
        return;
    }
    data_cache_hit_writeback(cache->rail_pixels, sizeof cache->rail_pixels);

    unsigned base = read_le32(asset->bundle + 4) - ASSET_BASE;
    if (base > asset->bytes || 234 * COLISEUM_WIDTH * 2 > asset->bytes - base) {
        return;
    }
    const uint8_t *panorama = asset->bundle + base + 10 * COLISEUM_WIDTH * 2;
    for (unsigned i = 0; i < COLISEUM_WIDTH * COLISEUM_PANORAMA_ROWS; ++i) {
        cache->panorama[i] = ki_fx_rgba(ki_fx_le16(panorama + i * 2));
    }

    // The original scans from bottom to top. Only the first nonzero sample
    // blends with the sky. Subsequent samples replace it, including black.
    bool covered[COLISEUM_WIDTH] = {false};
    for (int y = COLISEUM_HORIZON_ROWS - 1; y >= 0; --y) {
        const uint8_t *row = asset->bundle + base + (174 + y) * COLISEUM_WIDTH * 2;
        for (unsigned x = 0; x < COLISEUM_WIDTH; ++x) {
            unsigned raw = ki_fx_le16(row + x * 2);
            color_t color = color_from_packed16(ki_fx_rgba(raw));
            color.a = covered[x] ? 255 : raw ? 128 : 0;
            cache->horizon[y * COLISEUM_WIDTH + x] = color_to_packed32(color);
            covered[x] |= raw != 0;
        }
    }
    data_cache_hit_writeback(cache->panorama, sizeof cache->panorama);
    data_cache_hit_writeback(cache->horizon, sizeof cache->horizon);
    cache->sky_frame = cache->sky_phase = -1;
    /* Only an indexed sky leaves the old RGBA decode plane unused. */
    cache->native_scenery_ready = coliseum_uses_indexed_sky(asset) &&
                                  prepare_native_scenery(&cache->native_scenery, cache->objects);
    if (cache->native_scenery_ready) {
        coliseum_scenery_overlay = rspq_overlay_register(&rsp_coliseum_scenery);
    }
    coliseum_cache = cache;
    prepared = adapter;
    debugf("REACTOR_RDP_READY bytes=%u\n", (unsigned)sizeof(*cache));
}

static void decode_coliseum_sky(ColiseumDirectWorkspace *cache, const KiLayeredAsset *asset,
                                unsigned frame) {
    assert(frame < COLISEUM_SKY_FRAMES);
    unsigned offset = read_le32(asset->bundle + 0x40 + frame * 4) - ASSET_BASE;
    assert(offset < asset->bytes && asset->bytes - offset >= 4);
    const uint8_t *raw = asset->bundle + offset;
    assert(ki_fx_le16(raw) == WIDTH && ki_fx_le16(raw + 2) == COLISEUM_SKY_ROWS);
    uint16_t *out = cache->sky_image, *end = out + WIDTH * COLISEUM_SKY_ROWS;
    raw += 4;
    while (out < end) {
        assert(raw + 3 <= asset->bundle + asset->bytes);
        unsigned run = raw[0] + 1;
        const unsigned left = end - out;
        uint16_t pixel = ki_fx_rgba(raw[1] << 8 | raw[2]);
        if (run > left) {
            run = left;
        }
        uint16_t *stop = out + run;
        uint64_t quad = UINT64_C(0x0001000100010001) * pixel;
        while (out < stop && ((uintptr_t)out & 7)) {
            *out++ = pixel;
        }
        while (stop - out >= 4) {
            *(PixelQuad *)out = quad;
            out += 4;
        }
        while (out < stop) {
            *out++ = pixel;
        }
        raw += 3;
    }
}

static void coliseum_sky(ColiseumDirectWorkspace *cache, const KiLayeredAsset *asset,
                         const KiLayeredView *view) {
    int frame = view->sky_frame, phase = view->sky_phase;
    if (frame == cache->sky_frame && phase == cache->sky_phase) {
        return;
    }
    assert((unsigned)phase < COLISEUM_SKY_PHASES);
    if (frame != cache->sky_frame) {
        decode_coliseum_sky(cache, asset, frame);
    }
    uint16_t *start = cache->sky + WIDTH - phase * 2;
    uint16_t *end = start + WIDTH * COLISEUM_SKY_ROWS;
    for (uint16_t *p = cache->sky; p < start; ++p) {
        *p = 1;
    }
    memcpy(start, cache->sky_image, sizeof cache->sky_image);
    for (uint16_t *p = end; p < cache->sky + WIDTH * (COLISEUM_SKY_ROWS + 1); ++p) {
        *p = 1;
    }
    for (unsigned y = 1; y <= COLISEUM_SKY_ROWS; ++y) {
        uint16_t *line = cache->sky + y * WIDTH;
        // Each of the final four source pixels is repeated three times.
        for (int x = 11; x >= 0; --x) {
            line[308 + x] = line[308 + x / 3];
        }
    }
    data_cache_hit_writeback(cache->sky, sizeof cache->sky);
    cache->sky_frame = frame;
    cache->sky_phase = phase;
}

typedef struct {
    char magic[4];
    uint32_t bytes, group_offset, image_offset, edge_offset, palette_offset, groups,
        frames_per_group;
} ColiseumSkyHeader;

typedef struct {
    uint32_t region_offset, count;
} ColiseumSkyGroup;

typedef struct {
    uint16_t x, y, width, rows;
    uint32_t palette, image;
} ColiseumSkyRegion;

static const ColiseumSkyHeader *coliseum_sky_header(const KiLayeredAsset *asset) {
    if (asset->fields[9] != COLISEUM_SKY_FRAMES) {
        return NULL;
    }
    unsigned offset = read_le32(asset->bundle + 0x40) - ASSET_BASE;
    if (offset > asset->bytes || asset->bytes - offset < sizeof(ColiseumSkyHeader)) {
        return NULL;
    }
    const ColiseumSkyHeader *header = (const void *)(asset->bundle + offset);
    if (memcmp(header->magic, "RIX1", 4)) {
        return NULL;
    }
    assert(!((uintptr_t)header & 15) && header->bytes <= asset->bytes - offset &&
           header->groups == 5 && header->frames_per_group == 8 &&
           header->group_offset == sizeof(*header) &&
           header->palette_offset < header->image_offset &&
           header->image_offset + COLISEUM_SKY_FRAMES * WIDTH * COLISEUM_SKY_ROWS ==
               header->edge_offset &&
           header->edge_offset +
                   COLISEUM_SKY_FRAMES * COLISEUM_SKY_PHASES * (16 + COLISEUM_SKY_ROWS * 8) ==
               header->bytes);
    return header;
}

static bool coliseum_uses_indexed_sky(const KiLayeredAsset *asset) {
    return coliseum_sky_header(asset) != NULL;
}

static const ColiseumSkyGroup *coliseum_sky_group(const ColiseumSkyHeader *header, unsigned frame) {
    assert(frame < COLISEUM_SKY_FRAMES);
    const ColiseumSkyGroup *groups = (const void *)((const uint8_t *)header + header->group_offset);
    const ColiseumSkyGroup *group = &groups[frame / header->frames_per_group];
    assert(group->count && group->region_offset < header->palette_offset &&
           group->count <=
               (header->palette_offset - group->region_offset) / sizeof(ColiseumSkyRegion));
    return group;
}

bool ki_n64_coliseum_sky_bgr(uint16_t *pixels, const KiLayeredAsset *asset,
                             const KiLayeredView *view) {
    const ColiseumSkyHeader *header = coliseum_sky_header(asset);
    if (!header) {
        return false;
    }
    const uint8_t *data = (const void *)header;
    const ColiseumSkyGroup *group = coliseum_sky_group(header, view->sky_frame);
    const ColiseumSkyRegion *regions = (const void *)(data + group->region_offset);
    const uint8_t *image =
        data + header->image_offset + view->sky_frame * WIDTH * COLISEUM_SKY_ROWS;
    int origin = (COLISEUM_SKY_TOP + (view->shake >> 1)) * WIDTH - view->sky_phase * 2;
    for (unsigned i = 0; i < group->count; ++i) {
        const ColiseumSkyRegion *r = &regions[i];
        const uint16_t *rgba = (const void *)(data + r->palette);
        uint16_t palette[256];
        for (unsigned color = 0; color < 256; ++color) {
            palette[color] = ki_fx_bgr(rgba[color]);
        }
        const uint8_t *index = image + r->image;
        for (unsigned y = 0; y < r->rows; ++y) {
            int first = origin + ((int)r->y + (int)y) * WIDTH + r->x;
            int left = first < 0 ? -first : 0;
            int right = first + r->width > WIDTH * HEIGHT ? WIDTH * HEIGHT - first : r->width;
            if (left < right) {
                uint16_t *row = pixels + (first + left);
                for (int x = left; x < right; ++x) {
                    *row++ = palette[index[x]];
                }
            }
            index += r->width;
        }
    }
    return true;
}

static void queue_coliseum_sky(const ColiseumSkyHeader *header, const KiLayeredView *view,
                               int top) {
    const uint8_t *data = (const void *)header;
    const ColiseumSkyGroup *group = coliseum_sky_group(header, view->sky_frame);
    const ColiseumSkyRegion *regions = (const void *)(data + group->region_offset);
    const uint8_t *image =
        data + header->image_offset + view->sky_frame * WIDTH * COLISEUM_SKY_ROWS;
    const unsigned phase = view->sky_phase;
    assert(phase < COLISEUM_SKY_PHASES);
    const int shift = phase * 2;
    rdpq_mode_tlut(TLUT_RGBA16);
    for (unsigned i = 0; i < group->count; ++i) {
        const ColiseumSkyRegion *r = &regions[i];
        assert(r->width && !(r->width & 7) && r->x + r->width <= WIDTH &&
               r->y + r->rows <= COLISEUM_SKY_ROWS && r->palette >= header->palette_offset &&
               r->palette + 512 <= header->image_offset &&
               r->image + r->width * r->rows <= WIDTH * COLISEUM_SKY_ROWS);
        rdpq_tex_upload_tlut((void *)(data + r->palette), 0, 256);
        unsigned tile_rows = CI8_TMEM_BYTES / r->width;
        int left = r->x - shift, right = left + r->width;
        for (unsigned row = 0; row < r->rows; row += tile_rows) {
            unsigned rows = r->rows - row;
            if (rows > tile_rows) {
                rows = tile_rows;
            }
            surface_t tile = surface_make_linear((void *)(image + r->image + row * r->width),
                                                 FMT_CI8, r->width, rows);
            int y = top + r->y + row;
            rdpq_tex_upload(TILE0, &tile, NULL);
            rdpq_texture_rectangle_raw(TILE0, left < 0 ? 0 : left, y, right, y + rows,
                                       left < 0 ? -left : 0, 0, 1, 1);
        }
    }
    rdpq_mode_tlut(TLUT_NONE);
    const uint8_t *edge =
        data + header->edge_offset +
        (view->sky_frame * COLISEUM_SKY_PHASES + phase) * (16 + COLISEUM_SKY_ROWS * 8);
    if (shift) {
        surface_t spill = surface_make_linear((void *)edge, FMT_RGBA16, 8, 1);
        rdpq_tex_blit(&spill, WIDTH - shift, top - 1,
                      &(rdpq_blitparms_t){.s0 = 8 - shift, .width = shift});
    }
    rdpq_set_mode_standard();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_dithering(DITHER_NONE_NONE);
    ki_trial_combiner();
    surface_t border = surface_make_linear((void *)(edge + 16), FMT_RGBA16, 4, COLISEUM_SKY_ROWS);
    rdpq_tex_blit(&border, 308, top, &(rdpq_blitparms_t){.scale_x = 3.0f});
    ki_trial_copy();
}

/* Standalone stage previews may link the original fighter backend. */
void ki_n64_coliseum_body_plan_begin(void) __attribute__((weak));
bool ki_n64_coliseum_body_decode_pending(void) __attribute__((weak));
void ki_n64_coliseum_body_plan_submit(void) __attribute__((weak));

static void (*coliseum_after_submit)(void);

void ki_n64_coliseum_after_rdp_submit(void (*work)(void)) {
    assert(!coliseum_after_submit || !work);
    coliseum_after_submit = work;
}

static bool coliseum_bodies_use_scaled_cpu(const KiSimulation *sim) {
    for (unsigned i = 0; i < 2; ++i) {
        const KiFighter *fighter = &sim->fighters[i];
        const unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
        const unsigned sx =
            fighter->sprite_scale_x ? (scale * fighter->sprite_scale_x) >> 12 : scale;
        const unsigned sy =
            fighter->sprite_scale_y ? (scale * fighter->sprite_scale_y) >> 12 : scale;
        if (sx == 4096 && sy == 4096) {
            return false;
        }
    }
    return true;
}

enum {
    COLISEUM_PAN_SLOTS = 4,
    COLISEUM_PAN_BUDGET = 48 * 1024,
    COLISEUM_PAN_RESERVE = 64 * 1024,
};

typedef struct {
    int shift, shake;
    unsigned bytes;
    rspq_block_t *commands;
} ColiseumPanCommands;

static ColiseumPanCommands pan_cache[COLISEUM_PAN_SLOTS];
static unsigned pan_count, pan_bytes;
static const ColiseumDirectWorkspace *pan_owner;
static const ColiseumSkyHeader *pan_asset;

static void release_coliseum_panorama_commands(void) {
    if (pan_count) {
        rspq_wait();
    }
    for (unsigned i = 0; i < pan_count; ++i) {
        rspq_block_free(pan_cache[i].commands);
    }
    memset(pan_cache, 0, sizeof pan_cache);
    pan_count = pan_bytes = 0;
    pan_owner = NULL;
    pan_asset = NULL;
}

static void coliseum_panorama_layers(ColiseumDirectWorkspace *cache, unsigned layers, int shift,
                                     int shake) {
    if (ki_canyon_layer_enabled(layers, KI_CANYON_PANORAMA)) {
        surface_t image = surface_make_linear(cache->panorama, FMT_RGBA16, COLISEUM_WIDTH,
                                              COLISEUM_PANORAMA_ROWS);
        rdpq_tex_blit(&image, 0, shake, &(rdpq_blitparms_t){.s0 = shift, .width = WIDTH});
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_HORIZON)) {
        rdpq_set_mode_standard();
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_dithering(DITHER_NONE_NONE);
        ki_trial_combiner();
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_alphacompare(1);
        surface_t image =
            surface_make_linear(cache->horizon, FMT_RGBA32, COLISEUM_WIDTH, COLISEUM_HORIZON_ROWS);
        rdpq_tex_blit(&image, 0, COLISEUM_PANORAMA_ROWS + shake,
                      &(rdpq_blitparms_t){.s0 = shift, .width = WIDTH});
    }
}

static bool replay_coliseum_panorama(ColiseumDirectWorkspace *cache,
                                     const ColiseumSkyHeader *indexed, unsigned layers, int shift,
                                     int shake) {
    if (!indexed || !ki_canyon_layer_enabled(layers, KI_CANYON_PANORAMA) ||
        !ki_canyon_layer_enabled(layers, KI_CANYON_HORIZON)) {
        return false;
    }
    if (pan_owner && (pan_owner != cache || pan_asset != indexed)) {
        return false;
    }
    pan_owner = cache;
    pan_asset = indexed;
    for (unsigned i = 0; i < pan_count; ++i) {
        if (pan_cache[i].shift != shift || pan_cache[i].shake != shake) {
            continue;
        }
        ColiseumPanCommands entry = pan_cache[i];
        for (unsigned j = i; j > 0; --j) {
            pan_cache[j] = pan_cache[j - 1];
        }
        pan_cache[0] = entry;
        rspq_block_run(entry.commands);
        return true;
    }
    const unsigned slot = pan_count < COLISEUM_PAN_SLOTS ? pan_count : COLISEUM_PAN_SLOTS - 1;
    const ColiseumPanCommands evicted = pan_cache[slot];
    heap_stats_t before, after;
    sys_get_heap_stats(&before);
    if (before.free - before.fragmented < COLISEUM_PAN_RESERVE) {
        return false;
    }
    /* The previous background completed its own RDP/RSP fence. The
     * current framebuffer attachment and live sky stay outside the block. */
    rspq_block_begin_reuse(evicted.commands);
    coliseum_panorama_layers(cache, layers, shift, shake);
    rspq_block_t *commands = rspq_block_end();
    sys_get_heap_stats(&after);
    const int64_t allocation = (int64_t)evicted.bytes + before.free - after.free;
    assert(allocation >= 0 && allocation <= UINT32_MAX);
    const unsigned bytes = (unsigned)allocation;
    unsigned retained = pan_bytes - evicted.bytes + bytes;
    if (retained > COLISEUM_PAN_BUDGET || after.free - after.fragmented < 32 * 1024) {
        rspq_block_free(commands);
        pan_bytes -= evicted.bytes;
        if (slot < pan_count) {
            --pan_count;
        }
        pan_cache[slot] = (ColiseumPanCommands){0};
        return false;
    }
    if (slot == pan_count) {
        ++pan_count;
    }
    for (unsigned i = slot; i > 0; --i) {
        pan_cache[i] = pan_cache[i - 1];
    }
    pan_cache[0] = (ColiseumPanCommands){shift, shake, bytes, commands};
    pan_bytes = retained;
    rspq_block_run(commands);
    return true;
}

static void coliseum_background(KiSurface *target, const KiLayeredAsset *asset,
                                const KiLayeredView *view, unsigned layers, int shift,
                                const KiGame *prepare_game, bool defer_unity) {
    ColiseumDirectWorkspace *cache = coliseum_cache;
    int shake = view->shake >> 1;
    const bool sky = ki_canyon_layer_enabled(layers, KI_CANYON_SKY);
    const ColiseumSkyHeader *indexed = sky ? coliseum_sky_header(asset) : NULL;
    if (sky && !indexed) {
        coliseum_sky(cache, asset, view);
    }
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
    rdpq_mode_push();
    rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
    rdpq_fill_rectangle(0, 0, WIDTH, HEIGHT);
    ki_trial_copy();
    if (indexed) {
        queue_coliseum_sky(indexed, view, COLISEUM_SKY_TOP + shake);
        static bool reported;
        if (!reported) {
            debugf("REACTOR_INDEXED_SKY\n");
            reported = true;
        }
    } else if (sky) {
        surface_t image = surface_make_linear(cache->sky, FMT_RGBA16, WIDTH, COLISEUM_SKY_ROWS + 1);
        rdpq_tex_blit(&image, 0, COLISEUM_SKY_TOP + shake - 1, NULL);
    }
    if (ki_trial_danger || !replay_coliseum_panorama(cache, indexed, layers, shift, shake)) {
        coliseum_panorama_layers(cache, layers, shift, shake);
    }
    rdpq_mode_pop();
    if (prepare_game) {
        /* CPU pose and patch preparation can run while the backdrop draws.
         * Keep all fighter RSP submissions after the existing backdrop fence. */
        rdpq_detach();
        rspq_flush();
        if (defer_unity) {
            ki_n64_coliseum_body_plan_begin();
            ki_n64_coliseum_body_scope(true);
        }
        ki_fighters_prepare_early(target, prepare_game);
        if (defer_unity) {
            ki_n64_coliseum_body_scope(false);
        }
        /* The final audio tick can use the remaining backdrop time when
         * both bodies use the CPU painter. */
        if (!defer_unity && coliseum_after_submit) {
            coliseum_after_submit();
        }
        rspq_wait();
        if (defer_unity) {
            ki_n64_coliseum_body_plan_submit();
        }
    } else {
        rdpq_detach_wait();
    }
}

static bool coliseum_bridge(CanyonSpriteDraw draws[2 + DECK_LOGS], unsigned *count,
                            const int32_t points[44][3], unsigned layers) {
    const CanyonTextures *textures = &coliseum_cache->bridge;
    if (ki_canyon_layer_enabled(layers, KI_CANYON_ANCHORS) &&
        (!append_sprite(draws, count, &textures->anchor, points[2], false, 1.0f) ||
         !append_sprite(draws, count, &textures->anchor, points[3], true, 1.0f))) {
        return false;
    }
    if (!ki_canyon_layer_enabled(layers, KI_CANYON_DECK)) {
        return true;
    }
    for (unsigned i = 4; i < 4 + DECK_LOGS; ++i) {
        int column = (points[i][0] >> 16) - 16;
        if (column < 0) {
            column = 0;
        }
        if (column > 287) {
            column = 287;
        }
        unsigned pose = (unsigned)(column / 10) ^ 31;
        if (!append_sprite(draws, count, &textures->deck[pose], points[i], false, 1.0f)) {
            return false;
        }
    }
    return true;
}

static void coliseum_draw_sprites(const surface_t *target, const CanyonSpriteDraw *draws,
                                  unsigned count, bool publish_cpu_writes, bool overlap_audio) {
    if (!count) {
        return;
    }
    if (publish_cpu_writes) {
        data_cache_writeback_invalidate_all();
    }
    rdpq_attach(target, NULL);
    queue_sprites(&coliseum_cache->bridge, draws, count, count > 2);
    if (overlap_audio && coliseum_after_submit) {
        rdpq_detach();
        rspq_flush();
        coliseum_after_submit();
        rspq_wait();
    } else {
        rdpq_detach_wait();
    }
}

void ki_n64_layered_clear_hud_target(void) {
    layered_hud_target = NULL;
}

bool ki_n64_layered_hud_matches(const void *pixels) {
    return layered_hud_target == pixels;
}

bool ki_n64_coliseum_direct_compose(KiColiseumAdapter *adapter, uint16_t *rgba,
                                    const KiGame *game) {
    if (!ki_n64_coliseum_rdp || adapter != prepared || !coliseum_cache ||
        game->simulation.stage != KI1_STAGE_COLISEUM || ki_feedback_region_mode ||
        ((uintptr_t)rgba & 63) || game->combat.finishing.tint ||
        game->combat.finishing.tint_target || game->combat.finishing.flash_draw) {
        return false;
    }
    const KiLayeredScene *scene = &game->layered_scene;
    int shift = COLISEUM_WIDTH / 2 - scene->view.origin_x;
    if ((unsigned)shift > COLISEUM_WIDTH - WIDTH) {
        return false;
    }

    const unsigned layers = ki_n64_coliseum_layers;
    const int32_t (*points)[3] = game->simulation.stage_points + 1;
    CanyonSpriteDraw rear[2 + DECK_LOGS], front[2];
    unsigned rear_count = 0, front_count = 0;
    if (!coliseum_bridge(rear, &rear_count, points, layers)) {
        return false;
    }
    if (ki_canyon_layer_enabled(layers, KI_CANYON_FRONT_ROPES) &&
        (!append_sprite(front, &front_count, &coliseum_cache->rail, points[0], false, 1.0f) ||
         !append_sprite(front, &front_count, &coliseum_cache->rail, points[1], true, 1.0f))) {
        return false;
    }

    surface_t display = ki_n64_cpu_surface(rgba, 0);
    const bool scaled_bodies = coliseum_bodies_use_scaled_cpu(&game->simulation);
    const bool defer_unity = !scaled_bodies && !game->simulation.stage_fall_scene.disabled &&
                             ki_n64_coliseum_body_plan_begin && ki_n64_coliseum_body_plan_submit;
    const bool prepare = scaled_bodies || defer_unity;
    unsigned pulse = game->combat.announcer.danger_dialog & 63;
    ki_trial_danger = (pulse < 32 ? pulse : 63 - pulse) >> 2;
    KI_SP_VOID(20, KI_SP_SKY,
               coliseum_background(&display, &adapter->asset, &scene->view, layers, shift,
                                   prepare ? game : NULL, defer_unity));
    if (ki_canyon_layer_enabled(layers, KI_COLISEUM_PLASMA)) {
        KI_SP_VOID(20, KI_SP_CLOUDS,
                   ki_n64_coliseum_rgba_clouds(rgba, &adapter->asset, scene->draw_clouds, 6));
    }
    bool rsp_scenery = false;
    if (ki_canyon_layer_enabled(layers, KI_CANYON_SCENERY)) {
        KI_SP_VOID(20, KI_SP_OBJECTS, {
            const int shake = scene->view.shake >> 1;
            /* Keep scenery on the CPU while unity body decodes own the RSP. */
            const bool body_decode_pending = defer_unity && (!ki_n64_coliseum_body_decode_pending ||
                                                             ki_n64_coliseum_body_decode_pending());
            if (!body_decode_pending && coliseum_cache->native_scenery_ready) {
                rsp_scenery = coliseum_rsp_scenery(rgba, &coliseum_cache->native_scenery, scene,
                                                   coliseum_cache->objects, shake, rear_count != 0,
                                                   &coliseum_cache->scenery_packet);
            }
            if (!rsp_scenery) {
                if (coliseum_cache->native_scenery_ready) {
                    draw_native_objects(rgba, &adapter->asset, scene, coliseum_cache->objects,
                                        shake, &coliseum_cache->native_scenery);
                } else {
                    draw_objects(rgba, &adapter->asset, scene, coliseum_cache->objects, shake);
                }
            }
        });
    }
    /* With unity bodies, run the last audio tick during the rear draw.
     * The backdrop overlap already belongs to preparing the fighters. */
    KI_SP_VOID(20, KI_SP_BACK_FOREGROUND,
               coliseum_draw_sprites(&display, rear, rear_count, !rsp_scenery, defer_unity));
    KI_SP_VOID(20, KI_SP_ACTORS, {
        /* Rear RDP work already relinquished the cache and completed.
         * Without it, preserve the CPU scenery for the following CPU pass. */
        if (!ki_trial_danger && game->combat.announcer.danger_dialog) {
            data_cache_writeback_invalidate_all();
            ki_fighters_tint(&display, &game->combat.finishing,
                             game->combat.announcer.danger_dialog);
        }
        ki_trial_danger = 0;
        if (!prepare) {
            ki_fighters_present(game);
        }
        ki_n64_coliseum_body_scope(true);
        ki_hit_effects_draw_state(&display, &game->simulation, &game->effects);
        ki_n64_coliseum_body_scope(false);
    });
    /* Fighter draw_end already published all CPU actor writes. Front RDP
     * reads resident textures and returns with no active CPU target lines. */
    KI_SP_VOID(20, KI_SP_FRONT_FOREGROUND,
               coliseum_draw_sprites(&display, front, front_count, false, false));
    layered_hud_target = rgba;
    static bool reported;
    if (!reported) {
        debugf("REACTOR_RDP_DRAW layers=%u rear=%u front=%u shift=%d\n", layers, rear_count,
               front_count, shift);
        reported = true;
    }
    return true;
}
