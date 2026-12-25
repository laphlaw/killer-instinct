/* Resolves game asset paths against the desktop asset directory. */
#include "ki_platform.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
static char root[PATH_MAX];
static FILE *files[8];

void ki_asset_root(const char *path) {
    assert(strlen(path) < sizeof(root));
    strcpy(root, path);
}

static FILE *try_asset(const char *path, char *full, size_t size) {
    if (!strncmp(path, "rom:", 4)) {
        path += 4;
    }
    while (*path == '/') {
        ++path;
    }
    if (snprintf(full, size, "%s/%s", root, path) >= (int)size) {
        abort();
    }
    return fopen(full, "rb");
}

int ki_asset_exists(const char *path) {
    char full[PATH_MAX];
    FILE *f = try_asset(path, full, sizeof(full));
    if (f) {
        fclose(f);
    }
    return f != NULL;
}

static FILE *open_asset(const char *path) {
    char full[PATH_MAX];
    FILE *f = try_asset(path, full, sizeof(full));
    if (!f) {
        fprintf(stderr, "Cannot load asset: %s\n", full);
        exit(1);
    }
    return f;
}

void *ki_asset_load(const char *path, int *size) {
    FILE *f = open_asset(path);
    assert(!fseek(f, 0, SEEK_END));
    long n = ftell(f);
    assert(n > 0 && n <= INT_MAX);
    rewind(f);
    void *data = malloc(n);
    assert(data);
    assert(fread(data, 1, n, f) == (size_t)n);
    fclose(f);
    if (size) {
        *size = (int)n;
    }
    return data;
}

int ki_asset_open(const char *path) {
    for (unsigned i = 0; i < 8; ++i) {
        if (!files[i]) {
            files[i] = open_asset(path);
            return i;
        }
    }
    return -1;
}

int ki_asset_seek(int h, int offset, int origin) {
    assert(h >= 0 && h < 8 && files[h]);
    return fseek(files[h], offset, origin);
}

int ki_asset_read(void *data, int size, int count, int h) {
    assert(h >= 0 && h < 8 && files[h]);
    return (int)fread(data, size, count, files[h]);
}
