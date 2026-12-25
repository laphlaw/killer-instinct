#include "media_frames.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/audio/audio.h"
#include <libdragon.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

enum { FRAME_BYTES = 320 * 240 * 2, SCRATCH_BYTES = FRAME_BYTES + 1024 };

struct KiN64MediaFrames {
    FILE *file;
    uint8_t *directory, *pixels;
    unsigned bytes, clips, entries, frame, frame_bytes;
    bool verify, borrowed_pixels, borrowed_directory;
    uint8_t *ram;
    unsigned loaded;
    unsigned stream_capacity, consumed, cart_address;
    bool display_ready;
    uint8_t *direct_pixels;
};

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

KiN64MediaFrames *ki_n64_media_frames_open(const char *path, const unsigned *counts,
                                           unsigned clips) {
    return ki_n64_media_frames_open_buffer(path, counts, clips, NULL, 0);
}

KiN64MediaFrames *ki_n64_media_frames_open_buffer(const char *path, const unsigned *counts,
                                                  unsigned clips, void *scratch,
                                                  unsigned capacity) {
    return ki_n64_media_frames_open_workspaces(path, counts, clips, scratch, capacity, NULL, 0);
}

KiN64MediaFrames *ki_n64_media_frames_open_workspaces(const char *path, const unsigned *counts,
                                                      unsigned clips, void *scratch,
                                                      unsigned capacity, void *directory,
                                                      unsigned directory_capacity) {
    assertf(scratch ? (!((uintptr_t)scratch & 15) && capacity >= SCRATCH_BYTES) : !capacity,
            "Full-frame borrowed scratch invalid");
    assertf(path && counts && clips && clips <= 128, "Full-frame catalog invalid");
    unsigned frames = 0;
    for (unsigned i = 0; i < clips; ++i) {
        assertf(counts[i] && counts[i] <= 65535, "Full-frame count invalid");
        frames += counts[i];
    }
    unsigned entries = 32 + clips * 8, directory_bytes = entries + frames * 12;
    if (directory) {
        assertf(directory_capacity >= directory_bytes, "Full-frame directory workspace too small");
        uintptr_t a = (uintptr_t)directory, b = (uintptr_t)scratch;
        assertf(!scratch || (a <= b ? b - a >= directory_bytes : a - b >= SCRATCH_BYTES),
                "Full-frame directory overlaps pixels");
    }
    KiN64MediaFrames *m = calloc(1, sizeof *m);
    assertf(m, "Full-frame state allocation failed");
    m->clips = clips;
    m->entries = entries;
    m->verify = true;
    m->frame = UINT32_MAX;
    m->file = ki_n64_asset_fopen(path);
    assertf(m->file, "Full-frame cache missing: %s", path);
    if (setvbuf(m->file, NULL, _IONBF, 0) || fseek(m->file, 0, SEEK_END)) {
        ki_n64_fatal("Full-frame cache seek failed");
    }
    long bytes = ftell(m->file);
    /* Compared unsigned, as before: long and unsigned are both 32 bits here. */
    assertf((unsigned long)bytes >= directory_bytes && bytes <= INT32_MAX,
            "Full-frame cache length invalid");
    m->bytes = bytes;
    rewind(m->file);
    m->borrowed_directory = directory != NULL;
    m->directory = directory ? directory : malloc(directory_bytes);
    assertf(m->directory, "Full-frame directory allocation failed");
    if (!(fread(m->directory, 1, directory_bytes, m->file) == directory_bytes)) {
        ki_n64_fatal("Full-frame directory read failed");
    }
    const uint8_t *p = m->directory;
    unsigned version = be32(p + 4);
    m->display_ready = version == 3 || version == 4;
    bool split = version == 4;
    m->frame_bytes = split ? FRAME_BYTES / 2 : FRAME_BYTES;
    assertf(!split || clips == 2, "Split media requires two clips");
    if (m->display_ready) {
        version = 1;
    }
    assertf(!memcmp(p, "KIVF", 4) && version == 1 && be32(p + 8) == m->bytes &&
                be32(p + 12) == clips && be32(p + 16) == frames &&
                be32(p + 20) == (split ? 160 : 320) && be32(p + 24) == 240 && be32(p + 28) == 32,
            "Full-frame cache header invalid");
    unsigned first = 0;
    for (unsigned i = 0; i < clips; ++i) {
        assertf(be32(p + 32 + i * 8) == first && be32(p + 36 + i * 8) == counts[i],
                "Full-frame clip directory invalid");
        first += counts[i];
    }
    for (unsigned i = 0; i < frames; ++i) {
        const uint8_t *e = p + entries + i * 12;
        unsigned off = be32(e), n = be32(e + 4);
        assertf(off >= directory_bytes && !(off & 15) && off <= m->bytes && n >= 14 &&
                    n <= m->bytes - off,
                "Full-frame extent invalid");
    }
    m->borrowed_pixels = scratch != NULL;
    m->pixels = scratch ? scratch : memalign(16, SCRATCH_BYTES);
    assertf(m->pixels, "Full-frame scratch allocation failed");
    debugf(
        "MEDIA_CACHE bytes=%u clips=%u frames=%u scratch=%u directory=%u source=%s borrowed=%u\n",
        m->bytes, clips, frames, SCRATCH_BYTES, directory_bytes, ki_n64_assets_source(),
        m->borrowed_pixels);
    return m;
}

