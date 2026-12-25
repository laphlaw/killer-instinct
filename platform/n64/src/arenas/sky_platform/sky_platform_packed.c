#include <libdragon.h>
#include "sky_platform_packed.h"
#include "core/stages.h"

#include <stdint.h>
#include <string.h>

DEFINE_RSP_UCODE(rsp_sky_platform_packed);
static uint32_t overlay;
static _Alignas(16) uint32_t result[4];

enum {
    SKY_WIDTH = 320,
    SKY_HEIGHT = 240,
    SKY_ROWS = 120,
    SKY_PHASES = 50,
    SKY_TABLE = 0xa000,
    SKY_BANDS = 3,
    SKY_COLORS = 256
};

static const uint32_t sky_address_base = UINT32_C(0x88610000);

static uint32_t sky_address(const uint8_t *ptr) {
    return (uint32_t)ptr[0] | (uint32_t)ptr[1] << 8 | (uint32_t)ptr[2] << 16 |
           (uint32_t)ptr[3] << 24;
}

enum { SKY_LOOKUP_SLOT = 10, SKY_TILE_ROWS = 2048 / SKY_WIDTH };

static rspq_block_t *indexed_block;
static const uint8_t *indexed_record;
static bool indexed_declined;

static void submit_indexed(uint16_t *palette, const uint8_t *indices, const unsigned bands[4],
                           unsigned lookup) {
    rdpq_mode_push();
    rdpq_set_mode_copy(false);
    rdpq_mode_tlut(TLUT_RGBA16);
    for (unsigned band = 0; band < SKY_BANDS; ++band) {
        rdpq_tex_upload_tlut(palette + band * SKY_COLORS, 0, SKY_COLORS);
        for (unsigned y = bands[band]; y < bands[band + 1];) {
            unsigned rows = bands[band + 1] - y;
            if (rows > SKY_TILE_ROWS) {
                rows = SKY_TILE_ROWS;
            }
            surface_t tile;
            if (lookup) {
                tile = surface_make_placeholder_linear(lookup, FMT_CI8, SKY_WIDTH, rows);
                tile.buffer = (void *)(uintptr_t)(y * SKY_WIDTH);
            } else {
                tile = surface_make_linear((void *)(indices + y * SKY_WIDTH), FMT_CI8, SKY_WIDTH,
                                           rows);
            }
            rdpq_tex_upload(TILE0, &tile, NULL);
            rdpq_texture_rectangle_raw(TILE0, 0, y, SKY_WIDTH, y + rows, 0, 0, 1, 1);
            rdpq_texture_rectangle_raw(TILE0, 0, SKY_HEIGHT - y - rows, SKY_WIDTH, SKY_HEIGHT - y,
                                       0, rows - 1, 1, -1);
            y += rows;
        }
    }
    rdpq_mode_pop();
}

void ki_sky_platform_release_indexed_block(void) {
    if (indexed_block) {
        rspq_wait();
        rspq_block_free(indexed_block);
        indexed_block = NULL;
    }
    indexed_record = NULL;
    indexed_declined = false;
}

static bool play_indexed_block(const uint8_t *record, uint16_t *palette, const uint8_t *indices,
                               const unsigned bands[4]) {
    if (indexed_record != record) {
        ki_sky_platform_release_indexed_block();
        indexed_record = record;
    }
    if (!indexed_block) {
        if (indexed_declined) {
            return false;
        }
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        /* The pinned SDK uses under 5 KiB for this block. Keep sufficient
         * contiguous headroom for other owners during the entire Sky Platform phase. */
        if (heap.free - heap.fragmented < 32768) {
            indexed_declined = true;
            return false;
        }
        rspq_block_begin();
        submit_indexed(palette, NULL, bands, SKY_LOOKUP_SLOT);
        indexed_block = rspq_block_end();
    }
    rdpq_set_lookup_address(SKY_LOOKUP_SLOT, (void *)indices);
    rspq_block_run(indexed_block);
    return true;
}

static int draw_indexed(uint16_t *pixels, const uint8_t *record, size_t bytes, unsigned frame,
                        bool rgba, surface_t *attached_target) {
    enum {
        HEADER = 16,
        PALETTE_BYTES = SKY_BANDS * SKY_COLORS * sizeof(uint16_t),
        IMAGE_BYTES = SKY_WIDTH * SKY_ROWS,
        DATA_BYTES = 2 * PALETTE_BYTES + SKY_PHASES * IMAGE_BYTES
    };

    if (bytes < HEADER + DATA_BYTES || (((uintptr_t)record | (uintptr_t)pixels) & 15)) {
        return 0;
    }
    const uint32_t *header = (const uint32_t *)record;
    unsigned bands[] = {0, header[2], header[3], SKY_ROWS};
    if (header[1] != DATA_BYTES || !bands[1] || bands[1] >= bands[2] || bands[2] >= SKY_ROWS) {
        return 0;
    }
    const uint8_t *data = record + HEADER;
    uint16_t *palette = (uint16_t *)(data + (rgba ? PALETTE_BYTES : 0));
    const uint8_t *indices = data + 2 * PALETTE_BYTES + frame * IMAGE_BYTES;
    if ((uintptr_t)pixels & 63) {
        if (attached_target) {
            return 0;
        }
        // The RDP color image needs 64-byte alignment. Other callers can still
        // use the original decoder's 16-byte-aligned destination.
        for (unsigned band = 0; band < SKY_BANDS; ++band) {
            for (unsigned y = bands[band]; y < bands[band + 1]; ++y) {
                unsigned top = y * SKY_WIDTH, bottom = (SKY_HEIGHT - 1 - y) * SKY_WIDTH;
                for (unsigned x = 0; x < SKY_WIDTH; ++x) {
                    uint16_t word = palette[band * SKY_COLORS + indices[top + x]];
                    pixels[top + x] = pixels[bottom + x] = word;
                }
            }
        }
        return 1;
    }
    surface_t local_target;
    surface_t *target = attached_target ? attached_target : &local_target;
    *target = surface_make_linear(pixels, FMT_RGBA16, SKY_WIDTH, SKY_HEIGHT);
    // The bank is CPU-loaded and the RDP replaces the entire target.
    data_cache_writeback_invalidate_all();
    rdpq_attach(target, NULL);
    if (!attached_target || !rgba || !play_indexed_block(record, palette, indices, bands)) {
        submit_indexed(palette, indices, bands, 0);
    }
    if (attached_target) {
        rspq_flush();
    } else {
        rdpq_detach_wait();
    }
    return 1;
}

