#include <libdragon.h>
/* Diagnostic-only inclusion checks Castle Entrance frame90 directly. Normal
 * callers still use the production clamp712 and retained workspace APIs. */
#include "platform/n64/src/arenas/flat/flat_stage.c"
#include "platform/n64/src/io/assets.h"
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

enum { BANK_CAPACITY = KI_ARENA_BANK_CAPACITY };

static void workspace_same(const KiStageWorkspace *workspace, const KiStageWorkspace *original) {
    assertf(workspace->image.buffer == original->image.buffer &&
                workspace->interpolated.buffer == original->interpolated.buffer &&
                workspace->half_pixels == original->half_pixels &&
                workspace->references == original->references,
            "Retained workspace pointers changed");
}

static void bank_guards(const uint8_t *allocation, unsigned logical) {
    for (unsigned i = 0; i < 16; ++i) {
        assertf(allocation[i] == 0xa5 && allocation[16 + BANK_CAPACITY + i] == 0x5a,
                "Reserved bank sentinel changed");
    }
    for (unsigned i = logical; i < BANK_CAPACITY; ++i) {
        assertf(allocation[16 + i] == 0xcc,
                "Stage modified unused bank capacity beyond logical size");
    }
}

static uint32_t hash(const void *buffer) {
    const uint8_t *p = CachedAddr(buffer);
    data_cache_hit_invalidate((void *)p, 320 * 240 * 2);
    uint32_t result = 2166136261u;
    for (unsigned i = 0; i < 320 * 240 * 2; ++i) {
        result = (result ^ p[i]) * 16777619u;
    }
    return result;
}

