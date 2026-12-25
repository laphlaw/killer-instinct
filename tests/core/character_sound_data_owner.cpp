#include "core/audio/character_sound_data.h"
#include "audio_data.h"
#include <cstddef>
static_assert(sizeof(KiAudioEntry) == 6 && offsetof(KiAudioEntry, offset) == 2 &&
                  offsetof(KiAudioEntry, count) == 4,
              "entry ABI");
static_assert(sizeof(KiAudioRange) == 4 && offsetof(KiAudioRange, count) == 2, "range ABI");
static_assert(sizeof(KiAudioSourceTable) == 12, "source metadata ABI");

extern "C" KiCharacterSoundDataView *sound_cpp_view(void) {
    static KiCharacterSoundDataView v = {ki_audio_entries, 539, ki_audio_commands,      823,
                                         ki_audio_ranges,  11,  ki_audio_source_tables, 11};
    return &v;
}

extern "C" unsigned sound_cpp_stage(void) {
    return ki_audio_stage_mountain_temple[0];
}
