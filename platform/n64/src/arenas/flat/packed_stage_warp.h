#pragma once
#include "stage_warp_decode.h"
#include "core/stages.h"

/* Interior strips store tile coordinates and a signed source shift in
 * three bytes. Wrap and clamp pieces carry their exact pixel coordinates. */
enum { KI_PACKED_WARP_VIEWS = 693, KI_PACKED_WARP_BYTES = 1024, KI_PACKED_WARP_ENTRY_BYTES = 8 };

typedef struct {
    _Alignas(16) uint32_t header[8];
    pi_addr_t rom;
    bool checked;
} KiPackedWarpBank;

static KiPackedWarpBank industrial_warehouse_warp_bank, altar_warp_bank, tiger_shrine_warp_bank;
static _Alignas(16) uint8_t packed_warp_view[KI_PACKED_WARP_BYTES];
static _Alignas(16) uint32_t packed_warp_index[4];

typedef struct {
    KiWarpDecoder decoder;
    _Alignas(16) uint8_t input[KI_PACKED_WARP_BYTES];
} KiPackedWarpWorkspace;

static KiPackedWarpWorkspace *packed_warp_workspace;
static KiPackedWarpBank *packed_warp_owner;

static KiPackedWarpBank *ki_packed_warp_open(unsigned arena) {
    KiPackedWarpBank *bank;
    const char *path;
    switch (arena) {
    case KI1_STAGE_TIGER_SHRINE:
        bank = &tiger_shrine_warp_bank;
        path = "/zz-temple-packed-strips.bin";
        break;
    case KI1_STAGE_ALTAR:
        bank = &altar_warp_bank;
        path = "/zz-factory-packed-strips.bin";
        break;
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        bank = &industrial_warehouse_warp_bank;
        path = "/zz-catwalk-packed-strips.bin";
        break;
    default:
        return NULL;
    }
    if (!bank->checked) {
        bank->checked = true;
        bank->rom = dfs_rom_addr(path);
        int file_bytes = dfs_rom_size(path);
        if (!bank->rom || file_bytes < (int)sizeof bank->header) {
            bank->rom = 0;
            return NULL;
        }
        data_cache_hit_invalidate(bank->header, sizeof bank->header);
        dma_read(bank->header, bank->rom, sizeof bank->header);
        const uint32_t *h = bank->header;
        const unsigned index = sizeof bank->header + (h[1] == 3 ? WARP_CONTEXTS * WARP_SYMBOLS : 0);
        const unsigned start = index + KI_PACKED_WARP_VIEWS * KI_PACKED_WARP_ENTRY_BYTES;
        if (h[0] != UINT32_C(0x4b495752) || (h[1] != 2 && h[1] != 3) || h[2] != arena ||
            h[3] != KI_PACKED_WARP_VIEWS || h[4] != index || h[5] != start ||
            start > (unsigned)file_bytes || h[6] != (unsigned)file_bytes - start ||
            h[7] > sizeof packed_warp_view) {
            bank->rom = 0;
        }
    }
    return bank->rom ? bank : NULL;
}

static void ki_packed_warp_release(void) {
    free(packed_warp_workspace);
    packed_warp_workspace = NULL;
    packed_warp_owner = NULL;
}

static void ki_packed_warp_prepare(unsigned arena) {
    KiPackedWarpBank *bank = ki_packed_warp_open(arena);
    if (bank == packed_warp_owner) {
        return;
    }
    ki_packed_warp_release();
    if (!bank || bank->header[1] != 3) {
        return;
    }

    KiPackedWarpWorkspace *workspace = memalign(16, sizeof *workspace);
    if (!workspace) {
        return;
    }
    /* The codebook is stored immediately after the version-3 header.
     * Build the lookup tables while the arena is loading. */
    _Alignas(16) uint8_t lengths[WARP_CONTEXTS * WARP_SYMBOLS];
    data_cache_hit_invalidate(lengths, sizeof lengths);
    dma_read(lengths, bank->rom + sizeof bank->header, sizeof lengths);
    if (!warp_init(&workspace->decoder, lengths)) {
        free(workspace);
        return;
    }
    packed_warp_workspace = workspace;
    packed_warp_owner = bank;
}

