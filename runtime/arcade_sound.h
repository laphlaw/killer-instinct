/* The arcade chooses fighter sound variants on the simulation's random
 * stream at 03DE4. Presentation may be muted or absent. */
#pragma once
#include "core/audio/sound.h"
#include "build/generated/audio_data.h"

typedef struct {
    uint32_t (*random)(void *);
    void *random_context;
    KiSoundSink sink;
    void *context;
} KiArcadeSound;

static void arcade_sound(void *context, const KiSoundEvent *event) {
    const KiArcadeSound *s = context;
    KiSoundEvent output = *event;
    if (!event->direct) {
        if (!event->value || event->character >= sizeof ki_audio_ranges / sizeof *ki_audio_ranges) {
            return;
        }
        KiAudioRange range = ki_audio_ranges[event->character];
        unsigned i = range.start, end = i + range.count;
        while (i < end && ki_audio_entries[i].selector != event->value) {
            ++i;
        }
        if (i == end || !ki_audio_entries[i].count) {
            return;
        }
        KiAudioEntry entry = ki_audio_entries[i];
        /* Even a single choice consumes one draw. */
        unsigned index = entry.offset + s->random(s->random_context) % entry.count;
        output.value = (uint16_t)(ki_audio_commands[index] + event->side * 2000u);
        output.direct = 1;
    }
    if (s->sink) {
        s->sink(s->context, &output);
    }
}
