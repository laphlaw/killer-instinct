#include "fighter_bank.h"
#include "fighter_rows.h"
#include "assets.h"
#include "platform/n64/src/frontend/media/movie_zstd.h"
#include <malloc.h>
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>

enum {
    PAGE_BYTES = 16384,
    LZ4_GUARD_BYTES = 8,
    /* Preserve the workspace layout and alignment of the Zstd context. */
    DECODED_PAGE_BYTES = PAGE_BYTES + 64,
    CACHED_PAGES = 9,
};

static const uint32_t page_rows = UINT32_C(0x40000000);
static const uint32_t page_lz4 = UINT32_C(0x80000000);

extern int ki_n64_media_lz4(const uint8_t *, size_t, uint8_t *, size_t);

typedef struct {
    uint32_t magic, raw_bytes, page_bytes, page_count;
} BankHeader;

typedef struct {
    uint32_t offset, bytes;
} BankPage;

static void *workspace, *decoder;
static uint8_t *compressed;

typedef struct {
    const KiN64FighterBank *bank;
    unsigned number;
    uint8_t *data;
} CachedPage;

/* Body poses, glow poses and their headers can alternate within one rendered frame. */
static CachedPage pages[CACHED_PAGES];

bool ki_n64_fighter_bank_workspace(bool needed) {
    if (!needed) {
        /* Row restoration can exchange the DMA input with any page. */
        free(compressed);
        compressed = NULL;
        for (unsigned i = 0; i < CACHED_PAGES; ++i) {
            free(pages[i].data);
        }
        free(workspace);
        workspace = decoder = NULL;
        memset(pages, 0, sizeof pages);
        return true;
    }
    if (workspace) {
        return true;
    }

    const size_t context_bytes = ki_n64_zstd_context_bytes();
    workspace = memalign(16, context_bytes);
    if (!workspace) {
        return false;
    }
    /* Keep all nine cache entries. Small independent buffers can also use
     * the holes left by the video decoder after a stage or movie change. */
    compressed = memalign(16, DECODED_PAGE_BYTES);
    if (!compressed) {
        ki_n64_fighter_bank_workspace(false);
        return false;
    }
    for (unsigned i = 0; i < CACHED_PAGES; ++i) {
        pages[i].data = memalign(16, DECODED_PAGE_BYTES);
        if (!pages[i].data) {
            ki_n64_fighter_bank_workspace(false);
            return false;
        }
    }
    decoder = ki_n64_zstd_init(workspace, context_bytes);
    if (!decoder) {
        ki_n64_fighter_bank_workspace(false);
        return false;
    }
    return true;
}

static bool read_packed(const KiN64FighterBank *bank, unsigned at, void *out, unsigned bytes) {
    return ki_n64_asset_read_at(bank->handle, bank->packed_address + at, out, bytes);
}

bool ki_n64_fighter_bank_open(KiN64FighterBank *bank, const char *path, uint32_t bytes) {
    const int handle = ki_n64_asset_open(path);
    if (handle < 0) {
        return false;
    }

    const int length = ki_n64_asset_size(handle);
    KiN64FighterBank candidate = {.handle = handle, .raw_bytes = bytes};
    /* KFI1 keeps ordinary reads contiguous in DragonFS and preserves
     * the logical offsets of the original bank. */
    uint32_t layout[4] __attribute__((aligned(16)));
    bool valid = length >= (int)sizeof layout &&
                 ki_n64_asset_read_at(handle, 0, layout, sizeof layout) &&
                 layout[0] == UINT32_C(0x4b464931);
    if (valid) {
        const uint32_t prefix = layout[1];
        valid = prefix >= 16 && prefix % 16 == 0 && prefix < bytes &&
                prefix <= (unsigned)length - sizeof layout &&
                layout[2] == (unsigned)length - sizeof layout - prefix && layout[3] == 0;
        if (valid) {
            candidate.raw_prefix = prefix;
            candidate.prefix_address = sizeof layout;
            candidate.packed_address = sizeof layout + prefix;
            candidate.file_bytes = layout[2];
        }
    }
    BankHeader header __attribute__((aligned(16)));
    const unsigned packed_bytes = bytes - candidate.raw_prefix;
    valid = valid && packed_bytes && candidate.file_bytes >= sizeof header &&
            read_packed(&candidate, 0, &header, sizeof header) &&
            header.raw_bytes == packed_bytes && header.page_bytes == PAGE_BYTES;
    if (valid) {
        const unsigned page_count = (packed_bytes - 1) / PAGE_BYTES + 1;
        candidate.data_offset = sizeof header + page_count * sizeof(BankPage);
        candidate.mixed_pages = header.magic == UINT32_C(0x4b465a32);
        valid = (candidate.mixed_pages || header.magic == UINT32_C(0x4b465a31)) &&
                header.page_count == page_count && candidate.file_bytes >= candidate.data_offset;
    }
    if (!valid || !ki_n64_fighter_bank_workspace(true)) {
        ki_n64_asset_close(handle);
        return false;
    }
    *bank = candidate;
    return true;
}

