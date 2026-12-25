/* Pair the VI's active framebuffer address with the last simulation tick submitted
 * in that buffer. A field can repeat either an address or the same game tick in
 * a newly submitted buffer. The interrupt only records observations. */
#pragma once

static volatile struct {
    uintptr_t address;
    unsigned tick;
} scan_buffers[3];

static unsigned scan_next_buffer;
#if EXPLORE_FULL_BOUTS
/* Record a window per 60 field intervals. A four-minute bout fits in 2 KiB
 * and the 32-bit hardware timer only needs to span one window. */
enum { SCAN_WINDOW_FIELDS = 60, SCAN_WINDOW_CAPACITY = 256 };

typedef struct {
    uint32_t duration;
    uint16_t end_tick;
    uint8_t fields, changes;
} ScanWindow;

static volatile ScanWindow scan_windows[SCAN_WINDOW_CAPACITY];

typedef struct {
    uint8_t submits, repeat_submits, repeat_swaps;
} ScanPresentation;

static volatile ScanPresentation scan_presentation[SCAN_WINDOW_CAPACITY];
static volatile unsigned scan_submits, scan_repeat_submits;
static unsigned scan_last_submit_tick, scan_start_submits, scan_start_repeats;
static uintptr_t scan_previous_address;
static uint16_t scan_window_ticks[SCAN_WINDOW_FIELDS + 1];
static uint16_t scan_slowest_ticks[SCAN_WINDOW_FIELDS + 1];
static unsigned scan_slowest_window;
static unsigned scan_window_index, scan_first_tick, scan_previous_tick;
static unsigned scan_repeat_fields, scan_longest_hold;
#else
static volatile uint16_t scan_ticks[EXPLORE_TICKS * 2 + 32];
#endif
static volatile unsigned scan_count, scan_missing;
static volatile uint32_t scan_first_time;
#if !EXPLORE_FULL_BOUTS
static volatile uint32_t scan_last_time;
#endif
static volatile bool scan_active;
static bool scan_registered;

static void explore_scan_sample(unsigned tick, uintptr_t shown) {
#if EXPLORE_FULL_BOUTS
    const uint32_t now = TICKS_READ();
    if (tick > UINT16_MAX) {
        ++scan_missing;
        return;
    }
    if (!scan_count) {
        scan_first_time = now;
        scan_first_tick = scan_previous_tick = tick;
        scan_window_ticks[0] = tick;
        scan_repeat_fields = scan_longest_hold = 1;
        scan_start_submits = scan_submits;
        scan_start_repeats = scan_repeat_submits;
    } else {
        if (scan_window_index == SCAN_WINDOW_CAPACITY || tick < scan_previous_tick) {
            ++scan_missing;
            return;
        }
        volatile ScanWindow *window = &scan_windows[scan_window_index];
        volatile ScanPresentation *presentation = &scan_presentation[scan_window_index];
        /* Snapshot at the field boundary so the last partial window excludes
         * any frames submitted after its final observed refresh. */
        presentation->submits = scan_submits - scan_start_submits;
        presentation->repeat_submits = scan_repeat_submits - scan_start_repeats;
        if (tick == scan_previous_tick) {
            ++scan_repeat_fields;
            presentation->repeat_swaps += shown != scan_previous_address;
        } else {
            ++window->changes;
            scan_repeat_fields = 1;
        }
        if (scan_repeat_fields > scan_longest_hold) {
            scan_longest_hold = scan_repeat_fields;
        }
        scan_previous_tick = window->end_tick = tick;
        window->duration = now - scan_first_time;
        const unsigned field = ++window->fields;
        scan_window_ticks[field] = tick;
        if (field == SCAN_WINDOW_FIELDS) {
            /* Compare the rates using the same whole microseconds as the log.
             * A strict comparison keeps the first window when rates tie. */
            if (scan_slowest_window == SCAN_WINDOW_CAPACITY ||
                (uint64_t)window->changes *
                        TIMER_MICROS(scan_windows[scan_slowest_window].duration) <
                    (uint64_t)scan_windows[scan_slowest_window].changes *
                        TIMER_MICROS(window->duration)) {
                scan_slowest_window = scan_window_index;
                memcpy(scan_slowest_ticks, scan_window_ticks, sizeof scan_slowest_ticks);
            }
            ++scan_window_index;
            scan_first_time = now;
            scan_window_ticks[0] = tick;
            scan_start_submits = scan_submits;
            scan_start_repeats = scan_repeat_submits;
        }
    }
    scan_previous_address = shown;
    ++scan_count;
#else
    (void)shown;
    if (scan_count == sizeof scan_ticks / sizeof *scan_ticks) {
        ++scan_missing;
        return;
    }
    scan_last_time = TICKS_READ();
    if (!scan_count) {
        scan_first_time = scan_last_time;
    }
    scan_ticks[scan_count++] = tick;
#endif
}

