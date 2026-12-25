#include "cold_assets.h"
#include "assets.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/third_party/lzma/LzmaDec.h"
#include "platform/n64/src/frontend/media/movie_zstd.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { CHUNK = 4096, BLOCKS = 4800, MAP_BYTES = 11400, REF_BYTES = 10800 };

static uint32_t disk_word(uint32_t word) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return __builtin_bswap32(word);
#else
    return word;
#endif
}

static bool read_words(FILE *file, uint32_t *words, unsigned count) {
    if (fread(words, sizeof *words, count, file) != count) {
        return false;
    }
    for (unsigned i = 0; i < count; ++i) {
        words[i] = disk_word(words[i]);
    }
    return true;
}

static void *allocate(ISzAllocPtr allocator, size_t bytes) {
    (void)allocator;
    return malloc(bytes);
}

static void release(ISzAllocPtr allocator, void *p) {
    (void)allocator;
    free(p);
}

static const ISzAlloc allocator = {allocate, release};

typedef struct {
    CLzmaDec decoder;
    uint8_t input[CHUNK];
} LoadDecoder;

/* The final phase bank is the history dictionary. No second image-sized allocation.
 * Bound the work between audio service calls even when a short input expands a long way. */
static bool expand(LoadDecoder *load, FILE *file, const uint8_t *memory, unsigned packed,
                   uint8_t *dest, unsigned size) {
    if (!packed || !size) {
        return false;
    }
    CLzmaDec *d = &load->decoder;
    d->dic = dest;
    d->dicBufSize = size;
    LzmaDec_Init(d);
    const uint8_t *in = memory;
    size_t available = memory ? packed : 0;
    unsigned unread = memory ? 0 : packed;
    for (;;) {
        if (!available && unread) {
            available = unread > CHUNK ? CHUNK : unread;
            if (fread(load->input, 1, available, file) != available) {
                return false;
            }
            in = load->input;
            unread -= available;
        }
        size_t before = d->dicPos, consumed = available;
        size_t limit = size - before < CHUNK ? size : before + CHUNK;
        ELzmaStatus status;
        SRes result = LzmaDec_DecodeToDic(
            d, limit, in, &consumed, limit == size ? LZMA_FINISH_END : LZMA_FINISH_ANY, &status);
        if (result != SZ_OK || consumed > available || d->dicPos > size) {
            return false;
        }
        in += consumed;
        available -= consumed;
        ki_n64_audio_load_service();
        if (status == LZMA_STATUS_FINISHED_WITH_MARK) {
            return d->dicPos == size && !available && !unread;
        }
        if (!consumed && d->dicPos == before) {
            return false;
        }
    }
}

typedef struct {
    uint32_t magic, size, prefix, maps, key_bytes, map_bytes, motion_bytes, embedded, poses,
        max_pose;
} StageArchive;

/* Recover an integral number of bytes per pose. Native body colors are palette byte
 * offsets; bit zero is discarded by both the CPU and RSP. Flags 6 and 7 are unused. */
static unsigned palette_bits(const uint8_t *pixels) {
    uint64_t word;
    memcpy(&word, pixels, sizeof word);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    word = __builtin_bswap64(word);
#endif
    return ((word & UINT64_C(0x0101010101010101)) * UINT64_C(0x0102040810204080)) >> 56;
}

static bool extract_pose(const uint8_t *pose, unsigned size, uint8_t *dest, unsigned limit,
                         unsigned *written) {
    if (size < 8) {
        return false;
    }
    unsigned rows = pose[6] | (unsigned)pose[7] << 8;
    unsigned pos = 8, accumulator = 0, bits = 0, count = 0;
    for (unsigned y = 0; y < rows; ++y) {
        if (pos >= size || !pose[pos] || pose[pos] > size - pos) {
            return false;
        }
        unsigned end = pos + pose[pos];
        ++pos;
        while (pos < end) {
            if (end - pos < 3) {
                return false;
            }
            unsigned n = pose[pos + 2];
            if (n > end - pos - 3) {
                return false;
            }
            accumulator = (accumulator << 2) | (pose[pos] >> 6);
            bits += 2;
            pos += 3;
            if (bits >= 8) {
                bits -= 8;
                dest[count++] = accumulator >> bits;
                if (count == limit) {
                    goto done;
                }
            }
            /* Gather eight palette low bits in stream order. Each group emits
             * one byte and leaves the same number of pending flag bits. */
            while (n >= 8) {
                accumulator = (accumulator << 8) | palette_bits(pose + pos);
                dest[count++] = accumulator >> bits;
                if (count == limit) {
                    goto done;
                }
                pos += 8;
                n -= 8;
            }
            if (n) {
                /* The pose allocation has seven padding bytes for this final
                 * read. Discard every bit outside the current run. */
                accumulator = (accumulator << n) | (palette_bits(pose + pos) >> (8 - n));
                pos += n;
                bits += n;
                if (bits >= 8) {
                    bits -= 8;
                    dest[count++] = accumulator >> bits;
                    if (count == limit) {
                        goto done;
                    }
                }
            }
        }
    }
done:
    *written = count;
    return count != 0;
}

