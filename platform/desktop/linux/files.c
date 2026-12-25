#include "platform/desktop/shared/sdl/host.h"

#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

static void directories(char *path) {
    for (char *p = path + 1; *p; ++p) {
        if (*p == '/') {
            *p = 0;
            mkdir(path, 0700);
            *p = '/';
        }
    }
}

const char *ki_sdl_data_path(const char *name) {
    static char paths[4][PATH_MAX];
    static unsigned next;
    char *path = paths[next++ % 4];
    const char *base = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    int n = base && *base
                ? snprintf(path, PATH_MAX, "%s/ki-port/%s", base, name)
                : snprintf(path, PATH_MAX, "%s/.local/share/ki-port/%s", home ? home : ".", name);
    if (n < 0 || n >= PATH_MAX) {
        abort();
    }
    directories(path);
    return path;
}

bool ki_sdl_write_stream(const char *path, bool (*write_data)(FILE *, const void *),
                         const void *data) {
    char temp[PATH_MAX];
    int length = snprintf(temp, sizeof temp, "%s.tmp.XXXXXX", path);
    if (length < 0 || length >= (int)sizeof temp) {
        return false;
    }
    int fd = mkstemp(temp);
    if (fd < 0) {
        return false;
    }
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(temp);
        return false;
    }
    bool ok = write_data(f, data);
    if (fflush(f) || fsync(fd)) {
        ok = false;
    }
    if (fclose(f)) {
        ok = false;
    }
    if (ok && rename(temp, path) == 0) {
        return true;
    }
    unlink(temp);
    return false;
}