static bool read_page_span(const KiN64FighterBank *bank, unsigned page, unsigned raw_bytes,
                           unsigned within, void *out, unsigned bytes) {
    unsigned slot = 0;
    while (slot < CACHED_PAGES && (pages[slot].bank != bank || pages[slot].number != page)) {
        ++slot;
    }
    if (slot == CACHED_PAGES) {
        slot = CACHED_PAGES - 1;
        uint8_t *decoded = pages[slot].data;
        BankPage entry __attribute__((aligned(16)));
        const unsigned directory = sizeof(BankHeader) + page * sizeof entry;
        const unsigned extent = bank->file_bytes - bank->data_offset;
        if (!read_packed(bank, directory, &entry, sizeof entry)) {
            return false;
        }
        /* KFZ2 uses the high bit in the page extent for an independent LZ4 block. */
        const bool lz4 = bank->mixed_pages && (entry.bytes & page_lz4);
        const bool rows = bank->mixed_pages && (entry.bytes & page_rows);
        if (rows && lz4) {
            return false;
        }
        if (bank->mixed_pages) {
            entry.bytes &= ~(page_lz4 | page_rows);
        }
        if (entry.offset > extent || !entry.bytes || entry.bytes > extent - entry.offset ||
            entry.bytes > raw_bytes || (lz4 && entry.bytes > PAGE_BYTES - LZ4_GUARD_BYTES)) {
            return false;
        }

        const unsigned data = bank->data_offset + entry.offset;
        pages[slot].bank = NULL;
        uint8_t *input = !lz4 && !rows && entry.bytes == raw_bytes ? decoded : compressed;
        if (!read_packed(bank, data, input, entry.bytes)) {
            return false;
        }
        if (lz4) {
            /* The assembly decoder may read one guarded word beyond its input. */
            memset(compressed + entry.bytes, 0, LZ4_GUARD_BYTES);
            if (ki_n64_media_lz4(compressed, entry.bytes, decoded, raw_bytes) != (int)raw_bytes) {
                return false;
            }
        } else if (rows) {
            size_t length =
                ki_n64_zstd_decode(decoder, decoded, DECODED_PAGE_BYTES, compressed, entry.bytes);
            /* Reuse the spent DMA input as the cache slot, keeping all nine pages. */
            if (length > DECODED_PAGE_BYTES ||
                !ki_restore_body_rows(compressed, raw_bytes, decoded, length)) {
                return false;
            }
            pages[slot].data = compressed;
            compressed = decoded;
        } else if (input == compressed && ki_n64_zstd_decode(decoder, decoded, raw_bytes, input,
                                                             entry.bytes) != raw_bytes) {
            return false;
        }
        pages[slot].bank = bank;
        pages[slot].number = page;
    }
    CachedPage hit = pages[slot];
    memmove(pages + 1, pages, slot * sizeof hit);
    pages[0] = hit;
    memcpy(out, hit.data + within, bytes);
    return true;
}

bool ki_n64_fighter_bank_read(const KiN64FighterBank *bank, uint32_t offset, void *target,
                              unsigned bytes) {
    if (!decoder || offset > bank->raw_bytes || bytes > bank->raw_bytes - offset) {
        return false;
    }

    uint8_t *out = target;
    if (offset < bank->raw_prefix) {
        unsigned span = bank->raw_prefix - offset;
        if (span > bytes) {
            span = bytes;
        }
        if (!ki_n64_asset_read_at(bank->handle, bank->prefix_address + offset, out, span)) {
            return false;
        }
        offset += span;
        bytes -= span;
        out += span;
    }
    if (!bytes) {
        return true;
    }
    offset -= bank->raw_prefix;
    while (bytes) {
        const unsigned page = offset / PAGE_BYTES;
        const unsigned within = offset % PAGE_BYTES;
        unsigned raw_bytes = bank->raw_bytes - bank->raw_prefix - page * PAGE_BYTES;
        if (raw_bytes > PAGE_BYTES) {
            raw_bytes = PAGE_BYTES;
        }
        unsigned span = raw_bytes - within;
        if (span > bytes) {
            span = bytes;
        }
        const bool ok = read_page_span(bank, page, raw_bytes, within, out, span);
        if (!ok) {
            return false;
        }
        offset += span;
        out += span;
        bytes -= span;
    }
    return true;
}
