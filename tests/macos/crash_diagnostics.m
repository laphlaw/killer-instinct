/* Host-only failure/rotation fixture. App integration checks use real states. */
#import "platform/desktop/shared/crash_diagnostics.h"
#include <assert.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

const char *ki_stage_key(void) {
    return "fixture";
}

size_t ki_stage_save(const KiGame *g, void *out, size_t capacity) {
    (void)g;
    (void)out;
    (void)capacity;
    return 0;
}

int main(int argc, const char **argv) {
    if (argc != 3) {
        return 2;
    }
    @autoreleasepool {
        const char *args[] = {argv[0], "--headless", "--diagnostics-dir", argv[2]};
        ki_diagnostics_start(4, args);
        assert(ki_diagnostics_directory());
        KiGame *g = calloc(1, sizeof *g);
        KiSession session = {0};
        KiArcadeAi driver = {0};
        unsigned held[2] = {17, 512}, edges[2] = {16, 0};
        ki_diagnostics_event("fixture-last-input", g, &session, held, edges, 1, 0, &driver);
        fprintf(stderr, "FIXTURE unbuffered last line\n");
        if (!strcmp(argv[1], "abort")) {
            assert(0 && "diagnostic_assertion_fixture");
        }
        if (!strcmp(argv[1], "bad-access")) {
            void *memory = mmap(NULL, 4096, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
            assert(memory != MAP_FAILED);
            *(volatile unsigned char *)memory = 1;
            return 3;
        }
        FILE *trace = ki_diagnostics_ai_log();
        assert(trace);
        char block[1024];
        memset(block, 'x', sizeof block);
        block[1023] = '\n';
        for (unsigned i = 0; i < 8300; ++i) {
            fwrite(block, 1, sizeof block, trace);
        }
        for (unsigned i = 0; i < 2100; ++i) {
            fwrite(block, 1, sizeof block, stderr);
        }
        for (unsigned i = 0; i < 50000; ++i) {
            ki_diagnostics_event("rotation-input", g, &session, held, edges, 0, 0, &driver);
        }
        for (unsigned i = 0; i < 60; ++i) {
            ki_diagnostics_maintain();
        }
        fprintf(trace, "AI_AFTER_ROTATION\n");
        fprintf(stderr, "RUNTIME_AFTER_ROTATION\n");
        ki_diagnostics_event("EVENT_AFTER_ROTATION", g, &session, held, edges, 0, 0, &driver);
        ki_diagnostics_clean_finish();
        free(g);
    }
}
