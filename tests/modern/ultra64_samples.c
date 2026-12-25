/* Independent decoded identities for original Ultra64 scene83/asset81. */
#include "runtime/movie.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned u32(const unsigned char *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    unsigned char *bank = malloc(size);
    assert(bank && fread(bank, 1, size, f) == (size_t)size);
    fclose(f);
    const unsigned char *entry = NULL;
    for (unsigned i = 0; i < u32(bank + 12); ++i) {
        if (u32(bank + 224 + i * 16) == 81) {
            entry = bank + 224 + i * 16;
        }
    }
    assert(entry);
    KiMovie movie;
    assert(ki_movie_init(&movie, bank + u32(entry + 4), u32(entry + 8), bank + 32, bank + 160));
    assert(movie.frames == 92);
    static unsigned short pixels[320 * 240];
    f = fopen(argv[2], "wb");
    assert(f);
    for (unsigned frame = 0; frame < 92; ++frame) {
        assert(ki_movie_frame(&movie, pixels, 0, 0) == 1);
        for (unsigned y = 0; y < 24; ++y) {
            for (unsigned x = 0; x < 32; ++x) {
                unsigned value = pixels[(12 + y * 7) * 320 + 12 + x * 9];
                unsigned r = value & 31, g = (value >> 5) & 31, b = (value >> 10) & 31;
                unsigned rgb =
                    ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
                assert(fwrite(&rgb, 4, 1, f) == 1);
            }
        }
    }
    fclose(f);
    free(bank);
}