static int decode(uint16_t *pixels, const KiProjectedAsset *asset, unsigned frame, bool rgba) {
    enum {
        ROW_BYTES = SKY_WIDTH * sizeof(uint16_t),
        MAX_ROW_PACKET = ROW_BYTES + 16,
        HEADER_BYTES = 1024 + SKY_ROWS * 2
    };

    if (!pixels || !asset || asset->original_stage != KI1_STAGE_SKY_PLATFORM ||
        frame >= SKY_PHASES || asset->bytes < SKY_TABLE + SKY_PHASES * sizeof(uint32_t)) {
        return 0;
    }
    const uint8_t *table = asset->bundle + SKY_TABLE;
    size_t first = sky_address(table) - sky_address_base;
    if (first <= asset->bytes - 4 && memcmp(asset->bundle + first, "KSC8", 4) == 0) {
        return draw_indexed(pixels, asset->bundle + first, asset->bytes - first, frame, rgba, NULL);
    }
    size_t offset = sky_address(table + frame * sizeof(uint32_t)) - sky_address_base;
    if (offset >= asset->bytes) {
        return 0;
    }
    const uint8_t *record = asset->bundle + offset;
    if (asset->bytes - offset < 8 ||
        (memcmp(record, "KSR1", 4) != 0 && memcmp(record, "KSR2", 4) != 0)) {
        return !rgba && ki_projected_sky_platform_decode(pixels, asset, frame);
    }

    size_t start = (offset + 8 + 15) & ~(size_t)15;
    if (start > asset->bytes || (((uintptr_t)pixels | (uintptr_t)asset->bundle) & 15)) {
        return 0;
    }
    unsigned size = (unsigned)record[4] << 24 | (unsigned)record[5] << 16 |
                    (unsigned)record[6] << 8 | (unsigned)record[7];
    if (size < HEADER_BYTES || size > HEADER_BYTES + SKY_ROWS * MAX_ROW_PACKET ||
        size > asset->bytes - start) {
        return 0;
    }
    const uint8_t *lengths = asset->bundle + start + 1024;
    unsigned total = HEADER_BYTES;
    for (unsigned y = 0; y < SKY_ROWS; ++y) {
        unsigned length = (unsigned)lengths[2 * y] << 8 | lengths[2 * y + 1];
        if (length < 8 || length > MAX_ROW_PACKET || (length & 7)) {
            return 0;
        }
        total += length;
    }
    if (total != size) {
        return 0;
    }
    if (!overlay) {
        rspq_init();
        overlay = rspq_overlay_register(&rsp_sky_platform_packed);
    }
    // Each row packet is checked against the original image by the packer.
    // The RSP overwrites the whole canvas and publishes both reflected halves.
    data_cache_writeback_invalidate_all();
    rspq_write(overlay, 0, PhysicalAddr(asset->bundle + start), PhysicalAddr(pixels),
               PhysicalAddr(result), (unsigned)rgba);
    rspq_wait();
    return *(volatile uint32_t *)UncachedAddr(result) == 1;
}

int ki_sky_platform_decode_packed(uint16_t *pixels, const KiProjectedAsset *asset, unsigned frame) {
    return decode(pixels, asset, frame, false);
}

int ki_sky_platform_decode_packed_rgba(uint16_t *pixels, const KiProjectedAsset *asset,
                                       unsigned frame) {
    return decode(pixels, asset, frame, true);
}

bool ki_sky_platform_attach_indexed_rgba(surface_t *target, uint16_t *pixels,
                                         const KiProjectedAsset *asset, unsigned frame) {
    if (!target || !pixels || !asset || asset->original_stage != KI1_STAGE_SKY_PLATFORM ||
        frame >= SKY_PHASES || asset->bytes < SKY_TABLE + SKY_PHASES * sizeof(uint32_t)) {
        return false;
    }
    size_t first = sky_address(asset->bundle + SKY_TABLE) - sky_address_base;
    if (first > asset->bytes - 4 || memcmp(asset->bundle + first, "KSC8", 4) != 0) {
        return false;
    }
    return draw_indexed(pixels, asset->bundle + first, asset->bytes - first, frame, true, target);
}
