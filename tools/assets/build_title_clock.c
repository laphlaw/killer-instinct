/* Host-only generator for the first idle state and the title geometry.
 * Reads the same private RAM and disk used by the other clock assets.
 * Nothing from a debugger capture or a running game is used here. */
#include "runtime/ai_clock/selection_title.h"
#include <inttypes.h>
#include <stdio.h>

static int read_asset(const char *path, long offset, uint8_t *data, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return 0;
    }
    int ok = !fseek(f, offset, SEEK_SET) && fread(data, 1, size, f) == size;
    return !fclose(f) && ok;
}

static int read_shape(KiTitleShape *shape, const uint8_t *ram, unsigned offset) {
    const uint8_t *object = ram + offset;
    unsigned src = castle_word(object + 8) - 0x88000000u;
    unsigned face = castle_word(object + 12) - 0x88000000u;
    if (castle_word(object) != 9 || castle_word(object + 4) != 14 || src > KI_TITLE_RAM - 9 * 12 ||
        face > KI_TITLE_RAM - 14 * 44) {
        return 0;
    }
    for (unsigned i = 0; i < 9; i++) {
        for (unsigned k = 0; k < 3; k++) {
            int value = transition_word(ram + src + 12 * i + 4 * k);
            if (value < -320 || value > 320) {
                return 0;
            }
            shape->xyz[i][k] = (int16_t)value;
        }
    }
    for (unsigned i = 0; i < 14; i++) {
        for (unsigned k = 0; k < 4; k++) {
            unsigned value = castle_word(ram + face + 4 * k);
            if (value > (k == 3 ? 1u : 8u)) {
                return 0;
            }
            shape->faces[i][k] = (uint8_t)value;
        }
        face += shape->faces[i][3] ? 44 : 24;
    }
    return 1;
}

/* 20F68 resets the page. 217CC rotates the motion vector after the
 * nine vertices, then 210E8 advances the page and assigns the next
 * angles. Only geometry is needed to classify interrupted spans. */
static int retry_poses(int16_t poses[55][6], const uint8_t *ram) {
    if (castle_word(ram + 0x3b764) != 55 || castle_word(ram + 0x3b48c) != 0x8803b4ac ||
        castle_word(ram + 0x3b518) || castle_word(ram + 0x3b51c) ||
        castle_word(ram + 0x3b520) != 900) {
        return 0;
    }
    for (unsigned i = 0; i < 54; ++i) {
        int r[6];
        const uint8_t *row = ram + 0x3b768 + 8 * i;
        int speed = (int16_t)(row[0] | row[1] << 8);
        for (unsigned j = 0; j < 3; ++j) {
            transition_angles(poses[i][3 + j], 1, r + 2 * j);
        }
        int z = (900 * r[2]) >> 16;
        int delta[] = {(-z * r[1]) >> 16, (-900 * r[3]) >> 16, (z * r[0]) >> 16};
        for (unsigned j = 0; j < 3; ++j) {
            int pos = poses[i][j] + ((delta[j] * speed) >> 10);
            unsigned angle = row[2 + j * 2] | row[3 + j * 2] << 8;
            if (pos < INT16_MIN || pos > INT16_MAX || angle >= 360) {
                return 0;
            }
            poses[i + 1][j] = (int16_t)pos;
            poses[i + 1][j + 3] = (int16_t)angle;
        }
    }
    return 1;
}

static void print_poses(int16_t poses[55][6]) {
    puts("static const int16_t ki_retry_poses[55][6] = {");
    for (unsigned i = 0; i < 55; i++) {
        const int16_t *p = poses[i];
        printf("{%d,%d,%d,%d,%d,%d},\n", p[0], p[1], p[2], p[3], p[4], p[5]);
    }
    puts("};");
}

static void print_shape(const char *name, KiTitleShape shape, int retry) {
    printf("static const KiTitleShape %s = {.xyz = {\n", name);
    for (unsigned i = 0; i < 9; i++) {
        const int16_t *v = shape.xyz[i];
        printf("{%d,%d,%d},\n", v[0], v[1], v[2]);
    }
    puts("}, .faces = {");
    for (unsigned i = 0; i < 14; i++) {
        const uint8_t *v = shape.faces[i];
        printf("{%u,%u,%u,%u},\n", v[0], v[1], v[2], v[3]);
    }
    puts(retry ? "}, .poses = ki_retry_poses};" : "}};");
}

int main(int argc, char **argv) {
    static uint8_t ram[KI_TITLE_RAM], clip[50 * 512], intro[0x2ad * 512];
    if (argc != 3 || !read_asset(argv[1], 0, ram, sizeof ram) ||
        !read_asset(argv[2], 0x3d38bL * 512, intro, sizeof intro) ||
        !read_asset(argv[2], (KI_TITLE_LAST_SECTOR - 49) * 512L, clip, sizeof clip)) {
        fprintf(stderr, "Expected selection RAM and matching raw disk\n");
        return 1;
    }
    /* Match the quantization and scan tables used by build_selection_movies.py. */
    uint8_t bank[KI_MOVIE_DIRECTORY_BYTES] = {'K', 'I', 'M', 'V'};
    memcpy(bank + 164, ram + 0x41470, 128);
    memcpy(bank + 292, ram + 0x338c0, 64);
    KiTitleClock t, freeplay;
    KiTitleShape shape = {0}, retry = {0};
    int16_t poses[55][6] = {{0, -125, 170, 0, 270, 0}};
    if (!read_shape(&shape, ram, 0x3b6c4) || !read_shape(&retry, ram, 0x3b484) ||
        !retry_poses(poses, ram) ||
        !ki_title_free_prepare(&freeplay, ram, sizeof ram, clip, sizeof clip, intro, sizeof intro,
                               bank, sizeof bank, NULL) ||
        !ki_title_prepare(&t, ram, sizeof ram, clip, sizeof clip, bank, sizeof bank, NULL)) {
        fprintf(stderr, "Invalid title geometry or idle state\n");
        return 1;
    }
    puts("/* Private pre-input title state. Generated by build_title_clock.c. */");
    puts("#pragma once");
    printf("static const KiCastleSelection ki_title_idle_state = {%" PRIu64 ",%" PRIu64
           ",%u,%u};\n",
           t.state.now, t.state.timer, t.state.tick, t.state.cylinder);
    printf("static const KiCastleSelection ki_title_free_state = {%" PRIu64 ",%" PRIu64
           ",%u,%u};\n",
           freeplay.state.now, freeplay.state.timer, freeplay.state.tick, freeplay.state.cylinder);
    print_shape("ki_title_shape", shape, 0);
    print_poses(poses);
    print_shape("ki_retry_shape", retry, 1);
    return fflush(stdout) || ferror(stdout);
}