/* One pose per call, with the directory and output in the unused selection
 * flash frames. No heap allocation or open stage stream across UI ticks. */
struct KiStagePreload {
    StageArchive archive;
    unsigned bank_bytes, index, written;
    int fighter;
    uint32_t entries[];
};

static uint8_t *prefix_data(const KiStagePreload *p) {
    return (uint8_t *)(p->entries + 2 * p->archive.poses);
}

KiStagePreload *ki_n64_stage_preload_begin(const char *path, void *memory, size_t bytes,
                                           bool *borrowed) {
    *borrowed = false;
    KiStagePreload *p = memory;
    if (!p || ((uintptr_t)p & 15) || bytes < sizeof *p) {
        return NULL;
    }
    FILE *file = ki_n64_asset_fopen(path);
    if (!file) {
        return NULL;
    }
    uint32_t h[10];
    bool ok = read_words(file, h, 10) && h[0] == KI_STAGE_PAGED && h[8] && h[8] <= 10000 && h[7] &&
              h[7] <= h[5] && h[9] <= 32768 &&
              sizeof *p + 8 * h[8] + (uint64_t)h[7] + h[9] + 22 <= bytes;
    if (ok) {
        /* Even a short directory read can overwrite selection artwork. */
        *borrowed = true;
        ok = read_words(file, p->entries, 2 * h[8]);
    }
    fclose(file);
    if (!ok) {
        return NULL;
    }
    p->archive = (StageArchive){h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8], h[9]};
    p->fighter = ki_n64_asset_open("/fighter-stream.bin");
    if (p->fighter < 0) {
        return NULL;
    }
    uint32_t bank[4] __attribute__((aligned(16)));
    if (!ki_n64_asset_read_at(p->fighter, 0, bank, sizeof bank) ||
        disk_word(bank[0]) != 0x4b464931) {
        ki_n64_asset_close(p->fighter);
        return NULL;
    }
    p->bank_bytes = disk_word(bank[1]);
    p->index = p->written = 0;
    return p;
}

unsigned ki_n64_stage_preload_stop(KiStagePreload *p) {
    if (p->fighter >= 0) {
        ki_n64_asset_close(p->fighter);
        p->fighter = -1;
    }
    return p->written;
}

static bool read_pose(int fighter, unsigned bank_bytes, const StageArchive *s,
                      const uint32_t *entry, uint8_t *pose, uint8_t *out, unsigned *at) {
    unsigned n;
    if (entry[0] > bank_bytes || entry[1] > bank_bytes - entry[0] || entry[1] > s->max_pose ||
        *at >= s->embedded || !ki_n64_asset_read_at(fighter, 16 + entry[0], pose, entry[1]) ||
        !extract_pose(pose, entry[1], out + *at, s->embedded - *at, &n)) {
        return false;
    }
    *at += n;
    return true;
}

bool ki_n64_stage_preload_step(KiStagePreload *p) {
    if (p->fighter < 0) {
        return false;
    }
    uint8_t *out = prefix_data(p);
    uint8_t *pose = (uint8_t *)(((uintptr_t)(out + p->archive.embedded) + 15) & ~(uintptr_t)15);
    if (!read_pose(p->fighter, p->bank_bytes, &p->archive, p->entries + 2 * p->index, pose, out,
                   &p->written) ||
        ++p->index == p->archive.poses) {
        ki_n64_stage_preload_stop(p);
        return false;
    }
    return true;
}

static bool read_map_prefix(FILE *file, const StageArchive *s, uint8_t *out,
                            const KiStagePreload *preload) {
    if (!s->poses) {
        return !s->embedded;
    }
    unsigned at = 0, first = 0;
    if (preload && !memcmp(&preload->archive, s, sizeof *s)) {
        at = preload->written;
        first = preload->index;
        if (fseek(file, 8 * first, SEEK_CUR)) {
            return false;
        }
        memmove(out, prefix_data(preload), at);
        if (first == s->poses) {
            return at == s->embedded;
        }
    }
    int h = ki_n64_asset_open("/fighter-stream.bin");
    if (h < 0) {
        return false;
    }
    uint32_t bank[4] __attribute__((aligned(16)));
    uint8_t *pose = calloc(1, s->max_pose + 7);
    bool ok =
        pose && ki_n64_asset_read_at(h, 0, bank, sizeof bank) && disk_word(bank[0]) == 0x4b464931;
    if (ok) {
        bank[1] = disk_word(bank[1]);
    }
    for (unsigned i = first; ok && i < s->poses; ++i) {
        uint32_t entry[2];
        ok = read_words(file, entry, 2) && read_pose(h, bank[1], s, entry, pose, out, &at);
        ki_n64_audio_load_service();
    }
    free(pose);
    ki_n64_asset_close(h);
    return ok && at == s->embedded;
}

