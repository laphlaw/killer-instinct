/* Actual SDK full-frame reader in retained, guarded caller storage.
 * Boundary frames only; reuse accepted full lossless cache sweep. No gameplay. */
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/frontend/media/media_frames.h"
#include "platform/n64/src/arenas/flat/flat_stage.h"

void ki_n64_audio_pump(void) {}

static uint8_t guarded[KI_STAGE_MEDIA_SCRATCH_BYTES + 128] __attribute__((aligned(64)));
static uint16_t output[320 * 240];
static const unsigned counts[10] = {62, 66, 62, 61, 75, 61, 52, 60, 64, 61};

static unsigned free_bytes(void) {
    heap_stats_t h;
    sys_get_heap_stats(&h);
    return h.free;
}

static void guards(void) {
    for (unsigned i = 0; i < 64; ++i) {
        assertf(guarded[i] == 0xa5 && guarded[64 + KI_STAGE_MEDIA_SCRATCH_BYTES + i] == 0x5a,
                "Media borrowed scratch guard changed");
    }
}

static void draw(KiN64MediaFrames *m, unsigned clip, unsigned frame, unsigned borrowed) {
    const uint16_t *pixels = ki_n64_media_frames_pixels(m, clip, frame);
    assertf((pixels == (const uint16_t *)(guarded + 64)) == !!borrowed,
            "Media scratch owner mismatch");
    ki_n64_media_frames_draw(m, clip, frame, output);
    assertf(!memcmp(pixels, output, sizeof output), "Media repeat/copy mismatch");
    uint32_t h = 2166136261u;
    const uint8_t *p = (const void *)output;
    for (unsigned i = 0; i < sizeof output; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    guards();
    debugf("MEDIA_WORKSPACE_FRAME borrowed=%u clip=%u frame=%u hash=%08lx guards=1 repeat=1\n",
           borrowed, clip, frame, (unsigned long)h);
}

int main(void) {
    debug_init_isviewer();
    timer_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    ki_n64_assets_init();
    assertf(get_memory_size() == 8 * 1024 * 1024, "Expansion Pak required");
    memset(guarded, 0xa5, 64);
    memset(guarded + 64 + KI_STAGE_MEDIA_SCRATCH_BYTES, 0x5a, 64);
    KiN64MediaFrames *m = ki_n64_media_frames_open("/victory-frames.bin", counts, 10);
    draw(m, 0, 0, 0);
    ki_n64_media_frames_close(m);
    unsigned before = free_bytes();
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
        m = ki_n64_media_frames_open_buffer("/victory-frames.bin", counts, 10, guarded + 64,
                                            KI_STAGE_MEDIA_SCRATCH_BYTES);
        for (unsigned clip = 0; clip < 10; ++clip) {
            draw(m, clip, 0, 1);
            draw(m, clip, counts[clip] - 1, 1);
        }
        ki_n64_media_frames_close(m);
        guards();
        memset(guarded + 64, 0x33, KI_STAGE_MEDIA_SCRATCH_BYTES);
        assertf(before == free_bytes(), "Media borrowed close changed warmed heap");
    }
    m = ki_n64_media_frames_open("/victory-frames.bin", counts, 10);
    draw(m, 9, 60, 0);
    ki_n64_media_frames_close(m);
    assertf(before == free_bytes(), "Media owned close changed warmed heap");
    debugf("MEDIA_WORKSPACE_COMPLETE samples=42 borrowed=40 owned=2 guards=1 reopen=1 "
           "heap_recovery=1 capacity=%u extra=512\n",
           KI_STAGE_MEDIA_SCRATCH_BYTES);
    for (;;) {
    }
}
