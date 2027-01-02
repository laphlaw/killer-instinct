/* Disabled diagnostics must not evaluate observer arguments, and an expression
 * that is also game work must run exactly once. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "platform/n64/src/audio/audio_handoff_trace.h"
#include "platform/n64/src/diagnostics/boot_trace.h"
#include "platform/n64/src/diagnostics/finisher_replays.h"
#include "platform/n64/src/diagnostics/finisher_replay_driver.h"
#include "platform/n64/src/runtime/boot/boot_policy.h"
#include "platform/n64/src/diagnostics/profiling/stage_profile.h"
#include "platform/n64/src/diagnostics/session/session_hooks.h"

static unsigned calls;

static unsigned work(unsigned value) {
    ++calls;
    return value;
}

int main(void) {
    /* Observers. */
    KI_SESSION_START(work(1), work(1), work(1));
    KI_SESSION_CONTROLLERS(work(1), work(1), work(1), work(1), work(1));
    KI_SESSION_SOUND(work(1));
    KI_SESSION_FRAME_SHOWN(work(1), work(1), work(1), work(1), work(1), work(1), work(1), work(1));
    assert(!KI_SESSION_CAPTURE_FRAME(work(1), work(1), work(1), work(1)));
    KI_BOOT_TRACE("label", work(1));
    KI_BOOT_AUDIO_TRACE("label", work(1));
    KI_BOOT_BEGIN();
    KI_BOOT_NOTE(work(1));
    KI_BOOT_AUDIO_AFTER_BANK(work(1));
    KI_BOOT_AUDIO_FAILED();
    KI_BOOT_ARENA_TRACING(work(1));
    KI_BOOT_AUDIO_TRACING(work(1));
    KI_BOOT_CLEAR_ERROR();
    assert(KI_BOOT_ERROR() == 0);
    KI_AUDIO_TRACE(submit((const int16_t *)(uintptr_t)work(1), work(1)));
    KI_FINISHER_REPLAY_ARM(work(1), work(1));
    KI_FINISHER_REPLAY_POSE(work(1), work(1), work(1), work(1), work(1));
    KI_SP_FRAME(work(1), work(1));
    assert(calls == 0);

    /* Hooks that could leave the loop never do, and drop their statement. */
    unsigned frames = 0;
    for (unsigned i = 0; i < 3; ++i) {
        KI_SESSION_BETWEEN_BOUTS(work(1), work(1), work(1), work(1), continue);
        KI_SESSION_TICK_INPUT(work(1), {
            work(1);
            break;
        });
        KI_SESSION_CPU_STEP(work(0), work(1), break);
        KI_SESSION_TICK_DONE(work(1), work(1), break);
        KI_SESSION_FRAME_READY(continue);
        ++frames;
    }
    assert(frames == 3 && calls == 0);

    /* Wrapped game work. */
    assert(KI_SESSION_RAW_INPUT(work(7)) == 7 && calls == 1);
    assert(KI_SESSION_PRESSED(work(8)) == 8 && calls == 2);
    assert(KI_SESSION_USB_QUIET(work(1)) && calls == 3);
    assert(!KI_SESSION_TELEMETRY(work(0)) && calls == 4);
    KI_SP_VOID(1, KI_SP_SKY, work(1));
    assert(calls == 5);
    assert(KI_SP_VALUE(1, KI_SP_SKY, work(9)) == 9 && calls == 6);
    KI_BOOT_AUDIO_BEFORE_ARENA(work(1));
    assert(calls == 7);
    assert(KI_SESSION_CPU_ENABLED(work(2)) == 2 && calls == 8);
    assert(KI_SESSION_CPU_RUN(work, 7) == 7 && calls == 9);
    KI_SP_RECORD(1, KI_SP_OBJECTS, work(1));
    assert(KI_SESSION_ARCADE_OPENING && !strcmp(KI_SESSION_LOG_PREFIX, "KIPF"));
    puts("PASS disabled diagnostic hooks");
    return 0;
}
