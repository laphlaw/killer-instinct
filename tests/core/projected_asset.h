/* Independent minimal fixture reader for the original Sky Platform seed. No renderer
 * dependency in the pure-core replay executable; full bundle hash is pinned by QA. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t ki_test_le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void ki_test_sky_platform_seed(const char *path, float world[KI_SKY_PLATFORM_POINTS][3],
                                      int32_t projected[KI_SKY_PLATFORM_POINTS][3]) {
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = 1966592;
    uint8_t *data = malloc(n);
    assert(data);
    assert(fread(data, 1, n, f) == n && fgetc(f) == EOF);
    fclose(f);
    assert(ki_test_le32(data) == 0x88610010);
    unsigned count = ki_test_le32(data + 16 + 7 * 4) - 0x88610000;
    assert(count + 4 <= n && ki_test_le32(data + count) == KI_SKY_PLATFORM_POINTS);
    unsigned w = ki_test_le32(data + 16 + 8 * 4) - 0x88610000,
             p = ki_test_le32(data + 16 + 11 * 4) - 0x88610000;
    assert(w + KI_SKY_PLATFORM_POINTS * 12 <= n && p + KI_SKY_PLATFORM_POINTS * 12 <= n);
    for (unsigned i = 0; i < KI_SKY_PLATFORM_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t a = ki_test_le32(data + w + i * 12 + j * 4),
                     b = ki_test_le32(data + p + i * 12 + j * 4);
            memcpy(&world[i][j], &a, 4);
            memcpy(&projected[i][j], &b, 4);
        }
    }
    free(data);
}

/* Independent immutable Desert Rooftop constructor fixture; no platform renderer. */
static void ki_test_desert_rooftop_seed(const char *path, KiProjectedScene8 *s) {
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = 748544;
    uint8_t *data = malloc(n);
    assert(data);
    assert(fread(data, 1, n, f) == n && fgetc(f) == EOF);
    fclose(f);
    memset(s, 0, sizeof *s);
    assert(ki_test_le32(data) == 0x88610010);
    unsigned w = ki_test_le32(data + 16 + 8 * 4) - 0x88610000,
             p = ki_test_le32(data + 16 + 11 * 4) - 0x88610000;
    assert(w + KI_DESERT_ROOFTOP_POINTS * 12 <= n && p + KI_DESERT_ROOFTOP_POINTS * 12 <= n);
    for (unsigned i = 0; i < KI_DESERT_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t a = ki_test_le32(data + w + i * 12 + j * 4),
                     b = ki_test_le32(data + p + i * 12 + j * 4);
            memcpy(&s->world[i][j], &a, 4);
            memcpy(&s->projected[i][j], &b, 4);
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        unsigned descriptor = ki_test_le32(data + 0x11c + i * 4) - 0x88610000;
        assert(descriptor + 72 <= n);
        for (unsigned j = 0; j < 18; ++j) {
            s->objects.object[i].value[j] = (int32_t)ki_test_le32(data + descriptor + j * 4);
        }
    }
    ki_projected_scene8_objects_reset(s);
    ki_projected_screen8_init(&s->screen);
    for (unsigned i = 0; i < 8; ++i) {
        s->order[i] = i;
    }
    s->initialized = 1;
    assert(ki_projected_scene8_valid(s, 0));
    free(data);
}

/* Independent Chicago Rooftop immutable scene reader for pure-core/app comparisons. */
static void ki_test_chicago_rooftop_seed(const char *path, KiProjectedScene7 *s) {
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = 921088;
    uint8_t *data = malloc(n);
    assert(data);
    assert(fread(data, 1, n, f) == n && fgetc(f) == EOF);
    fclose(f);
    memset(s, 0, sizeof *s);
    assert(ki_test_le32(data) == 0x88610010 && ki_test_le32(data + 16 + 14 * 4) == 0);
    unsigned w = ki_test_le32(data + 16 + 8 * 4) - 0x88610000,
             p = ki_test_le32(data + 16 + 11 * 4) - 0x88610000;
    assert(w + KI_CHICAGO_ROOFTOP_POINTS * 12 <= n && p + KI_CHICAGO_ROOFTOP_POINTS * 12 <= n);
    for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t a = ki_test_le32(data + w + i * 12 + j * 4),
                     b = ki_test_le32(data + p + i * 12 + j * 4);
            memcpy(&s->world[i][j], &a, 4);
            memcpy(&s->projected[i][j], &b, 4);
        }
    }
    ki_projected_screen7_init(&s->screen);
    unsigned table = ki_test_le32(data + 16 + 16 * 4) - 0x88610000;
    assert(table + 36 <= n && ki_test_le32(data + table) == 8);
    for (unsigned i = 0; i < 8; ++i) {
        unsigned descriptor = ki_test_le32(data + table + 4 + i * 4) - 0x88610000;
        assert(descriptor + 40 <= n && ki_test_le32(data + descriptor) == (uint32_t)s->screen.x[i]);
        for (unsigned j = 24; j <= 36; j += 4) {
            assert(ki_test_le32(data + descriptor + j) == 0);
        }
    }
    s->initialized = 1;
    assert(ki_projected_scene7_valid(s, 0));
    free(data);
}

/* Independent mode1 immutable source reader; no platform parser/render binding. */
static void ki_test_castle_rooftop_seed(const char *path, KiProjectedScene6 *s) {
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = 523264;
    uint8_t *data = malloc(n);
    assert(data);
    assert(fread(data, 1, n, f) == n && fgetc(f) == EOF);
    fclose(f);
    memset(s, 0, sizeof *s);
    assert(ki_test_le32(data) == 0x88610010 && ki_test_le32(data + 16 + 14 * 4) == 1);
    unsigned w = ki_test_le32(data + 16 + 8 * 4) - 0x88610000,
             p = ki_test_le32(data + 16 + 11 * 4) - 0x88610000;
    assert(w + KI_CASTLE_ROOFTOP_POINTS * 12 <= n && p + KI_CASTLE_ROOFTOP_POINTS * 12 <= n);
    for (unsigned i = 0; i < KI_CASTLE_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            uint32_t a = ki_test_le32(data + w + i * 12 + j * 4),
                     b = ki_test_le32(data + p + i * 12 + j * 4);
            memcpy(&s->world[i][j], &a, 4);
            memcpy(&s->projected[i][j], &b, 4);
        }
    }
    unsigned table = ki_test_le32(data + 0x58) - 0x88610000;
    assert(ki_test_le32(data + table) == 8);
    for (unsigned i = 0; i < 8; ++i) {
        unsigned descriptor = ki_test_le32(data + table + 4 + i * 4) - 0x88610000;
        assert(descriptor + 48 <= n);
        for (unsigned j = 0; j < 12; ++j) {
            s->objects.object[i].value[j] = (int32_t)ki_test_le32(data + descriptor + j * 4);
        }
    }
    ki_projected_world6_reset(&s->objects, KI_CASTLE_ROOFTOP_STATIC_POINTS, 917504);
    ki_projected_screen6_init(&s->screen);
    for (unsigned i = 0; i < 9; ++i) {
        s->order[i] = i;
    }
    s->initialized = 1;
    assert(ki_projected_scene6_valid(s, 0));
    free(data);
}
