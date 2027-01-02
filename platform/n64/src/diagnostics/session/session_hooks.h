#pragma once
/* Points where a scripted diagnostic can drive or observe the main loop.
 *
 * The game uses these definitions: every hook disappears, expressions passed to
 * a wrapper run exactly once, and arguments of the other hooks are not evaluated.
 * Hooks that can end a frame or the tick loop take the statement to run as their
 * last argument, so the game compiles no branch for them.
 * A diagnostic build selects its own directory with SESSION_HOOKS. Its
 * session_hooks.h includes this file and redefines the hooks it needs, and its
 * session_driver.h holds the code, compiled just before main(). */

/* Boot. */
#define KI_SESSION_ARCADE_OPENING 1
#define KI_SESSION_START(stage, stage_loaded, usb_log) ((void)0)

/* Top of every frame. */
#define KI_SESSION_BETWEEN_BOUTS(stage, stage_loaded, frame, clocks, restart) ((void)0)

/* Controllers: device reads, then the assembled held and pressed buttons. */
#define KI_SESSION_RAW_INPUT(read) (read)
#define KI_SESSION_PRESSED(read) (read)
#define KI_SESSION_CONTROLLERS(held, edge, connected_mask, frame, tick) ((void)0)

/* Simulation ticks. */
#define KI_SESSION_TICK_INPUT(record, stop) ((void)0)
#define KI_SESSION_CPU_ENABLED(mask) (mask)
#define KI_SESSION_CPU_RUN(step, record) step(record)
#define KI_SESSION_CPU_STEP(ok, cpu, stop) ((void)0)
#define KI_SESSION_TICK_DONE(advance, record, stop) ((void)0)
#define KI_SESSION_SOUND(event) ((void)0)

/* Presentation. KI_SESSION_CAPTURE_FRAME returns nonzero if it recorded the frame. */
#define KI_SESSION_FRAME_READY(skip) ((void)0)
#define KI_SESSION_BEFORE_PRESENT(fb, tick) ((void)0)
#define KI_SESSION_FRAME_SHOWN(vi, cpu, prepare, acquire, draw, sprites, hud, scroll) ((void)0)
#define KI_SESSION_CAPTURE_FRAME(cpu, draw, sprites, hud) 0

/* Logging. */
#define KI_SESSION_USB_QUIET(quiet) (quiet)
#define KI_SESSION_TELEMETRY(due) (due)
#define KI_SESSION_LOG_PREFIX "KIPF"
