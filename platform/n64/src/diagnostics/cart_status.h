#pragma once

/* Diagnostic pages in the cartridge's reserved 64 KiB, after the crash context.
 * Compiled into main.c. Writes are bounded and never wait for a host. */

enum {
    CART_MOVIE_STATUS_PAGE = KI_CRASH_CONTEXT_ADDRESS + KI_CRASH_CART_BYTES,
    CART_ATTRACT_ADDRESS = CART_MOVIE_STATUS_PAGE + 0x100,
    CART_MOVIE_MOTION_ADDRESS = CART_MOVIE_STATUS_PAGE + 0xB40,
    CART_ATTRACT_SLOTS = 64
};

_Static_assert(CART_MOVIE_MOTION_ADDRESS + CART_ATTRACT_SLOTS * sizeof(uint32_t) <=
                       CART_MOVIE_STATUS_PAGE + KI_AUDIO_TRACE_OFFSET &&
                   KI_AUDIO_TRACE_OFFSET + KI_AUDIO_TRACE_BYTES <= KI_CRASH_CART_BYTES,
               "Audio trace overlaps cartridge movie or USB telemetry");

void ki_n64_cart_movie_report(unsigned clip, unsigned decoded, unsigned skipped,
                              unsigned average_us, unsigned peak_us, unsigned motion_us) {
    static unsigned count;
    if (!ki_crash_cart_ready) {
        return;
    }
    const unsigned slot = count % CART_ATTRACT_SLOTS;
    const uint32_t record = CART_ATTRACT_ADDRESS + 32 + slot * 28;
    io_write(record, 0);
    io_write(record + 4, clip);
    io_write(record + 8, decoded);
    io_write(record + 12, skipped);
    io_write(record + 16, average_us);
    io_write(record + 20, peak_us);
    io_write(record + 24, ki_n64_audio_gap_count());
    io_write(CART_MOVIE_MOTION_ADDRESS + slot * 4, motion_us);
    io_write(record, ++count);
    io_write(CART_ATTRACT_ADDRESS + 4, count);
    io_write(CART_ATTRACT_ADDRESS, 0x4b494131); /* KIA1 */
}

static void cart_live_status(unsigned frame) {
    enum { PAGE = KI_CRASH_CONTEXT_ADDRESS + KI_CRASH_CART_BYTES, MAGIC = 0x4b494c31 }; /* KIL1 */

    static unsigned last_vi;
    const unsigned now_vi = vi_count;
    if (!ki_crash_cart_ready || now_vi - last_vi < 60) {
        return;
    }
    last_vi = now_vi;
    const surface_t shown = display_get_current_framebuffer();
    const volatile uint16_t *pixels = shown.buffer;
    uint32_t sample = 2166136261u;
    if (PhysicalAddr(pixels)) {
        for (unsigned i = 0; i < 64; ++i) {
            sample = (sample ^ pixels[i * 1217]) * 16777619u;
        }
    }
    io_write(PAGE, 0);
    io_write(PAGE + 4, frame);
    io_write(PAGE + 8, now_vi);
    io_write(PAGE + 12, frontend.session.ticks);
    io_write(PAGE + 16, frontend.session.phase);
    io_write(PAGE + 20, frontend.session.phase_ticks);
    io_write(PAGE + 24, sample);
    io_write(PAGE + 28, now_vi);
    io_write(PAGE, MAGIC);
}
