#include "records_compact.h"
#include <string.h>

enum {
    SLOT_MAGIC = 0x4b34, /* K4 */
    SEQUENCE_OFFSET = 2,
    CHECKSUM_OFFSET = 4,
    SCORE_ROW_BYTES = 6,
    COMBO_ROW_BYTES = 7,
    SPEED_ROW_BYTES = 4,
    SCORE_START = KI_N64_COMPACT_HEADER_BYTES,
    COMBO_START = SCORE_START + KI_RECORD_SCORE_ROWS * SCORE_ROW_BYTES,
    SPEED_START = COMBO_START + KI_RECORD_CHARACTERS * KI_RECORD_COMBO_ROWS * COMBO_ROW_BYTES,
    CLEARS_OFFSET = SPEED_START + KI_RECORD_SPEED_ROWS * SPEED_ROW_BYTES,
    PAYLOAD_END = CLEARS_OFFSET + 2,
    INITIALS_BASE = 37,
    INITIALS_LIMIT = INITIALS_BASE * INITIALS_BASE * INITIALS_BASE,
};

_Static_assert((int)CLEARS_OFFSET == (int)KI_COMPACT_CLEARS &&
                   (int)COMBO_START == (int)KI_COMPACT_COMBO_START &&
                   (int)SPEED_START == (int)KI_COMPACT_SPEED_START,
               "Split layout differs from K4");
_Static_assert(PAYLOAD_END <= (int)KI_N64_COMPACT_SLOT_BYTES, "Compact records must fit the slot");
_Static_assert(INITIALS_LIMIT <= UINT16_MAX, "Three initials must fit 16 bits");

static uint16_t read16(const uint8_t *p) {
    return (uint16_t)((unsigned)p[0] << 8 | p[1]);
}

static uint32_t read32(const uint8_t *p) {
    return (uint32_t)read16(p) << 16 | read16(p + 2);
}

static void write16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write32(uint8_t *p, uint32_t value) {
    write16(p, (uint16_t)(value >> 16));
    write16(p + 2, (uint16_t)value);
}

static uint32_t crc32(const uint8_t *slot, unsigned length, bool skip_checksum) {
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < length; ++i) {
        crc ^=
            skip_checksum && i >= CHECKSUM_OFFSET && i < KI_N64_COMPACT_HEADER_BYTES ? 0 : slot[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

uint32_t ki_n64_compact_crc(const uint8_t *data, unsigned length) {
    return crc32(data, length, false);
}

static uint32_t checksum(const uint8_t *slot) {
    return crc32(slot, KI_N64_COMPACT_SLOT_BYTES, true);
}

static uint16_t pack_initials(const char initials[4]) {
    unsigned value = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const char c = initials[i];
        unsigned digit = 0;
        if (c >= 'A' && c <= 'Z') {
            digit = (unsigned)(c - 'A') + 1;
        } else if (c >= '0' && c <= '9') {
            digit = (unsigned)(c - '0') + 27;
        }
        value = INITIALS_BASE * value + digit;
    }
    return (uint16_t)value;
}

static bool unpack_initials(char initials[4], const uint8_t *p, bool occupied) {
    static const char alphabet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    unsigned value = read16(p);
    if (!occupied || value >= INITIALS_LIMIT) {
        return !occupied && value == 0;
    }
    for (unsigned i = 3; i > 0; --i) {
        initials[i - 1] = alphabet[value % INITIALS_BASE];
        value /= INITIALS_BASE;
    }
    return true;
}

static bool empty_initials(const char initials[4]) {
    return !initials[0] && !initials[1] && !initials[2] && !initials[3];
}

static bool records_valid(const KiRecords *records) {
    if (records->arcade_clears & ~KI_RECORD_ARCADE_CLEAR_MASK ||
        !ki_records_speed_valid(records->speed)) {
        return false;
    }
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        const KiRecord *row = &records->scores[i];
        if (!row->score) {
            if (!empty_initials(row->initials)) {
                return false;
            }
        } else if (!ki_record_initials_valid(row->initials) ||
                   (i && (!row[-1].score || !ki_records_at_least(row[-1].score, row->score)))) {
            return false;
        }
    }
    for (unsigned character = 0; character < KI_RECORD_CHARACTERS; ++character) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            const KiRecord *row = &records->combos[character][i];
            if (!row->hits) {
                if (row->amount || !empty_initials(row->initials)) {
                    return false;
                }
            } else if (row->hits < 3 || row->hits > UINT8_MAX || row->character != character ||
                       !ki_record_initials_valid(row->initials) ||
                       (i && (row[-1].hits < row->hits ||
                              (row[-1].hits == row->hits &&
                               !ki_records_at_least(row[-1].amount, row->amount))))) {
                return false;
            }
        }
    }
    return true;
}

