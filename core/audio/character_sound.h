/* The arcade's character sound selector (0x88003d7c): finds a character's
 * row for a command and picks one of its voice variants at random. The game
 * does not call it yet; the raw script tests do. */

#ifndef KI_CHARACTER_SOUND_H
#define KI_CHARACTER_SOUND_H
#include "core/ai/cpu_ai.h"
typedef bool (*KiCharacterSoundRead32)(void *, uint32_t, uint32_t *);
typedef bool (*KiCharacterSoundRead16)(void *, uint32_t, uint16_t *);

typedef enum {
    KI_CHARACTER_SOUND_UNRUN,
    KI_CHARACTER_SOUND_SILENT,
    KI_CHARACTER_SOUND_SELECTED,
    KI_CHARACTER_SOUND_STOPPED
} KiCharacterSoundStatus;

typedef enum {
    KI_CHARACTER_SOUND_NONE,
    KI_CHARACTER_SOUND_DATA,
    KI_CHARACTER_SOUND_RANDOM,
    KI_CHARACTER_SOUND_ALIGNMENT,
    KI_CHARACTER_SOUND_COUNT_DOMAIN
} KiCharacterSoundStop;

typedef struct {
    KiCharacterSoundStatus status;
    KiCharacterSoundStop stop;
    uint32_t source_pc, read_address, row_cursor;
    unsigned read_width, completed_reads, successful_draws;
    int32_t count;             /* Last count read (signed), zero before any. */
    uint32_t selected_command; /* Valid only when SELECTED. */
} KiCharacterSoundResult;

/* 0x88003d7c: select a sound. original_character is the arcade ID, command
 * the script's 16-bit operand, and a nonzero side adds 2000 to the result.
 * Only the eleven character tables are supported; the readers supply them.
 * A NULL reader or a false read stops at that load. Command 0 is SILENT
 * before anything is read.
 * The rows are scanned by signed ID and count. A count of zero or less stops
 * (at 0x88003db0 or 0x88003dec): the arcade would loop or divide by zero
 * there, which the port does not model. A matching row always draws once
 * (0x88003ddc), even with one variant, then rereads the count (0x88003de8)
 * and the chosen command (0x88003e00). A stop after the draw keeps the draw;
 * restore the RNG before retrying. An odd address stops before the read.
 * The scan has no limit. SELECTED ends at 0x88003e08; SILENT at
 * 0x88003f5c. Playing or muting the sound is up to the caller. */
KiCharacterSoundResult
ki_character_sound_select_checked(uint8_t original_character, uint16_t command, uint32_t side,
                                  KiCharacterSoundRead32, KiCharacterSoundRead16,
                                  void *read_context, KiCpuAiRandomChecked, void *random_context);
#endif
