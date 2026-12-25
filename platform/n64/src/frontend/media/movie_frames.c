#include "movie_frames.h"
#include "platform/n64/n64_error.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/audio/audio.h"
#include <libdragon.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

enum {
    DIRECTORY_BYTES = 6288,
    FRAME_DIRECTORY = 120,
    FRAME_BYTES = 160 * 240 * 2,
    SCRATCH_BYTES = KI_N64_MOVIE_HALF_SCRATCH_BYTES
};

struct KiN64MovieFrames {
    FILE *file;
    uint8_t *directory, *pixels[2];
    unsigned frame[2], bytes, height, version;
    uint8_t *next[2];
    unsigned next_frame[2];
    bool verify, borrowed_pixels;
};

#define TILE_DELTA 0x80000000u

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* Cache/output words retain all16 BGR bits. Both sides have320-byte source
 * rows and640-byte output rows. Avoid a per-pixel side branch/address multiply.
 * may_alias permits word stores into the public uint16 output canvas. */
typedef uint32_t MovieWord __attribute__((__may_alias__));

static void copy_half(uint16_t *out, const uint16_t *pixels, unsigned side) {
    if (!side) {
        for (unsigned y = 0; y < 240; ++y) {
            memcpy(out + y * 320, pixels + y * 160, 320);
        }
    } else if (!((uintptr_t)out & 3)) {
        for (unsigned y = 0; y < 240; ++y) {
            const MovieWord *src = (const MovieWord *)(pixels + y * 160) + 80;
            MovieWord *dst = (MovieWord *)(out + y * 320 + 160);
            for (unsigned group = 0; group < 20; ++group) {
                uint32_t a = src[-1], b = src[-2], c = src[-3], d = src[-4];
                src -= 4;
                dst[0] = (a << 16) | (a >> 16);
                dst[1] = (b << 16) | (b >> 16);
                dst[2] = (c << 16) | (c >> 16);
                dst[3] = (d << 16) | (d >> 16);
                dst += 4;
            }
        }
    } else {
        /* The public output contract requires only uint16 alignment. */
        for (unsigned y = 0; y < 240; ++y) {
            for (unsigned x = 0; x < 160; ++x) {
                out[y * 320 + 160 + x] = pixels[y * 160 + 159 - x];
            }
        }
    }
}

KiN64MovieFrames *ki_n64_movie_frames_open(void) {
    return ki_n64_movie_frames_open_buffer(NULL, 0);
}

KiN64MovieFrames *ki_n64_movie_frames_open_buffer(void *scratch, unsigned capacity) {
    return ki_n64_movie_frames_open_named("/selection-frames.bin", scratch, capacity);
}

