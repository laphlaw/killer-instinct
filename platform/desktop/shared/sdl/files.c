#include "host.h"

#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

const char *ki_sdl_resources(void) {
    const char *env = getenv("KI_RESOURCES");
    if (env && *env) {
        return env;
    }
    static char path[PATH_MAX];
    char *base = SDL_GetBasePath();
    if (snprintf(path, sizeof path, "%s", base ? base : "./") >= (int)sizeof path) {
        abort();
    }
    SDL_free(base);
    return path;
}

const char *ki_sdl_assets(void) {
    const char *env = getenv("KI_ASSETS");
    if (env && *env) {
        return env;
    }
    static char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/assets", ki_sdl_resources()) >= (int)sizeof path) {
        abort();
    }
    return path;
}

typedef struct {
    const void *data;
    size_t size;
} Bytes;

static bool write_bytes(FILE *f, const void *context) {
    const Bytes *bytes = context;
    return fwrite(bytes->data, 1, bytes->size, f) == bytes->size;
}

bool ki_sdl_write(const char *path, const void *data, size_t n) {
    const Bytes bytes = {data, n};
    return ki_sdl_write_stream(path, write_bytes, &bytes);
}

bool ki_sdl_read(const char *path, void *data, size_t capacity, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    size_t n = fread(data, 1, capacity, f);
    bool ok = !ferror(f) && fgetc(f) == EOF;
    fclose(f);
    *size = n;
    return ok;
}

static uint32_t crc(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int b = 0; b < 8; ++b) {
            c = (c >> 1) ^ ((0u - (c & 1)) & 0xedb88320u);
        }
    }
    return ~c;
}

static void be32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static size_t chunk(uint8_t *out, const char *tag, const uint8_t *data, size_t n) {
    be32(out, n);
    memcpy(out + 4, tag, 4);
    if (n) {
        memcpy(out + 8, data, n);
    }
    be32(out + 8 + n, crc(out + 4, n + 4));
    return n + 12;
}

/* PNG with lossless stored DEFLATE blocks: no new runtime dependency, exact RGBA.
 * This is a diagnostic snapshot, never part of presentation or simulation. */
bool ki_sdl_png(const char *path, const uint8_t *rgba, unsigned w, unsigned h) {
    size_t row = (size_t)w * 4 + 1, n = row * h, blocks = (n + 65534) / 65535,
           zsize = n + blocks * 5 + 6;
    uint8_t *raw = malloc(n), *z = malloc(zsize), *png = malloc(zsize + 57);
    if (!raw || !z || !png) {
        free(raw);
        free(z);
        free(png);
        return false;
    }
    for (unsigned y = 0; y < h; ++y) {
        raw[y * row] = 0;
        memcpy(raw + y * row + 1, rgba + (size_t)y * w * 4, w * 4);
    }
    z[0] = 0x78;
    z[1] = 0x01;
    size_t at = 2, pos = 0;
    while (pos < n) {
        unsigned len = n - pos > 65535 ? 65535 : n - pos;
        z[at++] = (pos + len == n) ? 1 : 0;
        z[at++] = len;
        z[at++] = len >> 8;
        z[at++] = ~len;
        z[at++] = (~len) >> 8;
        memcpy(z + at, raw + pos, len);
        at += len;
        pos += len;
    }
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; ++i) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    be32(z + at, (b << 16) | a);
    at += 4;
    memcpy(png, "\x89PNG\r\n\x1a\n", 8);
    uint8_t ihdr[13] = {0};
    be32(ihdr, w);
    be32(ihdr + 4, h);
    ihdr[8] = 8;
    ihdr[9] = 6;
    size_t size = 8;
    size += chunk(png + size, "IHDR", ihdr, 13);
    size += chunk(png + size, "IDAT", z, at);
    size += chunk(png + size, "IEND", NULL, 0);
    bool ok = ki_sdl_write(path, png, size);
    free(raw);
    free(z);
    free(png);
    return ok;
}