void ki_n64_media_frames_close(KiN64MediaFrames *m) {
    if (!m) {
        return;
    }
    fclose(m->file);
    if (!m->borrowed_directory) {
        free(m->directory);
    }
    if (!m->borrowed_pixels) {
        free(m->pixels);
    }
    free(m);
}

void ki_n64_media_frames_set_verify(KiN64MediaFrames *m, bool enabled) {
    assertf(m, "Full-frame cache not open");
    if (enabled && !m->verify) {
        m->frame = UINT32_MAX;
    }
    m->verify = enabled;
    debugf("MEDIA_CACHE_VERIFY enabled=%u\n", enabled);
}

unsigned ki_n64_media_frames_file_bytes(const KiN64MediaFrames *m) {
    return m ? m->bytes : 0;
}

bool ki_n64_media_frames_preload_begin(KiN64MediaFrames *m, void *buffer, unsigned capacity) {
    if (!m || !buffer || capacity < m->bytes || ((uintptr_t)buffer & 15)) {
        return false;
    }
    assertf((uintptr_t)buffer + m->bytes <= (uintptr_t)m->pixels ||
                (uintptr_t)m->pixels + SCRATCH_BYTES <= (uintptr_t)buffer,
            "Media preload overlaps pixels");
    if (fseek(m->file, 0, SEEK_SET)) {
        ki_n64_fatal("Media preload seek failed");
    }
    m->cart_address = 0;
    m->ram = buffer;
    m->loaded = 0;
    m->stream_capacity = 0;
    m->consumed = 0;
    m->frame = UINT32_MAX;
    return true;
}

bool ki_n64_media_frames_stream_begin(KiN64MediaFrames *m, void *buffer, unsigned capacity) {
    if (!m || !buffer || ((uintptr_t)buffer & 15) || capacity < 512 || (capacity & 511)) {
        return false;
    }
    unsigned frames = be32(m->directory + 16);
    for (unsigned i = 0; i < frames; ++i) {
        if (be32(m->directory + m->entries + i * 12 + 4) + 512 > capacity) {
            return false;
        }
    }
    assertf((uintptr_t)buffer + capacity <= (uintptr_t)m->pixels ||
                (uintptr_t)m->pixels + SCRATCH_BYTES <= (uintptr_t)buffer,
            "Media stream overlaps pixels");
    if (fseek(m->file, 0, SEEK_SET)) {
        ki_n64_fatal("Media stream seek failed");
    }
    m->cart_address = 0;
    m->ram = buffer;
    m->loaded = m->consumed = 0;
    m->stream_capacity = capacity;
    m->frame = UINT32_MAX;
    return true;
}

