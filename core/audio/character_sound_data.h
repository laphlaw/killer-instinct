/* Read access to the arcade's character sound tables for the selector, given
 * the tables as compact arrays. The game does not use it yet; tests do. */

#ifndef KI_CHARACTER_SOUND_DATA_H
#define KI_CHARACTER_SOUND_DATA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The compact table layout used by the generated sound data. */
typedef struct {
    uint16_t selector, offset, count;
} KiAudioEntry;

typedef struct {
    uint16_t start, count;
} KiAudioRange;

typedef struct {
    uint32_t start, terminator;
    uint16_t terminator_value;
    uint8_t original_id;
} KiAudioSourceTable;

typedef struct {
    const KiAudioEntry *entries;
    size_t entry_count;
    const uint16_t *commands;
    size_t command_count;
    const KiAudioRange *ranges;
    size_t range_count;
    const KiAudioSourceTable *sources;
    size_t source_count;
} KiCharacterSoundDataView;
#ifdef __cplusplus
extern "C" {
#endif
/* The readers take a KiCharacterSoundDataView as context; core includes no
 * generated table itself. The caller's array sizes must be accurate and the
 * data must not change during a call. Every call validates the whole view
 * first and returns false if any table overlaps, overflows or is malformed;
 * this is the port's own check, not something the arcade does.
 * Only the eleven character roots at 0x88033d70 + 4*ID, their rows and the
 * row terminators can be read; the neighbouring Spinal and Eyedol data
 * cannot. Addresses are computed from each table's start and the row
 * counts. On false nothing is written. A NULL context returns false. */
bool ki_character_sound_data_valid(const KiCharacterSoundDataView *);
bool ki_character_sound_data_read32(void *, uint32_t, uint32_t *);
bool ki_character_sound_data_read16(void *, uint32_t, uint16_t *);
#ifdef __cplusplus
}
#endif
#endif
