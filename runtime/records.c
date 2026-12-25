/* Ranks cabinet records and validates player initials. */
#include "records.h"
#include <string.h>

void ki_records_init(KiRecords *records) {
    static const unsigned scores[KI_RECORD_SCORE_ROWS] = {50000, 40000, 30000, 20000, 10000,
                                                          5000,  4000,  3000,  2000,  1000};
    memset(records, 0, sizeof(*records));
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        records->scores[i] = (KiRecord){.score = scores[i], .initials = "AAA"};
    }
    ki_records_fill_combo_defaults(records);
}

void ki_records_fill_combo_defaults(KiRecords *records) {
    /* Older saves omit unearned rows. Loading them clears the factory table;
     * restore only missing combo slots, retaining every earned row and score. */
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            if (!records->combos[c][i].hits) {
                records->combos[c][i] = (KiRecord){.hits = 3, .character = c, .initials = "AAA"};
            }
        }
    }
}

bool ki_record_initials_valid(const char initials[4]) {
    if (initials[3]) {
        return false;
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned c = (unsigned char)initials[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ')) {
            return false;
        }
    }
    return true;
}

bool ki_records_speed_valid(const KiSpeedRecord *rows) {
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        const KiSpeedRecord *row = &rows[i];
        if (!row->centiseconds) {
            if (row->initials[0] || row->initials[1] || row->initials[2] || row->initials[3]) {
                return false;
            }
        } else if (!ki_record_initials_valid(row->initials) ||
                   (i &&
                    (!rows[i - 1].centiseconds || rows[i - 1].centiseconds > row->centiseconds))) {
            return false;
        }
    }
    return true;
}

static unsigned speed_position(const KiSpeedRecord *rows, unsigned centiseconds) {
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        if (!rows[i].centiseconds || centiseconds <= rows[i].centiseconds) {
            return i;
        }
    }
    return KI_RECORD_SPEED_ROWS;
}

/* Original2df18: descending score; per-character combos compare hits first,
 * then combo amount. An equal candidate precedes the retained row. */
static unsigned position(const KiRecord *rows, unsigned count, const KiRecord *entry, bool combo) {
    for (unsigned i = 0; i < count; ++i) {
        if (combo ? !rows[i].hits || entry->hits > rows[i].hits ||
                        (entry->hits == rows[i].hits &&
                         ki_records_at_least(entry->amount, rows[i].amount))
                  : !rows[i].score || ki_records_at_least(entry->score, rows[i].score)) {
            return i;
        }
    }
    return count;
}

unsigned ki_records_qualifies(const KiRecords *records, const KiRecord *entry) {
    if (!records || entry->character >= KI_RECORD_CHARACTERS || entry->hits > 255) {
        return 0;
    }
    unsigned flags = 0;
    if (entry->score &&
        position(records->scores, KI_RECORD_SCORE_ROWS, entry, false) < KI_RECORD_SCORE_ROWS) {
        flags |= KI_RECORD_SCORE;
    }
    if (entry->hits >= 3 && position(records->combos[entry->character], KI_RECORD_COMBO_ROWS, entry,
                                     true) < KI_RECORD_COMBO_ROWS) {
        flags |= KI_RECORD_COMBO;
    }
    if (entry->centiseconds &&
        speed_position(records->speed, entry->centiseconds) < KI_RECORD_SPEED_ROWS) {
        flags |= KI_RECORD_SPEED;
    }
    return flags;
}

static void insert(KiRecord *rows, unsigned count, const KiRecord *entry, bool combo) {
    unsigned at = position(rows, count, entry, combo);
    if (at == count) {
        return;
    }
    memmove(rows + at + 1, rows + at, (count - at - 1) * sizeof(*rows));
    rows[at] = *entry;
    rows[at].centiseconds = 0;
}

unsigned ki_records_submit(KiRecords *records, const KiRecord *entry) {
    if (!ki_record_initials_valid(entry->initials)) {
        return 0;
    }
    unsigned flags = ki_records_qualifies(records, entry);
    if (flags & KI_RECORD_SCORE) {
        insert(records->scores, KI_RECORD_SCORE_ROWS, entry, false);
    }
    if (flags & KI_RECORD_COMBO) {
        insert(records->combos[entry->character], KI_RECORD_COMBO_ROWS, entry, true);
    }
    if (flags & KI_RECORD_SPEED) {
        unsigned at = speed_position(records->speed, entry->centiseconds);
        KiSpeedRecord *row = &records->speed[at];
        memmove(row + 1, row, (KI_RECORD_SPEED_ROWS - at - 1) * sizeof(*row));
        row->centiseconds = entry->centiseconds;
        memcpy(row->initials, entry->initials, sizeof row->initials);
    }
    if (flags) {
        records->dirty = true;
    }
    return flags;
}
