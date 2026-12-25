#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#define printf debugf
#endif
void old_draw(uint16_t *, const int32_t *, const uint8_t *, const uint16_t *, int, int, int, int);
void new_draw(uint16_t *, const int32_t *, const uint8_t *, const uint16_t *, int, int, int, int);

static uint32_t word(FILE *f) {
    uint8_t p[4];
    assert(fread(p, 1, 4, f) == 4);
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
#ifdef N64
int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    const char *path = "rom:/cases.bin";
#else
int main(int argc, char **argv) {
    assert(argc == 2);
    const char *path = argv[1];
#endif
    FILE *f = fopen(path, "rb");
    assert(f);
    unsigned count = word(f);
    uint16_t *a = malloc(153856), *b = malloc(153856);
    assert(a && b);
    unsigned hash = 2166136261u;
    for (unsigned k = 0; k < count; k++) {
        unsigned bytes = word(f);
        int32_t v[6];
        for (int j = 0; j < 6; j++) {
            v[j] = (int32_t)word(f);
        }
        int l = word(f), r = word(f), bottom = word(f);
        uint16_t pal[128];
        for (int j = 0; j < 128; j++) {
            unsigned lo = fgetc(f), hi = fgetc(f);
            pal[j] = lo | (hi << 8);
        }
        uint8_t *raw = malloc(bytes);
        assert(raw && fread(raw, 1, bytes, f) == bytes);
        for (int mode = 0; mode < 3; mode++) {
            for (unsigned j = 0; j < 76928; j++) {
                a[j] = b[j] = (uint16_t)(j * 73 + k * 997);
            }
            old_draw(a + 64, v, raw, pal, l, r, bottom, mode);
            new_draw(b + 64, v, raw, pal, l, r, bottom, mode);
            if (memcmp(a, b, 153856)) {
                fprintf(stderr, "Mismatch case=%u mode=%d scale=%d/%d facing=%d\n", k, mode,
                        (int)v[2], (int)v[3], (int)v[4]);
                abort();
            }
            for (int j = 0; j < 64; j++) {
                assert(a[j] == (uint16_t)(j * 73 + k * 997));
                unsigned z = 76864 + j;
                assert(a[z] == (uint16_t)(z * 73 + k * 997));
            }
            for (unsigned j = 64; j < 76864; j++) {
                hash = (hash ^ (a[j] >> 8)) * 16777619u;
                hash = (hash ^ (a[j] & 255)) * 16777619u;
            }
        }
        free(raw);
    }
    assert(fgetc(f) == EOF);
    fclose(f);
    free(a);
    free(b);
#ifdef N64
    assert(count == 1078 && hash == 0x232eb123u);
#endif
    printf("ADDITIVE_CLIP_PASS cases=%u buffers=%u hash=%08x guards=1\n", count, count * 3, hash);
#ifdef N64
    for (;;) {
    }
#else
    return 0;
#endif
}
