/* Original scene83 cue provenance stays scoped to 88029f48/5432. */
#include "platform/desktop/game/audio.h"
#include <cassert>
#include <cstring>

int main(int argc, char **argv) {
    assert(argc == 4);
    assert(ki_audio_init(argv[1], false, argv[2], nullptr));
    ki_audio_enhanced_attract(strcmp(argv[3], "original") != 0);
    const uint8_t silent[4] = {0, 0, 0, 0};
    ki_audio_reset(silent, false);
    for (unsigned tick = 0; tick < 520; ++tick) {
        if (tick == 60) {
            KiSoundEvent e = {};
            e.tick = tick;
            e.direct = 1;
            e.value = 5432;
            e.source = !strcmp(argv[3], "foreign") ? 0x880007e4 : 0x88029f48;
            ki_audio_event(nullptr, &e);
        }
        if (tick == 120) {
            if (!strcmp(argv[3], "disable")) {
                ki_audio_enhanced_attract(false);
            }
            if (!strcmp(argv[3], "reset")) {
                ki_audio_reset(silent, false);
            }
            if (!strcmp(argv[3], "stop")) {
                KiSoundEvent e = {};
                e.tick = tick;
                e.direct = 1;
                ki_audio_event(nullptr, &e);
            }
        }
        ki_audio_tick();
    }
    ki_audio_finish();
}
