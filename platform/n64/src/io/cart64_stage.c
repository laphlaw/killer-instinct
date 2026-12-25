#include "cart64_stage.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/frontend/media/movie_zstd.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { PAGE = 32768, REFERENCES = 4800, REFERENCE_BYTES = 10800 };

typedef struct {
    uint32_t magic, raw, transformed, prefix, sets, pages;
} StageHeader;

typedef struct {
    uint32_t offset, length;
} PageEntry;

typedef struct {
    FILE *file;
    const PageEntry *entries;
    unsigned file_bytes, data_offset, transformed_bytes;
    void *decoder;
    uint8_t *input;
} StageStream;

typedef struct {
    uint8_t *data;
    unsigned index;
} PageCache;

static bool read_exact(FILE *file, unsigned offset, void *out, unsigned bytes) {
    return fseek(file, offset, SEEK_SET) == 0 && fread(out, 1, bytes, file) == bytes;
}

static bool stage_read(StageStream *stream, PageCache *cache, unsigned offset, uint8_t *output,
                       unsigned length) {
    if (offset > stream->transformed_bytes || length > stream->transformed_bytes - offset) {
        return false;
    }
    while (length) {
        const unsigned page = offset / PAGE;
        unsigned page_bytes = stream->transformed_bytes - page * PAGE;
        if (page_bytes > PAGE) {
            page_bytes = PAGE;
        }
        if (cache->index != page) {
            const PageEntry entry = stream->entries[page];
            const unsigned extent = stream->file_bytes - stream->data_offset;
            if (entry.offset > extent || !entry.length || entry.length > extent - entry.offset ||
                entry.length > page_bytes) {
                return false;
            }
            uint8_t *target = entry.length == page_bytes ? cache->data : stream->input;
            if (!read_exact(stream->file, stream->data_offset + entry.offset, target,
                            entry.length)) {
                return false;
            }
            if (target != cache->data &&
                ki_n64_zstd_decode(stream->decoder, cache->data, page_bytes, target,
                                   entry.length) != page_bytes) {
                return false;
            }
            cache->index = page;
            ki_n64_audio_load_service();
        }
        const unsigned within = offset % PAGE;
        unsigned span = page_bytes - within;
        if (span > length) {
            span = length;
        }
        memcpy(output, cache->data + within, span);
        offset += span;
        output += span;
        length -= span;
    }
    return true;
}

static int displacement(unsigned value) {
    return (value & 1) ? -(int)(value / 2) - 1 : (int)(value / 2);
}

static bool restore_bank(StageStream *stream, const StageHeader *header, uint8_t *bank,
                         uint8_t *page_space) {
    PageCache caches[4];
    for (unsigned i = 0; i < 4; ++i) {
        caches[i] = (PageCache){page_space + i * PAGE, UINT32_MAX};
    }
    if (!stage_read(stream, &caches[0], 0, bank, header->prefix)) {
        return false;
    }
    uint8_t *destination = bank + header->prefix;
    const unsigned plane_bytes = header->sets * REFERENCES;
    uint8_t scan[4][80];
    for (unsigned frame = 0; frame < header->sets; ++frame) {
        for (unsigned row = 0; row < 60; ++row) {
            for (unsigned plane = 0; plane < 4; ++plane) {
                if (!stage_read(stream, &caches[plane],
                                header->prefix + plane * plane_bytes + frame * REFERENCES +
                                    row * 80,
                                scan[plane], 80)) {
                    return false;
                }
            }
            unsigned bits = 0, accumulator = 0;
            for (unsigned col = 0; col < 80; ++col) {
                int dx = displacement(scan[0][col] | (unsigned)scan[1][col] << 8);
                int dy = displacement(scan[2][col] | (unsigned)scan[3][col] << 8);
                unsigned ref = ((int)(row * 1280 + col * 4) + dx + 320 * dy) & 0x3ffff;
                accumulator = (accumulator << 18) | ref;
                bits += 18;
                while (bits >= 8) {
                    bits -= 8;
                    *destination++ = accumulator >> bits;
                }
            }
            if ((row & 7) == 7 && ki_n64_audio_load_yields()) {
                ki_n64_audio_load_service();
            }
        }
    }
    const unsigned written = destination - bank;
    return stage_read(stream, &caches[0], header->prefix + 4 * plane_bytes, destination,
                      header->raw - written);
}

bool ki_n64_cart64_stage_load(FILE *file, unsigned length, void *buffer, unsigned capacity,
                              int *bytes) {
    StageHeader header;
    if (length < sizeof header || !read_exact(file, 0, &header, sizeof header) ||
        header.magic != 0x4b495a31 || header.raw > capacity || header.prefix > header.raw ||
        header.sets > 100 || header.sets * REFERENCE_BYTES > header.raw - header.prefix ||
        header.transformed != header.raw + header.sets * (4 * REFERENCES - REFERENCE_BYTES) ||
        header.pages != (header.transformed + PAGE - 1) / PAGE ||
        header.pages > (length - sizeof header) / sizeof(PageEntry)) {
        return false;
    }

    size_t context_bytes = ki_n64_zstd_context_bytes();
    void *workspace = malloc(context_bytes);
    PageEntry *directory = malloc(header.pages * sizeof *directory);
    uint8_t *scratch = malloc(5 * PAGE);
    const unsigned payload_offset = sizeof header + header.pages * sizeof *directory;
    StageStream stream = {file,
                          directory,
                          length,
                          payload_offset,
                          header.transformed,
                          workspace ? ki_n64_zstd_init(workspace, context_bytes) : NULL,
                          scratch};
    bool ok = stream.decoder && directory && scratch &&
              read_exact(file, sizeof header, directory, header.pages * sizeof *directory) &&
              restore_bank(&stream, &header, buffer, scratch + PAGE);
    free(scratch);
    free(directory);
    free(workspace);
    if (ok) {
        *bytes = header.raw;
    }
    return ok;
}
