/* Reduce the two existing selection assets to Arcade portrait timing.
 * No game execution trace or decoded pixels enter the generated file. */
#include "runtime/movie.h"
#include "runtime/ai_clock/selection_glyph.h"
#include "runtime/ai_clock/sprite_run.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *read_asset(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END)) {
        return NULL;
    }
    long length = ftell(f);
    if (length <= 0 || length > 64000000 || fseek(f, 0, SEEK_SET)) {
        return NULL;
    }
    *size = length;
    uint8_t *p = malloc(*size);
    if (!p || fread(p, 1, *size, f) != *size || fclose(f)) {
        return NULL;
    }
    return p;
}

static uint32_t word(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The VS widget is fully inside the original display. Charge each
 * color span and both blended edges, including the initial sound. */
static unsigned overlay(KiSelectionFonts ui, unsigned pair) {
    unsigned frame = ki_portrait_logo(pair);
    if (!frame) {
        return 1713;
    }
    unsigned group = word(ui.bank + 0x4c) - 0x885a0000u;
    if (group > ui.size - 8 || frame >= (ui.size - group - 8) / 4) {
        return 0;
    }
    const uint8_t *g = ui.bank + group;
    unsigned size = word(g + 4), offset = word(g + 8 + 4 * frame);
    if (frame >= g[2] || size > ui.size - group || offset > size || size - offset < 8) {
        return 0;
    }
    unsigned cost = 160, rows = word(g + offset + 4) >> 16, end = offset + 8;
    for (unsigned y = 0; y < rows; y++) {
        if (end >= size || !g[end] || g[end] > size - end) {
            return 0;
        }
        unsigned pos = end + 1;
        end += g[end];
        cost += pos == end ? 17 : 19;
        while (pos < end) {
            if (end - pos < 3 || !g[pos + 2] || g[pos + 2] > end - pos - 3) {
                return 0;
            }
            unsigned n = g[pos + 2], flags = g[pos];
            pos += n + 3;
            cost += ki_sprite_run_cost(n, flags >> 1 & 3, flags >> 4 & 3, pos < end);
        }
    }
    return cost + 1834 + (frame == 41) + 4 * (frame <= 4) + 10652 * (frame == 2);
}

/* 29EF4 through the return from 224E0, including the centered name.
 * The right return costs two fewer cycles. */
static unsigned label(KiSelectionFonts ui, const uint8_t *name) {
    unsigned cost = 186;
    for (unsigned i = 0; i < 16; ++i) {
        if (!name[i]) {
            return i ? cost : 0;
        }
        if (name[i] < 'A' || name[i] > 'Z') {
            return 0;
        }
        unsigned glyph = ki_selection_bank_glyph(ui, 1, name[i] - 'A' + 10, 0, UINT32_MAX, NULL);
        if (!glyph) {
            return 0;
        }
        cost += glyph + 24 + (i ? 28 : 0);
    }
    return 0;
}

/* Video periods crossed on the stock first-bout path. The poll
 * precedes the overlay, which can cross another edge before the wait. */
static unsigned edges(unsigned work) {
    return (work + work / (2 * 0xcb735) * 291) / 1695456;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        return 2;
    }
    size_t size, bytes;
    uint8_t *movies = read_asset(argv[1], &bytes), *data = read_asset(argv[2], &size);
    if (!movies || !data || size < 18720 + 0xec || memcmp(data, "KISU", 4) ||
        word(data + 8) != size || word(data + 16) != 17184 || word(data + 20) != 18720) {
        return 1;
    }
    KiSelectionFonts ui = {data + 18720, size - 18720};
    static const unsigned actor[] = {0, 9, 6, 1, 4, 2, 3, 5, 7, 8, 10};
    unsigned draw[KI_PORTRAIT_FRAMES], cycles[11][KI_PORTRAIT_FRAMES] = {0};
    for (unsigned i = 0; i < KI_PORTRAIT_FRAMES; ++i) {
        draw[i] = overlay(ui, i);
        if (!draw[i]) {
            return 1;
        }
    }
    for (unsigned ch = 0; ch < 11; ++ch) {
        unsigned name = label(ui, data + 17184 + 364 + 16 * actor[ch]);
        unsigned mirror[KI_PORTRAIT_FRAMES];
        if (!name || !ki_movie_clip_work(cycles[ch], movies, bytes, ch, 0) ||
            !ki_movie_clip_work(mirror, movies, bytes, ch, 1)) {
            return 1;
        }
        for (unsigned i = 0; i < ki_movie_versus_frames(ch); ++i) {
            if (mirror[i] != cycles[ch][i] + 2) {
                return 1;
            }
            cycles[ch][i] += name;
        }
    }
    free(data);
    free(movies);
    puts("#pragma once\n#define KI_PORTRAIT_TIMING_AVAILABLE 1");
    puts("static const uint64_t ki_portrait_timing[66][3] = {");
    for (unsigned b = 0; b < 11; ++b) {
        for (unsigned a = 0; a <= b; ++a) {
            uint64_t longer = 0, fourth = 0, early = 0;
            for (unsigned i = 0; i < KI_PORTRAIT_FRAMES && cycles[a][i] && cycles[b][i]; ++i) {
                unsigned decode = (i ? 25362 : 589708) + cycles[a][i] + cycles[b][i];
                unsigned poll = edges(decode + 108), wait = edges(decode + 6 + draw[i]);
                if (poll < 1 || wait < poll || wait > 3 || wait > poll + 1) {
                    return 1;
                }
                longer |= (uint64_t)(wait >= 2) << i;
                fourth |= (uint64_t)(wait == 3) << i;
                early |= (uint64_t)(poll < wait) << i;
            }
            printf("    {UINT64_C(0x%" PRIx64 "), UINT64_C(0x%" PRIx64 "), UINT64_C(0x%" PRIx64
                   ")},\n", longer, fourth, early);
        }
    }
    puts("};");
    return ferror(stdout) ? 1 : 0;
}
