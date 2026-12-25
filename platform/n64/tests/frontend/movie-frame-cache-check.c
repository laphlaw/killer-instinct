#include <libdragon.h>
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/frontend/media/movie_frames.h"
#include "platform/n64/src/arenas/flat/flat_stage.h"
#include <string.h>
#include <assert.h>

/* Isolate the exact production stream/decompression/copy path from audio,
 * frontend and game resources. This is not a device/presentation benchmark. */
void ki_n64_audio_pump(void) {}

static uint16_t pixels[320 * 240];
static unsigned samples;

static void draw(KiN64MovieFrames *m, const char *mode, unsigned a, unsigned b, unsigned tick) {
    unsigned characters[2] = {a, b};
    uint64_t start = get_ticks();
    ki_n64_movie_frames_draw(m, characters, tick, pixels);
    unsigned us = TIMER_MICROS(get_ticks() - start);
    uint32_t hash = 2166136261u;
    const uint8_t *p = (const uint8_t *)pixels;
    for (unsigned i = 0; i < sizeof pixels; ++i) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    debugf("MOVIE_CACHE_CHECK sample=%u mode=%s character1=%u character2=%u tick=%u hash=%08lx "
           "draw_us=%u\n",
           samples++, mode, a, b, tick, (unsigned long)hash, us);
}

/* Only ownership changes: keep the accepted full owned sweep above intact,
 * then compare bounded borrowed buffers against the same owned decoder. */
static uint8_t guarded[KI_STAGE_MEDIA_SCRATCH_BYTES + 128] __attribute__((aligned(64)));
static uint16_t reference_pixels[320 * 240];
static unsigned workspace_samples;

static unsigned free_bytes(void) {
    heap_stats_t h;
    sys_get_heap_stats(&h);
    return h.free;
}

static void workspace_guards(void) {
    for (unsigned i = 0; i < 64; ++i) {
        assertf(guarded[i] == 0xa5, "Movie scratch prefix changed");
    }
    for (unsigned i = 64 + KI_N64_MOVIE_SCRATCH_BYTES; i < sizeof guarded; ++i) {
        assertf(guarded[i] == 0x5a, "Movie scratch suffix/spare changed");
    }
}

