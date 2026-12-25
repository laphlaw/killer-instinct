#pragma once
/* Frame capture. Every simulation tick is drawn exactly once, so the frames do
 * not depend on how fast anything ran, and each presented frame is hashed. */
static bool explore_frames_ticked;

static void explore_frames_start(void) {
    /* The counter shows measured time. */
    show_fps = false;
}

static void explore_frames_pace(KiSessionClocks clocks) {
    /* One tick is due now, and the clock restarts here. */
    ki_io_pause_ticks = 0;
    *clocks.previous = get_ticks();
    *clocks.accumulator = (uint64_t)TICKS_PER_SECOND * 1000000;
    explore_frames_ticked = false;
}

static bool explore_frames_tick(void) {
    if (explore_frames_ticked) {
        return false;
    }
    return explore_frames_ticked = true;
}

static void explore_frames_dump(const surface_t *fb) {
    static char row[320 * 4 + 1];
    for (unsigned y = 0; y < 240; ++y) {
        const uint16_t *pixels = UncachedAddr((uint8_t *)fb->buffer + y * fb->stride);
        for (unsigned x = 0; x < 320; ++x) {
            for (unsigned digit = 0; digit < 4; ++digit) {
                row[x * 4 + digit] = "0123456789abcdef"[pixels[x] >> (12 - 4 * digit) & 15];
            }
        }
        debugf("KI_FRAME_ROW case=%u tick=%u y=%u pixels=%s\n", explore_case_index,
               (unsigned)game.simulation.tick, y, row);
    }
}

static void explore_frames_shown(surface_t *fb, unsigned scroll) {
    rspq_wait();
    assertf(fb->width == 320 && fb->height == 240 && fb->stride == 640, "Unexpected frame shape");
    ki_native_frame_check(fb, &game.simulation, scroll);
    for (unsigned i = 0; i < sizeof explore_dumps / sizeof *explore_dumps; ++i) {
        if (explore_dumps[i][0] == explore_case_index &&
            explore_dumps[i][1] == game.simulation.tick) {
            explore_frames_dump(fb);
        }
    }
}
