#pragma once
/* Hardware-only investigation aid: show each startup step on screen and stop on
 * the first audio failure. Compiled into main.c when BOOT_POLICY selects this
 * directory. Not suitable for timing, audio-gap or performance claims. */
#include "platform/n64/src/diagnostics/boot/boot_screen.h"

#define KI_BOOT_AUDIO_TITLE "KI N64 BOOT DIAGNOSTIC v6"

static bool boot_trace_active, boot_audio_active;
static const char *boot_audio_last_label = "11?: No audio substep";
static uint32_t boot_audio_last_value;

static void boot_trace_draw(const char *prefix, const char *label, uint32_t value, bool failed) {
    surface_t *fb = display_get();
    ki_boot_clear(fb);
    ki_boot_text(fb, 12, 24, KI_BOOT_AUDIO_TITLE);
    ki_boot_text(fb, 12, 64, label);
    char hex[9];
    static const char digits[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 8; ++i) {
        hex[i] = digits[(value >> (28 - i * 4)) & 15];
    }
    hex[8] = 0;
    ki_boot_text(fb, 12, 88, "Value (hex):");
    ki_boot_text(fb, 124, 88, hex);
    ki_boot_text(fb, 12, 120,
                 failed ? "Audio init returned false." : "Report label + value if stuck.");
    if (failed) {
        ki_boot_text(fb, 12, 144, "Photo this label and hex value.");
    }
    flat_display_submit(fb);
    debugf("%s label=%s value=%lu\n", prefix, label, (unsigned long)value);
    wait_ms(20);
}

void ki_n64_boot_trace(const char *label, uint32_t value) {
    if (boot_trace_active) {
        boot_trace_draw("BOOT_ARENA", label, value, false);
    }
}

void ki_n64_boot_audio_trace(const char *label, uint32_t value) {
    if (boot_audio_active) {
        boot_audio_last_label = label;
        boot_audio_last_value = value;
        boot_trace_draw("BOOT_AUDIO", label, value, false);
    }
}

static void __attribute__((noreturn)) boot_audio_failure(void) {
    /* Retain the actual failure/substep. The generic SDK assertion would
     * immediately replace it before the user can read or photograph it. */
    boot_trace_draw("BOOT_AUDIO_FAILURE", boot_audio_last_label, boot_audio_last_value, true);
    for (;;) {
        wait_ms(100);
    }
}

static void boot_note(const char *stage) {
    surface_t *fb = display_get();
    ki_boot_clear(fb);
    ki_boot_text(fb, 12, 24, "KI N64 BOOT DIAGNOSTIC");
    ki_boot_text(fb, 12, 64, stage);
    ki_boot_text(fb, 12, 104, "If stuck, report this step.");
    flat_display_submit(fb);
    unsigned number = (unsigned)(stage[0] - '0') * 10 + (unsigned)(stage[1] - '0');
    if (number > 1) {
        debugf("BOOT_DIAGNOSTIC step=%u\n", number);
    }
    /* Make completed boundaries observable even on a fast path. This ROM is
     * not suitable for timing, audio-gap or steady-state performance claims. */
    wait_ms(150);
}

#define KI_BOOT_BEGIN()                                                                            \
    do {                                                                                           \
        timer_init();                                                                              \
        flat_display_init();                                                                       \
        boot_note("01: Before emulator logging");                                                  \
    } while (0)
#define KI_BOOT_NOTE(step) boot_note(step)
#define KI_BOOT_TIMER() ((void)0)
#define KI_BOOT_DISPLAY() ((void)0)
#define KI_BOOT_AUDIO_BEFORE_ARENA(init) ((void)0)
/* Decode the resident audio bank before reserving the arena workspace.
 * The compressed loader needs more contiguous space than the retained bank. */
#define KI_BOOT_AUDIO_AFTER_BANK(init)                                                             \
    do {                                                                                           \
        boot_note("08B: Before audio init");                                                       \
        init;                                                                                      \
    } while (0)
#define KI_BOOT_AUDIO_FAILED() boot_audio_failure()
#define KI_BOOT_ARENA_TRACING(active) (boot_trace_active = (active))
#define KI_BOOT_AUDIO_TRACING(active) (boot_audio_active = (active))
