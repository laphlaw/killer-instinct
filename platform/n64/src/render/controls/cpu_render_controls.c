#include <libdragon.h>
#include <string.h>
#include "cpu_render_controls_internal.h"
static unsigned requested_hud = 1, requested_acquire = 1, requested_publish = 1;
unsigned ki_cpu_hud_fast_applied = 1;
static unsigned applied_acquire = 1, applied_publish = 1;
unsigned ki_cpu_render_counts_raw[6];
uint64_t ki_n64_acquire_ticks;
unsigned ki_n64_acquire_calls;

void ki_n64_cpu_hud_fast_set(unsigned on) {
    requested_hud = !!on;
}

unsigned ki_n64_cpu_hud_fast_get(void) {
    return requested_hud;
}

void ki_n64_cpu_cache_read_set(unsigned on) {
    requested_acquire = !!on;
}

unsigned ki_n64_cpu_cache_read_get(void) {
    return requested_acquire;
}

void ki_n64_cpu_cache_write_set(unsigned on) {
    requested_publish = !!on;
}

unsigned ki_n64_cpu_cache_write_get(void) {
    return requested_publish;
}

void ki_n64_cpu_render_commit(void) {
    if (requested_acquire != applied_acquire || requested_publish != applied_publish) {
        /* Qualified SDK rspq_wait also fences prior RDP commands. This is a mode
         * transition only, never an extra normal-frame/pixel ownership shortcut. */
        rspq_wait();
        data_cache_writeback_invalidate_all();
    }
    ki_cpu_hud_fast_applied = requested_hud;
    applied_acquire = requested_acquire;
    applied_publish = requested_publish;
}

void ki_n64_cpu_render_state(unsigned out[6]) {
    assert(out);
    out[0] = requested_hud;
    out[1] = ki_cpu_hud_fast_applied;
    out[2] = requested_acquire;
    out[3] = applied_acquire;
    out[4] = requested_publish;
    out[5] = applied_publish;
}

void ki_n64_frame_acquire(volatile const void *pixels, unsigned long bytes) {
    uint64_t start = get_ticks();
    if (applied_acquire && bytes == 153600 && !((uintptr_t)pixels & 15)) {
        ++ki_cpu_render_counts_raw[0];
        data_cache_writeback_invalidate_all();
    } else {
        ++ki_cpu_render_counts_raw[1];
        data_cache_hit_invalidate((void *)CachedAddr(pixels), bytes);
    }
    ki_n64_acquire_ticks += get_ticks() - start;
    ++ki_n64_acquire_calls;
}

void ki_n64_cpu_frame_publish(volatile const void *pixels, unsigned long bytes) {
    if (applied_publish && bytes == 153600 && !((uintptr_t)pixels & 15)) {
        ++ki_cpu_render_counts_raw[2];
        data_cache_writeback_invalidate_all();
    } else {
        ++ki_cpu_render_counts_raw[3];
        data_cache_hit_writeback(pixels, bytes);
    }
}