bool ki_n64_media_frames_cart_begin(KiN64MediaFrames *m, void *staging, unsigned capacity,
                                    unsigned rom_address) {
    if (!m || !staging || ((uintptr_t)staging & 15) ||
        capacity < (m->frame_bytes == FRAME_BYTES ? 32768 : m->frame_bytes)) {
        return false;
    }
    if (io_read(0x1fff000c) == 0x53437632) {
        if (m->bytes > 0x00290000) {
            return false;
        }
        m->cart_address = 0x13d60000;
        m->loaded = 0;
        if (fseek(m->file, 0, SEEK_SET)) {
            ki_n64_fatal("Media cartridge preload seek failed");
        }
    } else if (rom_address) {
        m->cart_address = rom_address;
        m->loaded = m->bytes;
    } else {
        return false;
    }
    m->ram = staging;
    m->stream_capacity = 0;
    m->consumed = 0;
    m->frame = UINT32_MAX;
    return true;
}

bool ki_n64_media_frames_preload_pending(const KiN64MediaFrames *m) {
    return m && m->ram && m->loaded < m->bytes &&
           (!m->stream_capacity || m->loaded - m->consumed < m->stream_capacity);
}

unsigned ki_n64_media_frames_preload_step(KiN64MediaFrames *m, unsigned chunk_bytes) {
    if (!ki_n64_media_frames_preload_pending(m)) {
        return 0;
    }
    unsigned n = m->bytes - m->loaded;
    if (n > chunk_bytes) {
        n = chunk_bytes;
    }
    if (m->cart_address) {
        if (!(n <= 32768 && fread(m->ram, 1, n, m->file) == n)) {
            ki_n64_fatal("Media cartridge preload read failed");
        }
        unsigned transfer = (n + 1) & ~1u;
        if (transfer != n) {
            m->ram[n] = 0;
        }
        data_cache_hit_writeback(m->ram, transfer);
        dma_write(m->ram, m->cart_address + m->loaded, transfer);
        m->loaded += n;
        ki_n64_audio_pump();
        return n;
    }
    unsigned at = m->loaded;
    if (m->stream_capacity) {
        unsigned free = m->stream_capacity - (m->loaded - m->consumed);
        at %= m->stream_capacity;
        if (n > free) {
            n = free;
        }
        if (n > m->stream_capacity - at) {
            n = m->stream_capacity - at;
        }
    }
    if (!(n && fread(m->ram + at, 1, n, m->file) == n)) {
        ki_n64_fatal("Media preload read failed");
    }
    m->loaded += n;
    ki_n64_audio_pump();
    return n;
}

static unsigned varint(const uint8_t **p, const uint8_t *end) {
    unsigned value = 0;
    for (unsigned shift = 0; shift <= 28; shift += 7) {
        assertf(*p < end, "Truncated media header");
        unsigned b = *(*p)++;
        assertf(shift < 28 || b <= 15, "Media varint overflow");
        value |= (b & 127) << shift;
        if (!(b & 128)) {
            return value;
        }
    }
    ki_n64_fatal("Invalid media varint");
}

static void copy_ram(KiN64MediaFrames *m, unsigned offset, void *dest, unsigned bytes) {
    if (m->cart_address) {
        assertf(!((uintptr_t)dest & 15) && bytes <= 32, "Cartridge header buffer invalid");
        data_cache_hit_writeback_invalidate(dest, 32);
        dma_read(dest, m->cart_address + offset, bytes);
        return;
    }
    if (!m->stream_capacity) {
        memcpy(dest, m->ram + offset, bytes);
        return;
    }
    assertf(offset >= m->consumed && offset + bytes <= m->loaded, "Unbuffered media record");
    unsigned at = offset % m->stream_capacity, first = m->stream_capacity - at;
    if (first > bytes) {
        first = bytes;
    }
    memcpy(dest, m->ram + at, first);
    if (bytes > first) {
        memcpy((uint8_t *)dest + first, m->ram, bytes - first);
    }
}

