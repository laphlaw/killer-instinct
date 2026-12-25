#include "platform/desktop/shared/sdl/host.h"

#include <io.h>
#include <limits.h>
#include <windows.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

const char *ki_sdl_data_path(const char *name) {
    static char paths[4][PATH_MAX];
    static unsigned next;
    char *path = paths[next++ % 4];
    char *base = SDL_GetPrefPath("KI Port", "Killer Instinct");
    if (!base) {
        abort();
    }
    int n = snprintf(path, PATH_MAX, "%s%s", base, name);
    SDL_free(base);
    if (n < 0 || n >= PATH_MAX) {
        abort();
    }
    return path;
}

bool ki_sdl_write_stream(const char *path, bool (*write_data)(FILE *, const void *),
                         const void *data) {
    char temp[PATH_MAX];
    char absolute[PATH_MAX], *filename;
    DWORD length = GetFullPathNameA(path, sizeof absolute, absolute, &filename);
    if (!length || length >= sizeof absolute || !filename) {
        return false;
    }
    *filename = '\0';
    if (!GetTempFileNameA(absolute, "ki", 0, temp)) {
        return false;
    }
    FILE *f = fopen(temp, "wb");
    if (!f) {
        DeleteFileA(temp);
        return false;
    }
    bool ok = write_data(f, data);
    if (fflush(f) || _commit(_fileno(f))) {
        ok = false;
    }
    if (fclose(f)) {
        ok = false;
    }
    if (ok && MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    DeleteFileA(temp);
    return false;
}