static unsigned ki_packed_warp_load_view(unsigned arena, unsigned scroll) {
    if (!(scroll & 7)) {
        return 0;
    }
    const unsigned id = (scroll >> 3) * 7 + (scroll & 7) - 1;
    if (id >= KI_PACKED_WARP_VIEWS) {
        return 0;
    }
    KiPackedWarpBank *bank = ki_packed_warp_open(arena);
    if (!bank) {
        return 0;
    }

    /* PI DMA writes RDRAM. The previous scroll's index and record may
     * still be resident in the CPU cache on the same stage keyframe. */
    const uint32_t *h = bank->header;
    data_cache_hit_invalidate(packed_warp_index, sizeof packed_warp_index);
    dma_read(packed_warp_index, bank->rom + h[4] + KI_PACKED_WARP_ENTRY_BYTES * id,
             KI_PACKED_WARP_ENTRY_BYTES);
    const unsigned offset = packed_warp_index[0], extent = packed_warp_index[1];
    const unsigned bytes = h[1] == 3 ? extent & 0xffffu : extent;
    const unsigned raw = h[1] == 3 ? extent >> 16 : extent;
    const unsigned payload = h[6];
    if (!bytes || ((offset | bytes | raw) & 1) || bytes > raw || raw > sizeof packed_warp_view ||
        offset > payload || bytes > payload - offset) {
        return 0;
    }
    if (bytes == raw) {
        data_cache_hit_invalidate(packed_warp_view, (bytes + 15) & ~15u);
        dma_read(packed_warp_view, bank->rom + h[5] + offset, bytes);
        return raw;
    }
    if (packed_warp_owner != bank) {
        return 0;
    }
    KiPackedWarpWorkspace *workspace = packed_warp_workspace;
    data_cache_hit_invalidate(workspace->input, (bytes + 15) & ~15u);
    dma_read(workspace->input, bank->rom + h[5] + offset, bytes);
    return warp_decode(&workspace->decoder, workspace->input, bytes, packed_warp_view, raw) ? raw
                                                                                            : 0;
}

static bool ki_packed_warp_emit_view(unsigned arena, const surface_t *image, const surface_t *left,
                                     const surface_t *right, unsigned scroll, bool group_loads) {
    const unsigned bytes = ki_packed_warp_load_view(arena, scroll);
    if (!bytes) {
        return false;
    }
    KiPackedWarpLoad pending = {0};
    KiPackedWarpLoad *load = group_loads ? &pending : NULL;
    const uint8_t *p = packed_warp_view, *end = p + bytes;
    while (p < end) {
        const unsigned y = *p++;
        if (y == 255) {
            if (end - p <= 1 && stage_raw_count && !stage_raw_overflow) {
                ki_packed_warp_finish_load(&pending);
                return true;
            }
            break;
        }
        if (y >= 240 || p == end) {
            break;
        }
        const unsigned count = *p++;
        for (unsigned i = 0; i < count; ++i) {
            if (end - p < 3) {
                goto fallback;
            }
            if (*p & 128) {
                if (end - p < 6) {
                    goto fallback;
                }
                const unsigned token =
                    (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
                const unsigned source_y = p[4], height = p[5];
                p += 6;
                const unsigned x = (token >> 20) & 511, source_x = (token >> 11) & 511,
                               width = (token >> 3) & 255;
                const unsigned plane = token & 7;
                const surface_t *source = plane == 0   ? image
                                          : plane == 2 ? left
                                          : plane == 4 ? right
                                                       : NULL;
                if (!source || !width || !height || width > 240 || x + width > 320 ||
                    y + height > 240 || source_x + width > source->width ||
                    source_y + height > source->height ||
                    (((width * 2 + 7) & ~7) * height > 4096)) {
                    goto fallback;
                }
                ki_packed_warp_piece(load, source, x, y, source_x, source_y, width, height);
            } else {
                const int shift = (int)p[0] - 64;
                const unsigned token = (unsigned)p[1] << 8 | p[2];
                p += 3;
                const int x = (token & 63) * 8, width = ((token >> 6) & 31) * 8,
                          height = (token >> 11) * 8;
                if (!width || !height || width > 240 || x + width > 320 || y + height > 240 ||
                    x + shift < 0 || x + shift + width > 320 ||
                    (unsigned)width * 2 * height > 4096) {
                    goto fallback;
                }
                ki_packed_warp_piece(load, image, x, y, x + shift, y, width, height);
            }
        }
    }
fallback:
    stage_raw_count = stage_raw_pieces = 0;
    stage_raw_overflow = false;
    return false;
}