extern int ki_n64_media_lz4(const uint8_t *, size_t, uint8_t *, size_t);

static void decode_ram(KiN64MediaFrames *m, unsigned offset, unsigned bytes) {
    uint8_t *output = m->direct_pixels ? m->direct_pixels : m->pixels;
    _Alignas(16) uint8_t header[32];
    unsigned header_bytes = bytes < 24 ? bytes : 24;
    copy_ram(m, offset, header, header_bytes);
    const uint8_t *record = header, *p = record + 5, *end = record + header_bytes;
    assertf(bytes >= 14 && !memcmp(record, "DCA5", 4) && (record[4] & 15) == 4,
            "RAM media requires DCA5 LZ4 window32");
    unsigned compressed = varint(&p, end), raw = varint(&p, end), margin = varint(&p, end);
    p += ((p - record) & 1);
    assertf(raw == m->frame_bytes && compressed == bytes - (unsigned)(p - record) &&
                compressed <= raw && margin <= SCRATCH_BYTES - raw - 8,
            "Invalid RAM media record");
    unsigned at = (raw + margin + 8 - compressed + 3) & ~3u;
    assertf(at + compressed + 8 <= SCRATCH_BYTES, "RAM media scratch overflow");
    unsigned start = offset + (p - record);
    if (m->cart_address) {
        unsigned aligned = at & ~15u;
        memset(m->pixels + at + compressed, 0, 8);
        data_cache_hit_writeback_invalidate(m->pixels + aligned, SCRATCH_BYTES - aligned);
        dma_read_async(m->pixels + at, m->cart_address + start, (compressed + 1) & ~1u);
        /* The decoder returns the bytes it wrote as an int. */
        if (!((unsigned)ki_n64_media_lz4(m->pixels + at, compressed, output, raw) == raw)) {
            ki_n64_fatal("Cartridge media decompression failed");
        }
        return;
    }
    unsigned pos = m->stream_capacity ? start % m->stream_capacity : start;
    unsigned contiguous = m->stream_capacity ? m->stream_capacity - pos : m->loaded - start;
    /* The SDK decoder also supports disjoint memory buffers. Its literal loop
     * may read up to eight extra bytes: use direct input only while those bytes
     * are resident and before the ring boundary. Wrapped/tail records copy. */
    if (compressed + 8 <= contiguous && offset + bytes + 8 <= m->loaded) {
        if (!((unsigned)ki_n64_media_lz4(m->ram + pos, compressed, output, raw) == raw)) {
            ki_n64_fatal("RAM media decompression failed");
        }
        return;
    }
    copy_ram(m, start, m->pixels + at, compressed);
    if (!((unsigned)ki_n64_media_lz4(m->pixels + at, compressed, output, raw) == raw)) {
        ki_n64_fatal("RAM media decompression failed");
    }
}