static void explore_scan_vi(void) {
    if (!scan_active) {
        return;
    }
    const uintptr_t shown = *VI_ORIGIN & 0xffffffu;
    for (unsigned i = 0; i < 3; ++i) {
        if (shown && scan_buffers[i].address == shown) {
            explore_scan_sample(scan_buffers[i].tick, shown);
            return;
        }
    }
    if (scan_count) {
        ++scan_missing;
    }
}

static void explore_scan_reset(void) {
    scan_active = false;
    memset((void *)scan_buffers, 0, sizeof scan_buffers);
    scan_next_buffer = scan_count = scan_missing = 0;
#if EXPLORE_FULL_BOUTS
    memset((void *)scan_windows, 0, sizeof scan_windows);
    memset((void *)scan_presentation, 0, sizeof scan_presentation);
    scan_submits = scan_repeat_submits = 0;
    scan_window_index = 0;
    scan_slowest_window = SCAN_WINDOW_CAPACITY;
#endif
    if (!scan_registered) {
        register_VI_handler(explore_scan_vi);
        scan_registered = true;
    }
}

static void explore_scan_submit(const surface_t *fb, unsigned tick) {
#if EXPLORE_FULL_BOUTS
    /* The player log also starts when the round opens for fighting. */
    if (frontend.session.phase != KI_SESSION_FIGHT) {
        scan_active = false;
        return;
    }
#endif
    const uintptr_t address = PhysicalAddr(fb->buffer);
    disable_interrupts();
    unsigned slot = 0;
    while (slot < 3 && scan_buffers[slot].address != address) {
        ++slot;
    }
    if (slot == 3) {
        slot = scan_next_buffer;
        scan_next_buffer = (slot + 1) % 3;
        scan_buffers[slot].address = address;
    }
    scan_buffers[slot].tick = tick;
#if EXPLORE_FULL_BOUTS
    scan_repeat_submits += scan_submits && tick == scan_last_submit_tick;
    ++scan_submits;
    scan_last_submit_tick = tick;
#endif
    scan_active = true;
    enable_interrupts();
}

static void explore_scan_report(void) {
#if EXPLORE_FULL_BOUTS
    debugf("FULL_DISPLAY case=%u fields=%u missing=%u first_tick=%u longest_hold=%u\n",
           explore_case_index, scan_count, scan_missing, scan_first_tick, scan_longest_hold);
    for (unsigned i = 0; i < SCAN_WINDOW_CAPACITY && scan_windows[i].fields; ++i) {
        const ScanWindow window = scan_windows[i];
        const ScanPresentation presentation = scan_presentation[i];
        debugf("FULL_DISPLAY_WINDOW fields=%u changes=%u end_tick=%u elapsed_us=%u "
               "submits=%u repeat_submits=%u repeat_swaps=%u\n",
               window.fields, window.changes, window.end_tick,
               (unsigned)TIMER_MICROS(window.duration), presentation.submits,
               presentation.repeat_submits, presentation.repeat_swaps);
    }
    if (scan_slowest_window != SCAN_WINDOW_CAPACITY) {
        char row[(SCAN_WINDOW_FIELDS + 1) * 6];
        unsigned used = 0;
        for (unsigned i = 0; i <= SCAN_WINDOW_FIELDS; ++i) {
            used += snprintf(row + used, sizeof row - used, "%s%u", i ? "," : "",
                             scan_slowest_ticks[i]);
        }
        debugf("FULL_DISPLAY_WORST window=%u ticks=%s\n", scan_slowest_window, row);
    }
#else
    debugf("EXPLORE_SCANOUT fields=%u missing=%u elapsed_us=%u\n", scan_count, scan_missing,
           scan_count < 2 ? 0u : (unsigned)TIMER_MICROS(scan_last_time - scan_first_time));
    for (unsigned i = 0; i < scan_count;) {
        char row[32 * 6 + 1];
        unsigned used = 0;
        for (unsigned n = 0; n < 32 && i < scan_count; ++n, ++i) {
            used += snprintf(row + used, sizeof row - used, "%s%u", n ? "," : "",
                             (unsigned)scan_ticks[i]);
        }
        debugf("EXPLORE_FIELDS ticks=%s\n", row);
    }
#endif
}
