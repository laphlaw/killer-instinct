/* RAW background commands stay off however much memory is free, and leave the
 * state a full heap left before the lock: refused, with the other options on. */
#include <assert.h>
#include <stdio.h>
#include "platform/n64/src/arenas/flat/background_controls.h"

static unsigned allocations, releases;

bool ki_n64_bg_raw_storage(unsigned on) {
    ++*(on ? &allocations : &releases);
    return true;
}

static void check_refused(void) {
    assert(!ki_n64_bg_controls_get(KI_BG_RAW));
    assert(ki_n64_bg_controls_error());
    assert(ki_n64_bg_controls_get(KI_BG_HALF_MODE) == KI_BG_HALF_DOMAIN7);
    assert(ki_n64_bg_controls_get(KI_BG_PIPELINE) && ki_n64_bg_controls_get(KI_BG_DIRECT) &&
           ki_n64_bg_controls_get(KI_BG_SKULL_CHAMBER));
    assert(!allocations);
}

int main(void) {
    /* Boot: requested until the first flat arena asks for it. */
    assert(ki_n64_bg_controls_get(KI_BG_RAW) && !ki_n64_bg_controls_error());
    assert(!ki_n64_bg_controls_try_set(KI_BG_RAW, 1));
    check_refused();
    assert(ki_n64_bg_controls_epoch() == 2);

    /* Menu: selecting RAW, the recommended preset, and baseline. */
    ki_n64_bg_controls_set(KI_BG_RAW, 1);
    check_refused();
    ki_n64_bg_controls_preset(1);
    check_refused();
    ki_n64_bg_controls_preset(0);
    assert(releases == 1 && !ki_n64_bg_controls_error());
    ki_n64_bg_controls_preset(1);
    check_refused();
    puts("RAW background commands locked off");
}