static uint32_t workspace_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void workspace_draw(KiN64MovieFrames *owned, KiN64MovieFrames *borrowed, unsigned cycle,
                           const char *mode, unsigned a, unsigned b, unsigned tick) {
    unsigned characters[2] = {a, b};
    ki_n64_movie_frames_draw(owned, characters, tick, reference_pixels);
    ki_n64_movie_frames_draw(borrowed, characters, tick, pixels);
    assertf(!memcmp(pixels, reference_pixels, sizeof pixels), "Movie borrowed/owned pixels differ");
    /* Positive binding evidence and held-neighbor independence, without a
     * test-only production pointer accessor. Both cached halves must be here. */
    const uint16_t *left = (const void *)(guarded + 64);
    const uint16_t *right = (const void *)(guarded + 64 + KI_N64_MOVIE_HALF_SCRATCH_BYTES);
    for (unsigned y = 0; y < 240; ++y) {
        assertf(!memcmp(left + y * 160, reference_pixels + y * 320, 320),
                "Movie left borrowed owner differs");
        for (unsigned x = 0; x < 160; ++x) {
            assertf(right[y * 160 + x] == reference_pixels[y * 320 + 319 - x],
                    "Movie right borrowed owner differs");
        }
    }
    workspace_guards();
    uint32_t hash = 2166136261u;
    const uint8_t *bytes = (const void *)pixels;
    for (unsigned i = 0; i < sizeof pixels; ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    debugf("MOVIE_WORKSPACE_FRAME sample=%u cycle=%u mode=%s character1=%u character2=%u tick=%u "
           "hash=%08lx guards=1 owners=1\n",
           workspace_samples++, cycle, mode, a, b, tick, (unsigned long)hash);
}

static void workspace_check(void) {
    assert(KI_N64_MOVIE_HALF_SCRATCH_BYTES == 77056 && KI_N64_MOVIE_SCRATCH_BYTES == 154112);
    assert(KI_STAGE_MEDIA_SCRATCH_BYTES == 154624);
    unsigned max_index = 0, max_bytes = 0;
    static uint8_t directory[6288];
    FILE *file = ki_n64_asset_fopen("/selection-frames.bin");
    assert(file);
    assert(fread(directory, 1, sizeof directory, file) == sizeof directory);
    fclose(file);
    for (unsigned i = 0; i < 514; ++i) {
        unsigned bytes = workspace_be32(directory + 120 + i * 12 + 4);
        if (bytes > max_bytes) {
            max_bytes = bytes;
            max_index = i;
        }
    }
    unsigned max_character = 0, max_frame = max_index;
    while (max_frame >= (max_character == 7 ? 45u : max_character == 10 ? 46u : 47u)) {
        max_frame -= max_character == 7 ? 45u : max_character == 10 ? 46u : 47u;
        ++max_character;
    }
    assert(max_character < 11);
    debugf("MOVIE_WORKSPACE_BEGIN max_character=%u max_frame=%u max_bytes=%u capacity_min=%u "
           "capacity_full=%u\n",
           max_character, max_frame, max_bytes, KI_N64_MOVIE_SCRATCH_BYTES,
           KI_STAGE_MEDIA_SCRATCH_BYTES);
    memset(guarded, 0xa5, 64);
    memset(guarded + 64 + KI_N64_MOVIE_SCRATCH_BYTES, 0x5a,
           sizeof guarded - 64 - KI_N64_MOVIE_SCRATCH_BYTES);
    /* Warm both simultaneous FILE lifetimes before requiring exact recovery. */
    KiN64MovieFrames *owned = ki_n64_movie_frames_open();
    KiN64MovieFrames *borrowed =
        ki_n64_movie_frames_open_buffer(guarded + 64, KI_N64_MOVIE_SCRATCH_BYTES);
    ki_n64_movie_frames_close(borrowed);
    ki_n64_movie_frames_close(owned);
    unsigned recovered = free_bytes();
    owned = ki_n64_movie_frames_open();
    unsigned before = free_bytes();
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
        unsigned capacity = cycle ? KI_STAGE_MEDIA_SCRATCH_BYTES : KI_N64_MOVIE_SCRATCH_BYTES;
        borrowed = ki_n64_movie_frames_open_buffer(guarded + 64, capacity);
        workspace_draw(owned, borrowed, cycle, "first", 7, 10, 0);
        workspace_draw(owned, borrowed, cycle, "middle", 7, 10, 44);
        workspace_draw(owned, borrowed, cycle, "last", 7, 10, UINT32_MAX);
        workspace_draw(owned, borrowed, cycle, "maximum", max_character, max_character,
                       max_frame * 2);
        workspace_draw(owned, borrowed, cycle, "neighbor", 0, 10, 0);
        workspace_draw(owned, borrowed, cycle, "hold_right", 1, 10, 0);
        workspace_draw(owned, borrowed, cycle, "hold_left", 1, 7, 0);
        workspace_draw(owned, borrowed, cycle, "swap", 10, 1, 4);
        workspace_draw(owned, borrowed, cycle, "repeat", 10, 1, 4);
        ki_n64_movie_frames_set_verify(borrowed, false);
        workspace_draw(owned, borrowed, cycle, "unchecked", 7, 10, 2);
        ki_n64_movie_frames_set_verify(borrowed, true);
        workspace_draw(owned, borrowed, cycle, "reenabled", 7, 10, 2);
        workspace_draw(owned, borrowed, cycle, "repeat", 7, 10, 2);
        ki_n64_movie_frames_close(borrowed);
        workspace_guards();
        assertf(before == free_bytes(), "Movie borrowed close changed warmed heap");
    }
    ki_n64_movie_frames_close(owned);
    assertf(recovered == free_bytes(), "Movie owned close changed warmed heap");
    owned = ki_n64_movie_frames_open();
    unsigned characters[2] = {7, 10};
    ki_n64_movie_frames_draw(owned, characters, 2, pixels);
    assertf(!memcmp(pixels, reference_pixels, sizeof pixels), "Movie owned reopen pixels differ");
    ki_n64_movie_frames_close(owned);
    workspace_guards();
    assertf(recovered == free_bytes(), "Movie owned reopen changed warmed heap");
    debugf("MOVIE_WORKSPACE_COMPLETE samples=%u borrowed=24 guards=1 owners=1 reopen=1 "
           "heap_recovery=1 capacity_min=%u capacity_full=%u\n",
           workspace_samples, KI_N64_MOVIE_SCRATCH_BYTES, KI_STAGE_MEDIA_SCRATCH_BYTES);
}

int main(void) {
    debug_init_isviewer();
    timer_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    ki_n64_assets_init();
    assertf(get_memory_size() == 8 * 1024 * 1024, "8 MiB Expansion Pak required");
    KiN64MovieFrames *m = ki_n64_movie_frames_open();
    debugf("MOVIE_CACHE_CHECK_BEGIN default_verify=1 clips=11 frames=514\n");
    for (unsigned ch = 0; ch < 11; ++ch) {
        unsigned frames = ch == 7 ? 45 : ch == 10 ? 46 : 47;
        for (unsigned frame = 0; frame < frames; ++frame) {
            draw(m, "all", ch, ch, frame * 2);
        }
        unsigned seeks[] = {0, (frames / 2) * 2, 0, (frames - 1) * 2, UINT32_MAX, 0};
        for (unsigned i = 0; i < sizeof seeks / sizeof *seeks; ++i) {
            draw(m, "seek", ch, ch, seeks[i]);
        }
    }
    const unsigned ticks[] = {0, 4, 90};
    for (unsigned i = 0; i < sizeof ticks / sizeof *ticks; ++i) {
        draw(m, "pair", 7, 10, ticks[i]);
    }
    ki_n64_movie_frames_set_verify(m, false);
    draw(m, "unchecked", 7, 10, 2);
    draw(m, "unchecked", 7, 10, 4);
    ki_n64_movie_frames_set_verify(m, true);
    draw(m, "reenabled", 7, 10, 4);
    draw(m, "repeat", 7, 10, 4);
    ki_n64_movie_frames_close(m);
    workspace_check();
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("MOVIE_CACHE_CHECK_COMPLETE samples=%u heap_free=%d\n", samples, heap.free);
    for (;;) {
    }
}