static int signed_delta(unsigned u) {
    return (int)(u >> 1) ^ -(int)(u & 1);
}

typedef struct {
    const uint8_t *next, *end;
} XGroup;

static bool restore_references(uint8_t *dest, const uint8_t *planes, unsigned frames,
                               XGroup groups[8]) {
    unsigned n = frames * BLOCKS;
    const uint8_t *high_x = planes + n * 2, *bank0 = high_x + n / 8, *bank1 = bank0 + n / 8;
    unsigned i = 0;
    for (unsigned f = 0; f < frames; ++f) {
        for (int y = 0; y < 240; y += 4) {
            for (int x = 0; x < 320; x += 32) {
                /* The three bit planes describe eight blocks per byte. */
                unsigned high = high_x[i >> 3];
                unsigned low_bank = bank0[i >> 3], high_bank = bank1[i >> 3];
                unsigned accumulator = 0, bits = 0;
                for (int shift = 7; shift >= 0; --shift, ++i) {
                    unsigned bank = ((low_bank >> shift) & 1) | (((high_bank >> shift) & 1) << 1);
                    unsigned dy = planes[n + i];
                    unsigned dx;
                    if (groups[0].next) {
                        unsigned group = 4 * (bank & 1) + (dy != 0) + (dy > 4) + (dy > 16);
                        XGroup *g = &groups[group];
                        if (g->next == g->end) {
                            return false;
                        }
                        dx = *g->next++;
                    } else {
                        dx = planes[i];
                    }
                    int sx = x + (7 - shift) * 4 + signed_delta(dx | ((high >> shift) & 1) << 8);
                    int sy = y + signed_delta(dy);
                    if (sx < 0) {
                        sx += 320;
                    } else if (sx >= 320) {
                        sx -= 320;
                    }
                    if (sy < 0) {
                        sy += 240;
                    } else if (sy >= 240) {
                        sy -= 240;
                    }
                    accumulator = (accumulator << 18) | (bank * 76800 + sy * 320 + sx);
                    /* Four 18-bit references emit nine bytes. */
                    bits += 2;
                    *dest++ = accumulator >> (bits + 8);
                    *dest++ = accumulator >> bits;
                    if (bits == 8) {
                        *dest++ = accumulator;
                        bits = 0;
                    }
                }
            }
            if (!(y & 31)) {
                ki_n64_audio_load_service();
            }
        }
    }
    return true;
}

/* Raw LZMA1 properties with a 1 MiB dictionary. Byte planes use a single
 * literal context. The two bytes of a key pixel use separate contexts. */
static bool configure(LoadDecoder *load, unsigned lc, unsigned lp, unsigned pb) {
    const uint8_t props[] = {(pb * 5 + lp) * 9 + lc, 0, 0, 16, 0};
    return LzmaDec_AllocateProbs(&load->decoder, props, sizeof props, &allocator) == SZ_OK;
}