KiN64MovieFrames *ki_n64_movie_frames_open_named(const char *path, void *scratch,
                                                 unsigned capacity) {
    /* Reject the contract before opening files or allocating state. */
    assertf(scratch ? (!((uintptr_t)scratch & 15) && capacity >= KI_N64_MOVIE_SCRATCH_BYTES)
                    : !capacity,
            "Movie borrowed scratch invalid");
    KiN64MovieFrames *m = calloc(1, sizeof *m);
    assertf(m, "Movie cache state allocation failed");
    m->verify = true;
    m->file = ki_n64_asset_fopen(path);
    assertf(m->file, "Original-frame cache missing");
    if (setvbuf(m->file, NULL, _IONBF, 0)) {
        ki_n64_fatal("Movie cache stream setup failed");
    }
    if (fseek(m->file, 0, SEEK_END)) {
        ki_n64_fatal("Movie cache size seek failed");
    }
    long bytes = ftell(m->file);
    assertf(bytes >= DIRECTORY_BYTES && bytes <= INT32_MAX, "Movie cache length invalid");
    m->bytes = bytes;
    rewind(m->file);
    m->directory = malloc(DIRECTORY_BYTES);
    assertf(m->directory, "Movie directory allocation failed");
    if (!(fread(m->directory, 1, DIRECTORY_BYTES, m->file) == DIRECTORY_BYTES)) {
        ki_n64_fatal("Movie directory read failed");
    }
    const uint8_t *p = m->directory;
    m->version = be32(p + 4);
    m->height = be32(p + 24);
    bool supported = m->version == 1 || m->version == 2 || m->version == 3;
    assertf(!memcmp(p, "KIVF", 4) && supported && be32(p + 8) == m->bytes && be32(p + 12) == 11 &&
                be32(p + 16) == 514 && be32(p + 20) == 160 &&
                (m->height == 240 || (m->version == 2 && m->height == 120)) && be32(p + 28) == 32,
            "Movie cache header invalid");
    unsigned first = 0;
    for (unsigned ch = 0; ch < 11; ++ch) {
        unsigned frames = ch == 7 ? 45 : ch == 10 ? 46 : 47;
        assertf(be32(p + 32 + ch * 8) == first && be32(p + 36 + ch * 8) == frames,
                "Movie cache character directory invalid");
        for (unsigned frame = 0; frame < frames; ++frame) {
            const uint8_t *entry = p + FRAME_DIRECTORY + (first + frame) * 12;
            unsigned off = be32(entry), n = be32(entry + 4);
            if (m->version == 3 && (n & TILE_DELTA)) {
                assertf(frame % 12, "Movie tile delta lacks a keyframe");
                n &= ~TILE_DELTA;
            }
            if (m->version == 2 && !off && (frame & 1) && frame + 1 < frames) {
                assertf(!off && !n && !be32(entry + 8), "Movie interpolation entry invalid");
            } else {
                assertf(off >= DIRECTORY_BYTES && !(off & 15) && off <= m->bytes && n >= 14 &&
                            n <= m->bytes - off,
                        "Movie cache frame extent invalid");
            }
        }
        first += frames;
    }
    m->borrowed_pixels = scratch != NULL;
    for (unsigned side = 0; side < 2; ++side) {
        m->pixels[side] =
            scratch ? (uint8_t *)scratch + side * SCRATCH_BYTES : memalign(16, SCRATCH_BYTES);
        assertf(m->pixels[side], "Movie scratch allocation failed");
        m->frame[side] = UINT32_MAX;
    }
    debugf("UI_CACHE bytes=%u scratch=%u directory=%u source=%s borrowed=%u\n", m->bytes,
           2 * SCRATCH_BYTES, DIRECTORY_BYTES, ki_n64_assets_source(), m->borrowed_pixels);
    return m;
}

void ki_n64_movie_frames_close(KiN64MovieFrames *m) {
    if (!m) {
        return;
    }
    fclose(m->file);
    free(m->directory);
    if (!m->borrowed_pixels) {
        free(m->pixels[0]);
        free(m->pixels[1]);
    }
    free(m);
}

void ki_n64_movie_frames_set_verify(KiN64MovieFrames *m, bool enabled) {
    assertf(m, "Movie cache not open");
    if (enabled && !m->verify) {
        m->frame[0] = m->frame[1] = m->next_frame[0] = m->next_frame[1] = UINT32_MAX;
    }
    m->verify = enabled;
    debugf("UI_CACHE_VERIFY enabled=%u\n", enabled);
}

void ki_n64_movie_frames_set_interpolation_buffer(KiN64MovieFrames *m, unsigned side, void *buffer,
                                                  unsigned capacity) {
    assertf(m && m->borrowed_pixels && side < 2 && buffer && !((uintptr_t)buffer & 15) &&
                capacity >= SCRATCH_BYTES,
            "Movie interpolation scratch invalid");
    m->next[side] = buffer;
    m->next_frame[side] = UINT32_MAX;
}

static bool is_delta(const KiN64MovieFrames *m, unsigned frame) {
    return m->version == 3 && (be32(m->directory + FRAME_DIRECTORY + frame * 12 + 4) & TILE_DELTA);
}

