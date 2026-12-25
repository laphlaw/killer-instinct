#include "platform/audio_events.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    KiAudioEventMapper mapper;
    const uint8_t music[] = {1, 2, 3, 4};
    ki_audio_event_mapper_reset(&mapper, music);
    const uint32_t initial_rng = mapper.rng;

    KiSoundEvent event = {.direct = 1, .source = 0x880029f0, .value = 99};
    KiAudioEventResult result = ki_audio_event_map(&mapper, NULL, &event);
    assert(result.status == KI_AUDIO_EVENT_COMMAND && result.command == 2);
    assert(!result.drew_random && mapper.rng == initial_rng);

    const KiAudioEntry entries[] = {{.selector = 7, .offset = 0, .count = 1}};
    const uint16_t commands[] = {2300};
    const KiAudioRange ranges[] = {{.start = 0, .count = 1}};
    KiCharacterSoundDataView view = {
        .entries = entries,
        .entry_count = 1,
        .commands = commands,
        .command_count = 1,
        .ranges = ranges,
        .range_count = 1,
    };
    event = (KiSoundEvent){.side = 1, .value = 8};
    result = ki_audio_event_map(&mapper, &view, &event);
    assert(result.status == KI_AUDIO_EVENT_MISSING && mapper.rng == initial_rng);

    event.value = 7;
    view.command_count = 0;
    result = ki_audio_event_map(&mapper, &view, &event);
    assert(result.status == KI_AUDIO_EVENT_INVALID_DATA && mapper.rng == initial_rng);

    view.command_count = 1;
    event.suppression = 1;
    result = ki_audio_event_map(&mapper, &view, &event);
    assert(result.status == KI_AUDIO_EVENT_SUPPRESSED && result.command == 4300);
    assert(result.drew_random && mapper.rng != initial_rng);
    puts("PASS sound routing, malformed bank bounds and suppression");
}
