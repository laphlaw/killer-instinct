#pragma once
/* Startup order of the game. src/diagnostics/boot/boot_policy.h replaces this
 * file in a boot-diagnostics build, which brings the display up first and
 * decodes audio after the arena bank. Expressions run exactly once. */
#define KI_BOOT_BEGIN() ((void)0)
#define KI_BOOT_NOTE(step) ((void)0)
#define KI_BOOT_TIMER() timer_init()
#define KI_BOOT_DISPLAY() flat_display_init()
#define KI_BOOT_AUDIO_BEFORE_ARENA(init) init
#define KI_BOOT_AUDIO_AFTER_BANK(init) ((void)0)
#define KI_BOOT_AUDIO_FAILED() ((void)0)
#define KI_BOOT_ARENA_TRACING(active) ((void)0)
#define KI_BOOT_AUDIO_TRACING(active) ((void)0)
