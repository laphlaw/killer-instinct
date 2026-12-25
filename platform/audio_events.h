#ifndef KI_PLATFORM_AUDIO_EVENTS_H
#define KI_PLATFORM_AUDIO_EVENTS_H
#include "core/audio/sound.h"
#include "core/audio/character_sound_data.h"
#include "core/simulation/simulation.h"

/* Presentation-only port of the existing Mac event dispatcher. This separate
 * reproducible stream is provisional: it does not reproduce original CP0 timing
 * or modify KiGame/gameplay randomness. No device, generated bank or allocation
 * is owned here. Caller supplies stable typed tables and one explicit state. */
typedef struct {
    uint32_t rng;
    uint8_t stage_music[4];
} KiAudioEventMapper;

typedef enum {
    KI_AUDIO_EVENT_COMMAND,
    KI_AUDIO_EVENT_IGNORED,
    KI_AUDIO_EVENT_SOURCE_SILENT,
    KI_AUDIO_EVENT_MISSING,
    KI_AUDIO_EVENT_SUPPRESSED,
    KI_AUDIO_EVENT_INVALID_DATA
} KiAudioEventStatus;

typedef struct {
    KiAudioEventStatus status;
    uint32_t command; /* Selected value before suppression; only COMMAND is sent. */
    unsigned choices;
    bool drew_random;
} KiAudioEventResult;

static inline void ki_audio_event_mapper_stage_music(KiAudioEventMapper *state,
                                                     const uint8_t stage_music[4]) {
    for (unsigned i = 0; i < 4; ++i) {
        state->stage_music[i] = stage_music[i];
    }
}

/* Reset does not emit the selection command9 or stage startup command: those
 * lifecycle/device actions remain caller-owned, exactly as in the Mac frontend. */
static inline void ki_audio_event_mapper_reset(KiAudioEventMapper *state,
                                               const uint8_t stage_music[4]) {
    state->rng = UINT32_C(0x41554449);
    ki_audio_event_mapper_stage_music(state, stage_music);
}

/* View.sources is unused; entries/commands/ranges reuse existing generated
 * audio_data.h payload types. Direct commands and selector0 need no tables.
 * Invalid table extents are rejected before a draw; no guessed fallback sound.
 * Result classification replaces Mac's counters/logging, leaving policy to the
 * platform. Missing/ignored/source-silent never draw; matched selectors always
 * draw once, including count1 and selectors subsequently suppressed. */
static inline KiAudioEventResult ki_audio_event_map(KiAudioEventMapper *state,
                                                    const KiCharacterSoundDataView *view,
                                                    const KiSoundEvent *event) {
    KiAudioEventResult result = {KI_AUDIO_EVENT_INVALID_DATA, 0, 1, false};
    if (!state || !event) {
        return result;
    }
    result.command = event->value;
    if (event->direct) {
        if (event->source == UINT32_C(0x880029f0)) {
            result.command = state->stage_music[1];
        }
        if (event->source == UINT32_C(0x88006fa4) || event->source == UINT32_C(0x8800abd0)) {
            result.command = state->stage_music[3];
        }
    } else {
        if (!event->value) {
            result.status = KI_AUDIO_EVENT_IGNORED;
            return result;
        }
        if (!view) {
            return result;
        }
        if (event->character >= view->range_count) {
            result.status = KI_AUDIO_EVENT_IGNORED;
            return result;
        }
        if (!view->ranges) {
            return result;
        }
        const KiAudioRange *range = &view->ranges[event->character];
        if (range->start > view->entry_count || range->count > view->entry_count - range->start ||
            (range->count && !view->entries)) {
            return result;
        }
        const KiAudioEntry *entry = NULL;
        for (size_t i = range->start; i < (size_t)range->start + range->count; ++i) {
            if (view->entries[i].selector == event->value) {
                entry = &view->entries[i];
                break;
            }
        }
        if (!entry) {
            result.status = ((event->character == KI_CHARACTER_EYEDOL ||
                              event->character == KI_CHARACTER_SABREWULF) &&
                             event->source == UINT32_C(0x8800a69c) && event->value == 9)
                                ? KI_AUDIO_EVENT_SOURCE_SILENT
                                : KI_AUDIO_EVENT_MISSING;
            return result;
        }
        if (!entry->count || entry->offset > view->command_count ||
            entry->count > view->command_count - entry->offset || !view->commands) {
            return result;
        }
        state->rng ^= state->rng << 13;
        state->rng ^= state->rng >> 17;
        state->rng ^= state->rng << 5;
        result.drew_random = true;
        result.choices = entry->count;
        result.command = (uint32_t)view->commands[entry->offset + state->rng % entry->count] +
                         (uint32_t)event->side * 2000u;
    }
    result.status = result.command >= 4000 && event->suppression ? KI_AUDIO_EVENT_SUPPRESSED
                                                                 : KI_AUDIO_EVENT_COMMAND;
    return result;
}
#endif
