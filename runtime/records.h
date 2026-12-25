#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Local native cabinet records. Gameplay continues to own score/combo awards.
 * Original40e90: ten score rows, five combo rows per character. */
enum {
    KI_RECORD_SCORE_ROWS = 10,
    KI_RECORD_COMBO_ROWS = 5,
    KI_RECORD_SPEED_ROWS = 10,
    KI_RECORD_CHARACTERS = 11,
    KI_RECORD_SCORE = 1,
    KI_RECORD_COMBO = 2,
    KI_RECORD_SPEED = 4,
    KI_RECORD_ARCADE_CLEAR_MASK = (1u << KI_RECORD_CHARACTERS) - 1
};

typedef struct {
    uint32_t score, amount;
    unsigned hits, character;
    char initials[4];
    uint16_t centiseconds;
} KiRecord;

typedef struct {
    uint16_t centiseconds;
    char initials[4];
} KiSpeedRecord;

typedef struct {
    KiRecord scores[KI_RECORD_SCORE_ROWS];
    KiRecord combos[KI_RECORD_CHARACTERS][KI_RECORD_COMBO_ROWS];
    KiSpeedRecord speed[KI_RECORD_SPEED_ROWS];
    bool dirty;
    uint16_t arcade_clears;
} KiRecords;

/* Original signed amount/score comparisons without implementation-defined casts. */
static inline bool ki_records_at_least(uint32_t candidate, uint32_t row) {
    return (candidate ^ UINT32_C(0x80000000)) >= (row ^ UINT32_C(0x80000000));
}

bool ki_record_initials_valid(const char initials[4]);
bool ki_records_speed_valid(const KiSpeedRecord *rows);
/* Original2ed38 factory cabinet defaults; call before loading a saved cabinet. */
void ki_records_init(KiRecords *);
/* Cabinet-only legacy-save backfill; preserves earned rows, scores and dirty. */
void ki_records_fill_combo_defaults(KiRecords *);
unsigned ki_records_qualifies(const KiRecords *, const KiRecord *);
unsigned ki_records_submit(KiRecords *, const KiRecord *);
