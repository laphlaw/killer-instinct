#include "platform/desktop/game/audio.h"
#include <cassert>
#include <cstdlib>

/* args: assets out.wav voice_tick(-1 none) ticks [logo_tick]: the attract theme
 * from tick 60, the narration, and the Killer Instinct logo's cue (3360). */
static void cue(unsigned tick, unsigned source, unsigned value) {
    KiSoundEvent e = {};
    e.tick = tick;
    e.direct = 1;
    e.source = source;
    e.value = value;
    ki_audio_event(nullptr, &e);
}

int main(int c, char **v) {
    assert(c == 5 || c == 6);
    assert(ki_audio_init(v[1], false, v[2], nullptr));
    ki_audio_enhanced_attract(true);
    const uint8_t silent[4] = {0, 0, 0, 0};
    ki_audio_reset(silent, false);
    int voice = atoi(v[3]), n = atoi(v[4]), logo = c == 6 ? atoi(v[5]) : -1;
    for (int t = 0; t < n; ++t) {
        if (t == 60) {
            cue(t, 0x88022e6c, 9);
            cue(t, 0, 0);
            cue(t, 0x88029f48, 35);
        }
        if (t == voice) {
            cue(t, 0x88029f48, 5432);
        }
        if (t == logo) {
            cue(t, 0x88029f48, 3360);
        }
        ki_audio_tick();
    }
    ki_audio_finish();
}
