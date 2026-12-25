#pragma once

#include <libdragon.h>
#include <string.h>
#include "platform/n64/src/frontend/options/player_menu.h"

static const void *last_submitted, *previous_submitted;
static bool flat_display_used_third;
static void *pause_backdrop;
static bool pause_backdrop_active;
static unsigned pause_resume_frames;

static bool flat_display_select(bool three) {
    /* Keep the pause snapshot out of the draw ring until both history
     * entries have been replaced by clean frames. */
    three = three && !pause_resume_frames;
    const unsigned count = three ? 3 : 2;
    static unsigned applied_margin;
    const unsigned margin = ki_n64_tv_overscan();
    const bool changed = display_get_num_buffers() != count || applied_margin != margin;
    if (changed) {
        resolution_t resolution = RESOLUTION_320x240;
        resolution.overscan_margin = margin * 0.01f;
        display_change(resolution, DEPTH_16_BPP, count, GAMMA_NONE,
                       margin ? FILTERS_RESAMPLE : FILTERS_DISABLED);
        applied_margin = margin;
    }
    flat_display_used_third |= three;
    return changed;
}

static void flat_display_init(void) {
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_DISABLED);
    /* Buffer zero starts on screen. Reserve the third buffer for a pause
     * snapshot whenever display_change limits drawing to buffers zero and one. */
    surface_t *first = display_get();
    surface_t *third = display_get();
    pause_backdrop = third->buffer;
    display_show(first);
    display_show(third);
    flat_display_select(false);
}

static void flat_display_submit(surface_t *frame) {
    display_show(frame);
    previous_submitted = last_submitted;
    last_submitted = frame->buffer;
    if (pause_resume_frames) {
        --pause_resume_frames;
    }
}

/* Wait for a refresh without polling the scanline register. A missed
 * interrupt must not prevent the pause menu from polling input again. */
static bool pause_wait_refresh(const volatile unsigned *counter) {
    const unsigned start = *counter;
    const uint32_t deadline = TICKS_READ() + TICKS_FROM_MS(25);
    while (*counter == start) {
        if (!TICKS_BEFORE(TICKS_READ(), deadline)) {
            return false;
        }
    }
    return true;
}

static void flat_display_capture_pause(const volatile unsigned *counter) {
    flat_display_select(false);
    if (!last_submitted) {
        return;
    }
    rspq_wait();
    const size_t bytes = 320 * 240 * sizeof(uint16_t);
    void *from = CachedAddr(last_submitted);
    data_cache_hit_invalidate(from, bytes);
    if (PhysicalAddr(last_submitted) == PhysicalAddr(pause_backdrop)) {
        pause_backdrop_active = true;
        return;
    }

    /* Wait until the last game frame is scanned out. Older queued frames
     * may still be using the third framebuffer after the ring shrinks. */
    unsigned waits = 0;
    while (PhysicalAddr(display_get_current_framebuffer().buffer) != PhysicalAddr(last_submitted)) {
        /* At most two frames can be queued. Allow one extra refresh for
         * the handoff, then show the menu without touching a busy buffer. */
        if (waits++ == 3 || !pause_wait_refresh(counter)) {
            pause_backdrop_active = false;
            return;
        }
    }
    pause_backdrop_active = true;
    void *to = CachedAddr(pause_backdrop);
    data_cache_hit_invalidate(to, bytes);
    memcpy(to, from, bytes);
    data_cache_hit_writeback(to, bytes);
}

static void flat_display_refresh_pause(surface_t *fb) {
    assert(PhysicalAddr(fb->buffer) != PhysicalAddr(pause_backdrop));
    rspq_wait();
    const size_t bytes = 320 * 240 * sizeof(uint16_t);
    void *from = CachedAddr(fb->buffer);
    void *to = CachedAddr(pause_backdrop);
    data_cache_hit_writeback_invalidate(from, bytes);
    memcpy(to, from, bytes);
    data_cache_hit_writeback(to, bytes);
    pause_backdrop_active = true;
}

static void flat_display_end_pause(void) {
    if (!pause_backdrop_active) {
        return;
    }
    pause_backdrop_active = false;
    /* Shifted backdrops may leave rows untouched. Seed both history entries
     * with clean gameplay pixels until normal frames replace the menu buffers. */
    last_submitted = previous_submitted = pause_backdrop;
    pause_resume_frames = 2;
}

/* A shifted flat backdrop leaves rows untouched. Preserve the two-buffer
 * contents even if the display ring chose a different target. The last
 * two submitted buffers are still allocated and have published pixels. */
static void flat_display_restore_rows(surface_t *frame, unsigned row, unsigned rows) {
    const void *history = pause_backdrop_active ? pause_backdrop : previous_submitted;
    if ((!flat_display_used_third && !pause_resume_frames && !pause_backdrop_active) || !rows ||
        !history || PhysicalAddr(history) == PhysicalAddr(frame->buffer)) {
        return;
    }
    assert(frame->width == 320 && frame->height == 240 && frame->stride == 640);
    assert(row + rows <= 240);
    const size_t offset = row * 640, bytes = rows * 640;
    uint8_t *from = (uint8_t *)CachedAddr(history) + offset;
    uint8_t *to = (uint8_t *)CachedAddr(frame->buffer) + offset;
    data_cache_hit_invalidate(from, bytes);
    memcpy(to, from, bytes);
    data_cache_hit_writeback_invalidate(to, bytes);
}

static void flat_display_restore_edges(surface_t *frame, int shift) {
    if ((!flat_display_used_third && !pause_backdrop_active) || !shift) {
        return;
    }
    assert(shift > -240 && shift < 240);
    flat_display_restore_rows(frame, shift >= 0 ? 0 : 240 + shift, shift >= 0 ? shift : -shift);
}