static void apply_tiles(uint8_t *pixels, const uint8_t *payload, unsigned bytes) {
    enum { TILE_COUNT = 600, HEADER_BYTES = 76 };

    assertf(bytes >= HEADER_BYTES && payload[0] <= 1, "Invalid movie tile header");
    const uint8_t *source = payload + HEADER_BYTES;
    const uint8_t *end = payload + bytes;
    for (unsigned tile = 0; tile < TILE_COUNT; ++tile) {
        if (!(payload[1 + tile / 8] & (1u << (tile % 8)))) {
            continue;
        }
        assertf(end - source >= 128, "Truncated movie tile data");
        uint8_t *destination = pixels + (tile / 20) * 2560 + (tile % 20) * 16;
        for (unsigned row = 0; row < 8; ++row) {
            if (payload[0]) {
                for (unsigned x = 0; x < 16; ++x) {
                    destination[x] ^= source[x];
                }
            } else {
                memcpy(destination, source, 16);
            }
            destination += 320;
            source += 16;
        }
    }
    assertf(source == end, "Extra movie tile data");
}

static void decode_half(KiN64MovieFrames *m, unsigned side, unsigned ch, unsigned frame,
                        uint8_t *pixels) {
    const uint8_t *entry = m->directory + FRAME_DIRECTORY + frame * 12;
    unsigned offset = be32(entry);
    bool delta = is_delta(m, frame);
    int bytes = be32(entry + 4) & ~TILE_DELTA, capacity = SCRATCH_BYTES;
    uint8_t *buffer = delta ? m->next[0] : pixels;
    assertf(buffer, "Movie tile scratch missing");
    uint64_t seek_start = get_ticks();
    unsigned seek_us = 0;
    uint64_t start = get_ticks();
    unsigned raw_bytes = m->height * 160 * 2;
    {
        if (fseek(m->file, offset, SEEK_SET)) {
            ki_n64_fatal("Movie frame seek failed");
        }
        seek_us = TIMER_MICROS(get_ticks() - seek_start);
        if (!asset_loadf_into(m->file, &bytes, buffer, &capacity)) {
            ki_n64_fatal("Movie frame decompression failed");
        }
    }
    if (delta) {
        apply_tiles(pixels, buffer, bytes);
    } else {
        assertf(bytes == (int)raw_bytes, "Movie frame size invalid");
    }
    unsigned read_decode_us = TIMER_MICROS(get_ticks() - start), verify_us = 0;
    uint32_t hash = 0;
    if (m->verify) {
        uint64_t verify_start = get_ticks();
        hash = 2166136261u;
        for (unsigned i = 0; i < raw_bytes; ++i) {
            hash = (hash ^ pixels[i]) * 16777619u;
        }
        verify_us = TIMER_MICROS(get_ticks() - verify_start);
        assertf(hash == be32(entry + 8), "Original movie frame cache mismatch");
    }
    debugf("UI_CACHE_FRAME side=%u character=%u frame=%u bytes=%u us=%u hash=%08lx seek_us=%u "
           "read_decode_us=%u verify_us=%u verified=%u\n",
           side, ch, (unsigned)(frame - be32(m->directory + 32 + ch * 8)),
           (unsigned)(be32(entry + 4) & ~TILE_DELTA), (unsigned)TIMER_MICROS(get_ticks() - start),
           (unsigned long)hash, seek_us, read_decode_us, verify_us, m->verify);
    ki_n64_audio_pump();
}

