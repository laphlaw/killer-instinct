#include <libdragon.h>
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/frontend/media/media_frames.h"
#include "runtime/movie.h"

/* Exact production full-frame reader; no game/frontend/audio resources. */
void ki_n64_audio_pump(void) {}

static uint16_t pixels[320 * 240];
static unsigned samples;

static void draw(KiN64MediaFrames *m, const char *mode, unsigned clip, unsigned frame) {
    uint64_t start = get_ticks();
    ki_n64_media_frames_draw(m, clip, frame, pixels);
    unsigned us = TIMER_MICROS(get_ticks() - start);
    uint32_t hash = 2166136261u;
    const uint8_t *p = (const uint8_t *)pixels;
    for (unsigned i = 0; i < sizeof pixels; ++i) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    debugf("MEDIA_FRAME_CHECK sample=%u mode=%s clip=%u frame=%u hash=%08lx draw_us=%u\n",
           samples++, mode, clip, frame, (unsigned long)hash, us);
}

int main(void) {
    debug_init_isviewer();
    timer_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    ki_n64_assets_init();
    assertf(get_memory_size() == 8 * 1024 * 1024, "8 MiB Expansion Pak required");
    unsigned counts[10], total = 0;
    for (unsigned clip = 0; clip < 10; ++clip) {
        counts[clip] = ki_movie_victory_frames(clip);
        total += counts[clip];
    }
    assertf(total == 624, "Original victory catalog count changed");
    KiN64MediaFrames *m = ki_n64_media_frames_open("/victory-frames.bin", counts, 10);
    debugf("MEDIA_FRAME_CHECK_BEGIN default_verify=1 clips=10 frames=%u\n", total);
    for (unsigned clip = 0; clip < 10; ++clip) {
        unsigned frames = counts[clip];
        for (unsigned frame = 0; frame < frames; ++frame) {
            draw(m, "all", clip, frame);
        }
        const unsigned seeks[] = {0, frames / 2, 0, frames - 1, UINT32_MAX, 0};
        for (unsigned i = 0; i < sizeof seeks / sizeof *seeks; ++i) {
            draw(m, "seek", clip, seeks[i]);
        }
    }
    ki_n64_media_frames_set_verify(m, false);
    draw(m, "unchecked", 4, 1);
    draw(m, "unchecked", 4, 2);
    ki_n64_media_frames_set_verify(m, true);
    draw(m, "reenabled", 4, 2);
    draw(m, "repeat", 4, 2);
    ki_n64_media_frames_close(m);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("MEDIA_FRAME_CHECK_COMPLETE samples=%u heap_free=%d\n", samples, heap.free);
    for (;;) {
    }
}