const uint16_t *ki_n64_media_frames_pixels(KiN64MediaFrames *m, unsigned clip, unsigned frame) {
    assertf(m && clip < m->clips, "Full-frame draw invalid");
    const uint8_t *catalog = m->directory + 32 + clip * 8;
    unsigned count = be32(catalog + 4);
    if (frame >= count) {
        frame = count - 1;
    }
    unsigned index = be32(catalog) + frame;
    if (m->frame != index) {
        const uint8_t *entry = m->directory + m->entries + index * 12;
        int bytes = be32(entry + 4), capacity = SCRATCH_BYTES;
        uint64_t start = get_ticks();
        if (m->stream_capacity) {
            unsigned offset = be32(entry);
            if (offset < m->consumed) {
                m->consumed = m->loaded = offset & ~511u;
                if (fseek(m->file, m->loaded, SEEK_SET)) {
                    ki_n64_fatal("Media stream rewind failed");
                }
            }
            while (m->loaded < offset + (unsigned)bytes) {
                if (!ki_n64_media_frames_preload_step(m, 8192)) {
                    ki_n64_fatal("Media stream too small");
                }
            }
        } else {
            assertf(!ki_n64_media_frames_preload_pending(m),
                    "Media playback before preload finished");
        }
        if (!m->ram && fseek(m->file, be32(entry), SEEK_SET)) {
            ki_n64_fatal("Full-frame record seek failed");
        }
        unsigned seek_us = TIMER_MICROS(get_ticks() - start);
        start = get_ticks();
        if (m->ram) {
            decode_ram(m, be32(entry), bytes);
            if (m->stream_capacity) {
                m->consumed = (be32(entry) + bytes) & ~511u;
            }
        } else if (!(asset_loadf_into(m->file, &bytes, m->pixels, &capacity) &&
                     bytes == FRAME_BYTES)) {
            ki_n64_fatal("Full-frame decompression failed");
        }
        unsigned read_decode_us = TIMER_MICROS(get_ticks() - start), verify_us = 0;
        uint32_t hash = 0;
        if (m->verify) {
            start = get_ticks();
            hash = 2166136261u;
            const uint8_t *output = m->direct_pixels ? m->direct_pixels : m->pixels;
            for (unsigned i = 0; i < m->frame_bytes; ++i) {
                hash = (hash ^ output[i]) * 16777619u;
            }
            verify_us = TIMER_MICROS(get_ticks() - start);
            assertf(hash == be32(entry + 8), "Original full-frame cache mismatch");
        }
        m->frame = index;
        debugf("MEDIA_CACHE_FRAME clip=%u frame=%u bytes=%u seek_us=%u read_decode_us=%u "
               "verify_us=%u verified=%u hash=%08lx\n",
               clip, frame, (unsigned)be32(entry + 4), seek_us, read_decode_us, verify_us,
               m->verify, (unsigned long)hash);
        ki_n64_audio_pump();
    }
    return (const uint16_t *)m->pixels;
}

void ki_n64_media_frames_display(KiN64MediaFrames *m, unsigned clip, unsigned frame,
                                 uint16_t *rgba) {
    assertf(m && m->ram && m->display_ready && rgba && !((uintptr_t)rgba & 15),
            "Direct media display requires buffered RGBA16 frames");
    assertf((uintptr_t)rgba + FRAME_BYTES <= (uintptr_t)m->ram ||
                (uintptr_t)m->ram + (m->cart_address
                                         ? (m->frame_bytes == FRAME_BYTES ? 32768 : m->frame_bytes)
                                     : m->stream_capacity ? m->stream_capacity
                                                          : m->bytes) <=
                    (uintptr_t)rgba,
            "Direct media display overlaps input");
    if (m->frame_bytes != FRAME_BYTES) {
        assertf(m->cart_address && !ki_n64_media_frames_preload_pending(m),
                "Split media requires a complete cartridge cache");
        /* The SD transfer buffer is free once the compressed clips are staged. */
        m->direct_pixels = m->ram;
        for (unsigned side = 0; side < 2; ++side) {
            m->frame = UINT32_MAX;
            ki_n64_media_frames_pixels(m, side, frame);
            for (unsigned y = 0; y < 240; ++y) {
                memcpy(rgba + y * 320 + side * 160, m->ram + y * 320, 320);
            }
        }
    } else {
        m->frame = UINT32_MAX;
        m->direct_pixels = (uint8_t *)rgba;
        ki_n64_media_frames_pixels(m, clip, frame);
    }
    m->direct_pixels = NULL;
    m->frame = UINT32_MAX;
    data_cache_hit_writeback(rgba, FRAME_BYTES);
}

void ki_n64_media_frames_draw(KiN64MediaFrames *m, unsigned clip, unsigned frame, uint16_t *out) {
    assertf(out, "Full-frame output missing");
    memcpy(out, ki_n64_media_frames_pixels(m, clip, frame), FRAME_BYTES);
}
