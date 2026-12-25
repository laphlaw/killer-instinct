#include <libdragon.h>
#include "platform/n64/src/arenas/flat/flat_stage.h"

static uint32_t hash(const void *buffer) {
    const uint8_t *p = CachedAddr(buffer);
    data_cache_hit_invalidate((void *)p, 320 * 240 * 2);
    uint32_t result = 2166136261u;
    for (unsigned i = 0; i < 320 * 240 * 2; ++i) {
        result = (result ^ p[i]) * 16777619u;
    }
    return result;
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_DISABLED);
    rdpq_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    KiStage stage;
    ki_stage_init_arena(&stage, 15);
    ki_stage_set_serial_profile(&stage, true);
    debugf("KI stage check arena=15 label=Catwalk memory=%d\n", get_memory_size());
    const unsigned frames[] = {0, 1, 25, 50, 75, 98, 99};
    for (unsigned i = 0; i < sizeof frames / sizeof *frames; ++i) {
        unsigned frame = frames[i];
        ki_stage_prepare(&stage, frame * 8);
        rspq_wait();
        debugf("Catwalk verify frame=%u raw=%08lx half=%08lx\n", frame, hash(stage.image.buffer),
               hash(stage.half_pixels + 64));
        if (frame == 99) {
            continue;
        }
        for (unsigned f = 1; f < 8; ++f) {
            ki_stage_prepare(&stage, frame * 8 + f);
            rspq_wait();
            debugf("Catwalk verify scroll=%u warped=%08lx\n", frame * 8 + f,
                   hash(stage.interpolated.buffer));
        }
    }
    const unsigned boundaries[] = {0, 1, 791, 792, 793, 1583, 1584};
    for (unsigned i = 0; i < sizeof boundaries / sizeof *boundaries; ++i) {
        ki_stage_prepare(&stage, boundaries[i]);
        rspq_wait();
        const void *pixels = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("Catwalk verify boundary=%u mapped=%u warped=%08lx\n", boundaries[i],
               (unsigned)stage.scroll, hash(pixels));
    }
    const int32_t cameras[] = {-1, 0, 309, 310, 245519, 245520, 245830, 246016, 491349, INT32_MAX};
    for (unsigned i = 0; i < sizeof cameras / sizeof *cameras; ++i) {
        unsigned scroll = ki_stage_camera_scroll(15, cameras[i]);
        ki_stage_prepare(&stage, scroll);
        rspq_wait();
        const void *pixels = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("Catwalk verify camera=%ld mapped=%u warped=%08lx\n", (long)cameras[i], scroll,
               hash(pixels));
    }
    const int32_t negatives[] = {-310, INT32_MIN};
    for (unsigned i = 0; i < sizeof negatives / sizeof *negatives; ++i) {
        unsigned scroll = ki_stage_camera_scroll(15, negatives[i]);
        assertf(!scroll, "Catwalk negative-camera adapter guard");
        debugf("Catwalk adapter negative_camera=%ld mapped=%u\n", (long)negatives[i], scroll);
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("KI stage check COMPLETE memory=%d used=%d free=%d fragmented=%d cache=%d\n",
           get_memory_size(), heap.used, heap.free, heap.fragmented, stage.cache_bytes);
    for (;;) {
        surface_t *fb = display_get();
        rdpq_attach(fb, NULL);
        ki_stage_draw(&stage);
        rdpq_detach_show();
    }
}