bool ki_n64_compact_records_encode(uint8_t *out, const KiRecords *records, uint16_t sequence) {
    if (!out || !records || !records_valid(records)) {
        return false;
    }
    uint8_t slot[KI_N64_COMPACT_SLOT_BYTES] = {0};
    write16(slot, SLOT_MAGIC);
    write16(slot + SEQUENCE_OFFSET, sequence);
    uint8_t *p = slot + SCORE_START;
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i, p += SCORE_ROW_BYTES) {
        const KiRecord *row = &records->scores[i];
        write32(p, row->score);
        write16(p + 4, pack_initials(row->initials));
    }
    for (unsigned character = 0; character < KI_RECORD_CHARACTERS; ++character) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i, p += COMBO_ROW_BYTES) {
            const KiRecord *row = &records->combos[character][i];
            write32(p, row->amount);
            p[4] = (uint8_t)row->hits;
            write16(p + 5, pack_initials(row->initials));
        }
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i, p += SPEED_ROW_BYTES) {
        const KiSpeedRecord *row = &records->speed[i];
        write16(p, row->centiseconds);
        write16(p + 2, pack_initials(row->initials));
    }
    write16(p, records->arcade_clears);
    write32(slot + CHECKSUM_OFFSET, checksum(slot));
    memcpy(out, slot, sizeof slot);
    return true;
}

bool ki_n64_compact_records_decode(KiRecords *out, uint16_t *sequence, const uint8_t *in) {
    if (!out || !sequence || !in || read16(in) != SLOT_MAGIC ||
        read32(in + CHECKSUM_OFFSET) != checksum(in)) {
        return false;
    }
    for (unsigned i = PAYLOAD_END; i < KI_N64_COMPACT_SLOT_BYTES; ++i) {
        if (in[i]) {
            return false;
        }
    }
    KiRecords records = {.arcade_clears = read16(in + CLEARS_OFFSET)};
    const uint8_t *p = in + SCORE_START;
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i, p += SCORE_ROW_BYTES) {
        KiRecord *row = &records.scores[i];
        row->score = read32(p);
        if (!unpack_initials(row->initials, p + 4, row->score != 0)) {
            return false;
        }
    }
    for (unsigned character = 0; character < KI_RECORD_CHARACTERS; ++character) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i, p += COMBO_ROW_BYTES) {
            KiRecord *row = &records.combos[character][i];
            row->amount = read32(p);
            row->hits = p[4];
            if (row->hits) {
                row->character = character;
            }
            if (!unpack_initials(row->initials, p + 5, row->hits != 0)) {
                return false;
            }
        }
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i, p += SPEED_ROW_BYTES) {
        KiSpeedRecord *row = &records.speed[i];
        row->centiseconds = read16(p);
        if (!unpack_initials(row->initials, p + 2, row->centiseconds != 0)) {
            return false;
        }
    }
    if (!records_valid(&records)) {
        return false;
    }
    const uint16_t generation = read16(in + SEQUENCE_OFFSET);
    *out = records;
    *sequence = generation;
    return true;
}
