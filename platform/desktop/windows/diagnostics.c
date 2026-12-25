#include "platform/desktop/shared/crash_diagnostics.h"
#include "platform/desktop/shared/sdl/host.h"
#include <windows.h>

void ki_diagnostics_start(int argc, const char **argv) {
    const char *directory = NULL;
    bool test = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--no-diagnostics")) {
            return;
        }
        if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--window-test") ||
            !strcmp(argv[i], "--stage-check")) {
            test = true;
        }
        if (!strcmp(argv[i], "--diagnostics-dir") && i + 1 < argc) {
            directory = argv[++i];
        }
    }
    if (directory) {
        char path[4096];
        int size = snprintf(path, sizeof path, "%s/runtime.log", directory);
        if (size >= 0 && size < (int)sizeof path) {
            freopen(path, "w", stderr);
        }
    } else if (!test && GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN) {
        freopen(ki_sdl_data_path("last-run.log"), "w", stderr);
    }
    setvbuf(stderr, NULL, _IONBF, 0);
}

/* Windows records runtime stderr. The Linux crash and replay witnesses are
   platform-specific. */
KiAppPath ki_diagnostics_directory(void) {
    return NULL;
}

FILE *ki_diagnostics_ai_log(void) {
    return NULL;
}

void ki_diagnostics_maintain(void) {}

void ki_diagnostics_event(const char *phase, const KiGame *game, const KiSession *session,
                          const unsigned held[2], const unsigned edges[2], bool start, bool back,
                          const KiArcadeAi *driver) {
    (void)phase;
    (void)game;
    (void)session;
    (void)held;
    (void)edges;
    (void)start;
    (void)back;
    (void)driver;
}

void ki_diagnostics_checkpoint(const KiGame *game, const KiSession *session) {
    (void)game;
    (void)session;
}

void ki_diagnostics_clean_finish(void) {}