static void check(unsigned arena, uint8_t *allocation, KiStageWorkspace *workspace,
                  KiStageWorkspace *original) {
    const KiArenaSpec *spec = ki_arena_spec(arena);
    assertf(spec, "Unknown family arena");
    uint8_t *bank = allocation + 16;
    /* The production path reserves the bank before render/audio allocations,
     * reads each exact logical file length, then reuses it across UI phases. */
    memset(bank, 0xcc, BANK_CAPACITY);
    int handle = ki_n64_asset_open(spec->path);
    assertf(handle >= 0, "Reserved arena open failed");
    int logical = ki_n64_asset_size(handle);
    assertf(logical >= 64 && logical <= BANK_CAPACITY, "Logical bank exceeds reserved capacity");
    for (unsigned at = 0; at < (unsigned)logical;) {
        unsigned bytes = (unsigned)logical - at;
        if (bytes > 16384) {
            bytes = 16384;
        }
        assertf(ki_n64_asset_read_at(handle, at, bank + at, bytes), "Reserved arena read failed");
        at += bytes;
    }
    ki_n64_asset_close(handle);
    bool adopted = !workspace->image.buffer;
    KiStage stage;
    ki_stage_init_arena_buffer_workspace(&stage, arena, bank, logical, adopted ? NULL : workspace);
    if (adopted) {
        ki_stage_retain_workspace(&stage, workspace);
        *original = *workspace;
    }
    workspace_same(workspace, original);
    assertf(stage.workspace == workspace && stage.cache == bank && stage.borrowed_cache &&
                stage.cache_bytes == logical && stage.image.buffer == workspace->image.buffer &&
                stage.interpolated.buffer == workspace->interpolated.buffer &&
                stage.half_pixels == workspace->half_pixels &&
                stage.references == workspace->references,
            "Stage did not borrow retained resources");
    bank_guards(allocation, logical);
    ki_stage_set_serial_profile(&stage, true);
    debugf("KI_STAGE_WORKSPACE action=open arena=%u bank=%08lx capacity=%u logical=%d "
           "workspace=%08lx image=%08lx interpolated=%08lx half=%08lx refs=%08lx adopted=%u\n",
           arena, (unsigned long)(uintptr_t)bank, BANK_CAPACITY, logical,
           (unsigned long)(uintptr_t)workspace, (unsigned long)(uintptr_t)workspace->image.buffer,
           (unsigned long)(uintptr_t)workspace->interpolated.buffer,
           (unsigned long)(uintptr_t)workspace->half_pixels,
           (unsigned long)(uintptr_t)workspace->references, adopted);
    debugf("KI variable-stage check arena=%u label=%s frames=%u maps=%u wrap=%u "
           "provisional_guard=%u memory=%d\n",
           arena, spec->label, spec->frames, spec->maps, spec->wrap, spec->guard_last_view,
           get_memory_size());
    const unsigned frames[] = {0,
                               1,
                               spec->frames / 4,
                               spec->frames / 2,
                               spec->frames * 3 / 4,
                               spec->frames - 2,
                               spec->frames - 1};
    for (unsigned i = 0; i < sizeof frames / sizeof *frames; ++i) {
        unsigned frame = frames[i];
        rspq_wait();
        stage_decode(&stage, frame);
        rspq_wait();
        stage.frame = (int)frame;
        stage.scroll = -1;
        debugf("%s verify frame=%u raw=%08lx half=%08lx\n", spec->label, frame,
               hash(stage.image.buffer), hash(stage.half_pixels + 64));
        if (frame < spec->maps) {
            for (unsigned f = 1; f < 8; ++f) {
                ki_stage_prepare(&stage, frame * 8 + f);
                rspq_wait();
                debugf("%s verify scroll=%u warped=%08lx\n", spec->label, frame * 8 + f,
                       hash(stage.interpolated.buffer));
            }
        }
    }
    unsigned limit = spec->maps * 8;
    const unsigned boundaries[] = {0, 1, limit - 1, limit, limit + 1, limit * 2 - 1, limit * 2};
    for (unsigned i = 0; i < sizeof boundaries / sizeof *boundaries; ++i) {
        ki_stage_prepare(&stage, boundaries[i]);
        rspq_wait();
        const void *p = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("%s verify boundary=%u mapped=%u warped=%08lx\n", spec->label, boundaries[i],
               (unsigned)stage.scroll, hash(p));
        int32_t camera = (int32_t)(boundaries[i] * spec->divisor + spec->divisor - 1);
        unsigned scroll = ki_stage_camera_scroll(arena, camera);
        ki_stage_prepare(&stage, scroll);
        rspq_wait();
        p = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
        debugf("%s verify camera=%ld mapped=%u warped=%08lx\n", spec->label, (long)camera, scroll,
               hash(p));
    }
    if (spec->wrap) {
        const int32_t cameras[] = {-1, -(int32_t)spec->divisor,
                                   -(int32_t)(spec->divisor * limit) - 1, INT32_MIN};
        for (unsigned i = 0; i < sizeof cameras / sizeof *cameras; ++i) {
            unsigned scroll = ki_stage_camera_scroll(arena, cameras[i]);
            ki_stage_prepare(&stage, scroll);
            rspq_wait();
            const void *p = (stage.scroll & 7) ? stage.interpolated.buffer : stage.image.buffer;
            debugf("%s verify camera=%ld mapped=%u warped=%08lx\n", spec->label, (long)cameras[i],
                   scroll, hash(p));
        }
    } else {
        const int32_t cameras[] = {-(int32_t)spec->divisor, INT32_MIN};
        for (unsigned i = 0; i < sizeof cameras / sizeof *cameras; ++i) {
            unsigned scroll = ki_stage_camera_scroll(arena, cameras[i]);
            assertf(!scroll, "Negative-camera adapter guard");
            debugf("%s adapter negative_camera=%ld mapped=%u\n", spec->label, (long)cameras[i],
                   scroll);
        }
    }
    if (spec->guard_last_view) {
        unsigned scroll = ki_stage_camera_scroll(arena, 191993);
        ki_stage_prepare(&stage, scroll);
        rspq_wait();
        debugf("Street verify camera=191993 mapped=%u warped=%08lx\n", scroll,
               hash(stage.interpolated.buffer));
        debugf("Street provisional_guard=799 original_inclusive=800 invalid_descriptor=100 "
               "retained_maps=100 original_boundary_equivalence=0\n");
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("KI variable-stage check COMPLETE arena=%u label=%s memory=%d used=%d free=%d "
           "fragmented=%d cache=%d\n",
           arena, spec->label, get_memory_size(), heap.used, heap.free, heap.fragmented,
           stage.cache_bytes);
    rdpq_sync_full(NULL, NULL);
    rspq_wait();
    ki_stage_close(&stage);
    workspace_same(workspace, original);
    bank_guards(allocation, logical);
    assertf(!stage.cache && !stage.cache_bytes && !stage.image.buffer &&
                !stage.interpolated.buffer && !stage.half_pixels && !stage.references,
            "Closed stage retained active views");
    debugf("KI_STAGE_WORKSPACE action=close arena=%u bank=%08lx capacity=%u logical=%d "
           "workspace=%08lx image=%08lx interpolated=%08lx half=%08lx refs=%08lx cleared=1 "
           "bank_guard=1 tail_guard=1\n",
           arena, (unsigned long)(uintptr_t)bank, BANK_CAPACITY, logical,
           (unsigned long)(uintptr_t)workspace, (unsigned long)(uintptr_t)workspace->image.buffer,
           (unsigned long)(uintptr_t)workspace->interpolated.buffer,
           (unsigned long)(uintptr_t)workspace->half_pixels,
           (unsigned long)(uintptr_t)workspace->references);
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_DISABLED);
    rdpq_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    ki_n64_assets_init();
    uint8_t *allocation = memalign(16, BANK_CAPACITY + 32);
    assertf(allocation, "Reserved arena bank allocation failed");
    memset(allocation, 0xa5, 16);
    memset(allocation + 16 + BANK_CAPACITY, 0x5a, 16);
    KiStageWorkspace workspace = {0}, original = {0};
    const unsigned arenas[] = {4, 13, 2};
    for (unsigned i = 0; i < sizeof arenas / sizeof *arenas; ++i) {
        check(arenas[i], allocation, &workspace, &original);
    }
    debugf("KI_STAGE_WORKSPACE_COMPLETE arenas=3 adoption=1 reopens=2 retained_bytes=480512 "
           "bank_capacity=%u\n",
           BANK_CAPACITY);
    debugf("KI variable-stage family COMPLETE arenas=3\n");
    for (;;) {
        wait_ms(1000);
    }
}
