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
    debugf("KI stage check memory=%d\n", get_memory_size());
    KiStage stage;
#ifdef KI_STAGE_CHECK_GYM
    const char *label = "Gym";
    ki_stage_init_arena(&stage, 0);
    debugf("KI stage check arena=0 label=Gym\n");
#else
    const char *label = "Glacius";
    ki_stage_init(&stage);
#endif
    ki_stage_set_serial_profile(&stage, true);
    const unsigned frames[] = {0, 1, 25, 50, 75, 98, 99};
    for (unsigned i = 0; i < 7; ++i) {
        unsigned frame = frames[i];
        ki_stage_prepare(&stage, frame * 8);
        rspq_wait();
        debugf("%s verify frame=%u raw=%08lx half=%08lx\n", label, frame, hash(stage.image.buffer),
               hash(stage.half_pixels + 64));
        debugf("KI stage profile frame=%u refs_us=%lu rsp_us=%lu enqueue_us=%lu\n", frame,
               stage.metrics.references_us, stage.metrics.rsp_completed_us,
               stage.metrics.rsp_enqueue_us);
        if (frame == 99) {
            continue;
        }
        for (unsigned f = 1; f < 8; ++f) {
            ki_stage_prepare(&stage, frame * 8 + f);
            rspq_wait();
            debugf("%s verify scroll=%u warped=%08lx\n", label, frame * 8 + f,
                   hash(stage.interpolated.buffer));
            debugf("KI stage profile scroll=%u warp_cpu_us=%lu warp_completed_us=%lu\n",
                   frame * 8 + f, stage.metrics.warp_cpu_us, stage.metrics.warp_completed_us);
        }
    }
#ifdef KI_STAGE_CHECK_GYM
    /* Original stage0 uses the ordinary inclusive motion_count*8 clamp.
     * Read production's selected scroll, not a duplicated normalization here. */
    const unsigned boundaries[] = {0, 1, 791, 792, 793, 1583, 1584};
    for (unsigned i = 0; i < sizeof boundaries / sizeof *boundaries; ++i) {
        ki_stage_prepare(&stage, boundaries[i]);
        rspq_wait();
        const void *pixels = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("%s verify boundary=%u mapped=%u warped=%08lx\n", label, boundaries[i],
               (unsigned)stage.scroll, hash(pixels));
    }
    const int32_t cameras[] = {-1, 0, 379, 380, 300959, 300960, 301340, 301568, 602299, INT32_MAX};
    for (unsigned i = 0; i < sizeof cameras / sizeof *cameras; ++i) {
        unsigned scroll = ki_stage_camera_scroll(0, cameras[i]);
        ki_stage_prepare(&stage, scroll);
        rspq_wait();
        const void *pixels = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("%s verify camera=%ld mapped=%u warped=%08lx\n", label, (long)cameras[i], scroll,
               hash(pixels));
    }
    /* Negative quotients are outside natural Boxing Gym camera trajectories. Verify
     * the existing Mac frontend guard separately, not as source clamp parity. */
    const int32_t negatives[] = {-380, INT32_MIN};
    for (unsigned i = 0; i < sizeof negatives / sizeof *negatives; ++i) {
        unsigned scroll = ki_stage_camera_scroll(0, negatives[i]);
        assertf(scroll == 0, "Gym adapter negative-camera guard failed");
        debugf("Gym adapter negative_camera=%ld mapped=%u\n", (long)negatives[i], scroll);
    }
#endif
    ki_stage_prepare(&stage, 241);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("KI stage check COMPLETE memory=%d used=%d free=%d fragmented=%d cache=%d load_us=%lu\n",
           get_memory_size(), heap.used, heap.free, heap.fragmented, stage.cache_bytes,
           stage.metrics.load_us);
    for (;;) {
        surface_t *fb = display_get();
        rdpq_attach(fb, NULL);
        ki_stage_draw(&stage);
        rdpq_detach_show();
    }
}