static void compose_half(uint16_t *out, const uint16_t *first, const uint16_t *next, unsigned side,
                         unsigned height) {
    for (unsigned y = 0; y < height; ++y) {
        uint16_t *row = out + (height == 120 ? 2 * y : y) * 320 + 160 * side;
        if (next) {
            if (!((uintptr_t)row & 3)) {
                MovieWord *dst = (MovieWord *)row;
                const MovieWord *a = (const MovieWord *)(first + y * 160);
                const MovieWord *b = (const MovieWord *)(next + y * 160);
                for (unsigned x = 0; x < 80; ++x) {
                    unsigned i = side ? 79 - x : x;
                    uint32_t left = a[i], right = b[i];
                    uint32_t average = (left & right) + (((left ^ right) & 0x7bde7bdeu) >> 1);
                    dst[x] = side ? (average << 16) | (average >> 16) : average;
                }
            } else {
                for (unsigned x = 0; x < 160; ++x) {
                    unsigned i = y * 160 + (side ? 159 - x : x);
                    unsigned a = first[i], b = next[i];
                    row[x] = (a & b) + (((a ^ b) & 0x7bde) >> 1);
                }
            }
        } else if (side) {
            for (unsigned x = 0; x < 160; ++x) {
                row[x] = first[y * 160 + 159 - x];
            }
        } else {
            memcpy(row, first + y * 160, 320);
        }
        if (height == 120) {
            memcpy(row + 320, row, 320);
        }
    }
}

static void draw_side(KiN64MovieFrames *m, unsigned ch, unsigned side, unsigned tick,
                      uint16_t *out) {
    assertf(m, "Movie cache not open");
    assertf(ch < 11, "Movie cache character invalid");
    const uint8_t *character = m->directory + 32 + ch * 8;
    unsigned frame = tick / 2, count = be32(character + 4), first = be32(character);
    if (frame >= count) {
        frame = count - 1;
    }
    bool interpolate = !be32(m->directory + FRAME_DIRECTORY + (first + frame) * 12);
    unsigned base = first + frame - interpolate;
    if (m->frame[side] != base) {
        if (m->version == 3) {
            unsigned start = base;
            while (is_delta(m, start)) {
                --start;
            }
            if (m->frame[side] >= start && m->frame[side] < base) {
                start = m->frame[side] + 1;
            }
            for (unsigned index = start; index <= base; ++index) {
                decode_half(m, side, ch, index, m->pixels[side]);
            }
        } else if (m->next[side] && m->next_frame[side] == base) {
            uint8_t *previous = m->pixels[side];
            m->pixels[side] = m->next[side];
            m->next[side] = previous;
            m->next_frame[side] = m->frame[side];
        } else {
            decode_half(m, side, ch, base, m->pixels[side]);
        }
        m->frame[side] = base;
    }
    const uint16_t *pixels = (const uint16_t *)m->pixels[side];
    if (interpolate) {
        assertf(m->next[side], "Movie interpolation buffer missing");
        if (m->next_frame[side] != base + 2) {
            decode_half(m, side, ch, base + 2, m->next[side]);
            m->next_frame[side] = base + 2;
        }
        compose_half(out, pixels, (const uint16_t *)m->next[side], side, m->height);
    } else if (m->height == 240) {
        copy_half(out, pixels, side);
    } else {
        compose_half(out, pixels, NULL, side, m->height);
    }
}

void ki_n64_movie_frames_draw(KiN64MovieFrames *m, const unsigned characters[2], unsigned tick,
                              uint16_t *out) {
    for (unsigned side = 0; side < 2; ++side) {
        draw_side(m, characters[side], side, tick, out);
    }
}

void ki_n64_movie_frames_draw_portrait(KiN64MovieFrames *m, unsigned character, unsigned tick,
                                       uint16_t *out) {
    /* Compose into the left half first. Interpolated rows may write two
     * scanlines at once, so center the completed portrait afterwards. */
    draw_side(m, character, 0, tick, out);
    for (unsigned y = 0; y < 240; ++y) {
        uint16_t *row = out + y * 320;
        memmove(row + 80, row, 160 * sizeof *row);
        memset(row, 0, 80 * sizeof *row);
        memset(row + 240, 0, 80 * sizeof *row);
    }
}
