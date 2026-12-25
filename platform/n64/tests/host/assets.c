/* Actual assets.c with host stdio and mocked libdragon filesystem operations.
 * The temporary rom:/ and sd:/ directories contain synthetic test bytes only. */
#include "platform/n64/src/io/assets.h"
#include <libdragon.h>
#include <limits.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static bool mounted, expect_assert;
static jmp_buf assert_return;
static char last_assert[256];
static unsigned checks, rom_opens, rom_reads, rom_closes;
static int forced_seek_status;
static FILE *rom_files[32];
#define REQUIRE(test)                                                                              \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(test)) {                                                                             \
            fprintf(stderr, "ASSET_FAILURE line=%d expression=%s\n", __LINE__, #test);             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

void mock_assert(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(last_assert, sizeof last_assert, format, args);
    va_end(args);
    if (expect_assert) {
        longjmp(assert_return, 1);
    }
    fprintf(stderr, "UNEXPECTED_ASSERT %s\n", last_assert);
    abort();
}

bool debug_init_sdfs(const char *mount, int partition) {
    REQUIRE(!strcmp(mount, "sd:/") && partition == -1);
    return mounted;
}

void debugf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

void *asset_load(const char *path, int *size) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        *size = -1;
        return NULL;
    }
    REQUIRE(!fseek(file, 0, SEEK_END));
    long n = ftell(file);
    REQUIRE(n >= 0 && n <= INT_MAX);
    rewind(file);
    void *bytes = malloc((size_t)n);
    REQUIRE(bytes != NULL);
    REQUIRE(fread(bytes, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    *size = (int)n;
    return bytes;
}

int dfs_open(const char *path) {
    ++rom_opens;
    while (*path == '/') {
        ++path;
    }
    char name[512];
    snprintf(name, sizeof name, "rom:/%s", path);
    for (unsigned i = 0; i < 32; ++i) {
        if (!rom_files[i]) {
            rom_files[i] = fopen(name, "rb");
            return rom_files[i] ? (int)i : -1;
        }
    }
    return -1;
}

int dfs_seek(unsigned handle, int offset, int origin) {
    REQUIRE(handle < 32 && rom_files[handle]);
    if (forced_seek_status) {
        return forced_seek_status;
    }
    return fseek(rom_files[handle], offset, origin);
}

int dfs_size(unsigned handle) {
    REQUIRE(handle < 32 && rom_files[handle]);
    long old = ftell(rom_files[handle]);
    REQUIRE(old >= 0 && !fseek(rom_files[handle], 0, SEEK_END));
    long size = ftell(rom_files[handle]);
    REQUIRE(size >= 0 && size <= INT_MAX && !fseek(rom_files[handle], old, SEEK_SET));
    return (int)size;
}

int dfs_read(void *out, int size, int count, unsigned handle) {
    ++rom_reads;
    REQUIRE(handle < 32 && rom_files[handle]);
    // Installed libdragon dragonfs.c returns bytes, including a partial final
    // element. Model that documented API rather than fread's element count.
    return (int)fread(out, 1, (size_t)size * count, rom_files[handle]);
}

int dfs_close(unsigned handle) {
    REQUIRE(handle < 32 && rom_files[handle]);
    ++rom_closes;
    int result = fclose(rom_files[handle]);
    rom_files[handle] = NULL;
    return result;
}

int main(int argc, char **argv) {
    REQUIRE(argc == 2);
    mounted = strcmp(argv[1], "rom") != 0;
    if (!strcmp(argv[1], "bad-marker")) {
        expect_assert = true;
        if (!setjmp(assert_return)) {
            ki_n64_assets_init();
            REQUIRE(false);
        }
        expect_assert = false;
        REQUIRE(!strcmp(last_assert, "Invalid SD asset-set marker"));
        REQUIRE(!strcmp(ki_n64_assets_source(), "rom"));
        printf("ASSET_COMPLETE passed=1 case=bad-marker checks=%u\n", checks);
        return 0;
    }
    ki_n64_assets_init();
    bool sd = !strcmp(argv[1], "sd");
    REQUIRE(!strcmp(ki_n64_assets_source(), sd ? "sd" : "rom"));
    FILE *expected_file = fopen("expected.bin", "rb");
    REQUIRE(expected_file != NULL);
    uint8_t expected[8329], output[8329];
    REQUIRE(fread(expected, 1, sizeof expected, expected_file) == sizeof expected);
    fclose(expected_file);
    int n = 0;
    uint8_t *loaded = ki_n64_asset_load("///bank.bin", &n);
    REQUIRE(loaded && n == (int)sizeof expected && !memcmp(loaded, expected, sizeof expected));
    free(loaded);
    FILE *stream = ki_n64_asset_fopen("/bank.bin");
    REQUIRE(stream != NULL);
    REQUIRE(fread(output, 1, sizeof output, stream) == sizeof output &&
            !memcmp(output, expected, sizeof output));
    REQUIRE(!fclose(stream));
    if (sd) {
        REQUIRE(ki_n64_asset_fopen("/only-rom.bin") == NULL);
    }
    int handle = ki_n64_asset_open("/bank.bin");
    REQUIRE(handle >= 0);
    REQUIRE(ki_n64_asset_size(handle) == (int)sizeof expected);
    REQUIRE(ki_n64_asset_read(output, 1, 17, handle) == 17 && !memcmp(output, expected, 17));
    REQUIRE(ki_n64_asset_size(handle) == (int)sizeof expected);
    REQUIRE(ki_n64_asset_seek(handle, 5, SEEK_CUR) == 0);
    REQUIRE(ki_n64_asset_read(output, 1, 9, handle) == 9 && !memcmp(output, expected + 22, 9));
    REQUIRE(ki_n64_asset_seek(handle, 0, SEEK_SET) == 0);
    int bytes = ki_n64_asset_read(output, 2, 3, handle);
    if (bytes != 6) {
        fprintf(stderr, "READ_CONTRACT got=%d expected=6 size=2 count=3 source=%s\n", bytes,
                ki_n64_assets_source());
    }
    REQUIRE(bytes == 6 && !memcmp(output, expected, 6));
    REQUIRE(ki_n64_asset_read_at(handle, 4096, output, 4096) &&
            !memcmp(output, expected + 4096, 4096));
    REQUIRE(ki_n64_asset_read_at(handle, 4094, output, 4) && !memcmp(output, expected + 4094, 4));
    REQUIRE(ki_n64_asset_seek(handle, -3, SEEK_END) == 0);
    REQUIRE(ki_n64_asset_read(output, 2, 4, handle) == 3 &&
            !memcmp(output, expected + sizeof expected - 3, 3));
    REQUIRE(ki_n64_asset_read(output, 1, 1, handle) == 0);
    REQUIRE(!ki_n64_asset_read_at(handle, sizeof expected - 2, output, 4));
    REQUIRE(!ki_n64_asset_read_at(handle, UINT32_MAX, output, 1));
    REQUIRE(!ki_n64_asset_read_at(handle, 0, output, (size_t)INT_MAX + 1));
    expect_assert = true;
    if (!setjmp(assert_return)) {
        ki_n64_asset_read(output, INT_MAX, 2, handle);
        REQUIRE(false);
    }
    expect_assert = false;
    REQUIRE(!strcmp(last_assert, "Invalid asset read extent"));
    if (!sd) {
        unsigned prior_reads = rom_reads;
        forced_seek_status = 1;
        REQUIRE(!ki_n64_asset_read_at(handle, 0, output, 1));
        forced_seek_status = -1;
        REQUIRE(!ki_n64_asset_read_at(handle, 0, output, 1));
        REQUIRE(rom_reads == prior_reads);
        forced_seek_status = 0;
    }
    ki_n64_asset_close(handle);
    expect_assert = true;
    if (!setjmp(assert_return)) {
        ki_n64_asset_read(output, 1, 1, handle);
        REQUIRE(false);
    }
    expect_assert = false;
    REQUIRE(!strcmp(last_assert, "Invalid asset handle"));
    int handles[16];
    for (unsigned i = 0; i < 16; ++i) {
        handles[i] = ki_n64_asset_open("/bank.bin");
        REQUIRE(handles[i] >= 0);
    }
    REQUIRE(ki_n64_asset_open("/bank.bin") == -1);
    for (unsigned i = 0; i < 16; ++i) {
        ki_n64_asset_close(handles[i]);
    }
    unsigned opens = rom_opens, reads = rom_reads;
    REQUIRE(ki_n64_asset_open("/only-rom.bin") == (sd ? -1 : 0));
    if (sd) {
        loaded = ki_n64_asset_load("/only-rom.bin", &n);
        REQUIRE(!loaded);
        REQUIRE(rom_opens == opens && rom_reads == reads);
    } else {
        ki_n64_asset_close(0);
    }
    for (unsigned i = 0; i < 32; ++i) {
        REQUIRE(rom_files[i] == NULL);
    }
    if (sd) {
        REQUIRE(rom_opens == 0 && rom_reads == 0 && rom_closes == 0);
    } else {
        REQUIRE(rom_opens == rom_closes);
    }
    printf("ASSET_COMPLETE passed=1 case=%s checks=%u rom_opens=%u rom_reads=%u rom_closes=%u\n",
           argv[1], checks, rom_opens, rom_reads, rom_closes);
}