static bool paged_maps(LoadDecoder *load, const uint8_t *src, unsigned bytes, uint8_t *dest,
                       unsigned frames, unsigned capacity, XGroup groups[8]) {
    enum { DENSE_BYTES = 6000, PAGE = 32768 };

    if (bytes < 4) {
        return false;
    }
    uint32_t packed;
    memcpy(&packed, src, sizeof packed);
    packed = disk_word(packed);
    src += 4;
    bytes -= 4;
    unsigned dense = 0;
    if (packed) {
        dense = frames * DENSE_BYTES;
        if (packed > bytes || !configure(load, 0, 0, 0) ||
            !expand(load, NULL, src, packed, dest, dense)) {
            return false;
        }
        src += packed;
        bytes -= packed;
    } else {
        /* Eight X streams partition the first plane. Every block consumes
         * one byte, so the per-group end checks also guarantee exact use. */
        if (bytes < 32) {
            return false;
        }
        unsigned at = 0;
        for (unsigned i = 0; i < 8; ++i) {
            uint32_t length;
            memcpy(&length, src, sizeof length);
            length = disk_word(length);
            if (length > frames * BLOCKS - at) {
                return false;
            }
            groups[i] = (XGroup){dest + at, dest + at + length};
            at += length;
            src += 4;
            bytes -= 4;
        }
        if (at != frames * BLOCKS) {
            return false;
        }
    }
    /* The compressed map lies in the future reference bank. Use the empty
     * space after it for Zstd scratch until references replace both. */
    unsigned left = frames * MAP_BYTES - dense;
    size_t context_bytes = ki_n64_zstd_context_bytes();
    if (context_bytes > capacity) {
        return false;
    }
    size_t offset = (capacity - context_bytes) & ~(size_t)7;
    if (dest + offset < src + bytes) {
        return false;
    }
    void *context = ki_n64_zstd_init(dest + offset, context_bytes);
    if (!context) {
        return false;
    }
    dest += dense;
    while (left) {
        if (bytes < 2) {
            return false;
        }
        unsigned size = (src[0] << 8) | src[1];
        src += 2;
        bytes -= 2;
        unsigned count = left < PAGE ? left : PAGE;
        if (!size || size > count || size > bytes) {
            return false;
        }
        if (size == count) {
            memcpy(dest, src, count);
        } else if (ki_n64_zstd_decode(context, dest, count, src, size) != count) {
            return false;
        }
        src += size;
        bytes -= size;
        dest += count;
        left -= count;
        ki_n64_audio_load_service();
    }
    return !bytes;
}

static bool stage(LoadDecoder *load, FILE *file, unsigned length, uint8_t *buffer, unsigned size,
                  const KiStagePreload *preload) {
    uint32_t h[10];
    if (fseek(file, 0, SEEK_SET) || !read_words(file, h, 10)) {
        return false;
    }
    StageArchive s = {h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8], h[9]};
    if (s.size != size || !s.maps || s.maps > 100 || s.prefix > size ||
        s.maps * MAP_BYTES > s.prefix || s.maps * REF_BYTES >= size - s.prefix ||
        s.embedded > s.map_bytes || s.map_bytes > size - s.prefix || s.poses > 10000 ||
        s.max_pose > 32768 ||
        (uint64_t)sizeof s + 8 * s.poses + s.map_bytes - s.embedded + s.key_bytes +
                s.motion_bytes !=
            length) {
        return false;
    }
    uint8_t *refs = buffer + s.prefix;
    if (!read_map_prefix(file, &s, refs, preload)) {
        return false;
    }
    for (unsigned at = s.embedded; at < s.map_bytes;) {
        unsigned count = s.map_bytes - at > CHUNK ? CHUNK : s.map_bytes - at;
        if (fread(refs + at, 1, count, file) != count) {
            return false;
        }
        at += count;
        ki_n64_audio_load_service();
    }
    XGroup groups[8] = {0};
    if (s.magic == KI_STAGE_PAGED) {
        if (!paged_maps(load, refs, s.map_bytes, buffer, s.maps, size, groups) ||
            !configure(load, 0, 1, 1)) {
            return false;
        }
    } else if (!expand(load, NULL, refs, s.map_bytes, buffer, s.maps * MAP_BYTES)) {
        return false;
    }
    if (!restore_references(refs, buffer, s.maps, groups)) {
        return false;
    }
    unsigned motion = s.prefix + s.maps * REF_BYTES;
    return expand(load, file, NULL, s.key_bytes, buffer, s.prefix) &&
           (s.magic != KI_STAGE_PAGED || configure(load, 3, 0, 2)) &&
           expand(load, file, NULL, s.motion_bytes, buffer + motion, size - motion);
}

bool ki_n64_cold_asset_load(FILE *file, unsigned length, void *buffer, unsigned capacity,
                            int *bytes, const KiStagePreload *preload) {
    uint32_t header[2];
    if (length < sizeof header || !read_words(file, header, 2) || !header[1] ||
        header[1] > capacity) {
        return false;
    }
    LoadDecoder *load = malloc(sizeof *load);
    if (!load) {
        return false;
    }
    LzmaDec_Construct(&load->decoder);
    /* Grouped KIS4 starts with Zstd. Allocate LZMA probabilities only at
     * the first stream that uses them. */
    bool ok = header[0] == KI_STAGE_PAGED || configure(load, 3, 0, 2);
    if (ok) {
        ok = header[0] == KI_STAGE_LZMA || header[0] == KI_STAGE_PAGED
                 ? stage(load, file, length, buffer, header[1], preload)
                 : header[0] == 0x4b494c31 &&
                       expand(load, file, NULL, length - sizeof header, buffer, header[1]);
    }
    LzmaDec_FreeProbs(&load->decoder, &allocator);
    free(load);
    if (ok) {
        *bytes = header[1];
    }
    return ok;
}
