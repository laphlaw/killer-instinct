#pragma once
#include "runtime/records.h"

enum { KI_N64_COMPACT_SLOT_BYTES = 512, KI_N64_COMPACT_HEADER_BYTES = 8 };

enum {
    KI_COMPACT_SCORES_BYTES = KI_RECORD_SCORE_ROWS * 6,
    KI_COMPACT_COMBO_BYTES = KI_RECORD_COMBO_ROWS * 7,
    KI_COMPACT_SPEED_BYTES = KI_RECORD_SPEED_ROWS * 4,
    KI_COMPACT_COMBO_START = KI_N64_COMPACT_HEADER_BYTES + KI_COMPACT_SCORES_BYTES,
    KI_COMPACT_SPEED_START = KI_COMPACT_COMBO_START + KI_RECORD_CHARACTERS * KI_COMPACT_COMBO_BYTES,
    KI_COMPACT_CLEARS = KI_COMPACT_SPEED_START + KI_COMPACT_SPEED_BYTES,
};

uint32_t ki_n64_compact_crc(const uint8_t *data, unsigned length);

/* One K4 slot. Its first EEPROM block contains the magic, generation and CRC32.
 * Write that block last to commit the slot. A zero header leaves it invalid.
 * The payload retains leaderboard fields and Arcade clear flags. The combo
 * character comes from the table index. Outputs stay untouched on failure. */
bool ki_n64_compact_records_encode(uint8_t *out, const KiRecords *records, uint16_t sequence);
bool ki_n64_compact_records_decode(KiRecords *out, uint16_t *sequence, const uint8_t *in);
