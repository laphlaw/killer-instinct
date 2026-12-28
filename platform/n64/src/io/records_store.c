#include "records_store.h"
#include "records_split.h"
#include "records_compact.h"
#include "core/render/hud_state.h"
#include <string.h>

#ifdef KI_N64_RECORDS_TEST
#include "records_store_test_api.h"
#else
#include <libdragon.h>
#endif
enum {
    EEPROM_PORT = 4,
    EEPROM_BLOCK_BYTES = 8,
    EEPROM_WRITE_ATTEMPTS = 3,
    EEPROM_SETTLE_MS = 30,
    SETTINGS_BYTES = KI_N64_SETTINGS_END - KI_N64_SETTINGS_START,
    SCAN_BLOCKS_PER_FRAME = 6,
};

typedef struct {
    uint8_t bytes[KI_N64_RECORDS_BUFFER_BYTES];
    size_t offset, length, cursor;
    uint64_t sent_at;
    unsigned attempts;
    bool active, verifying, failed;
    uint32_t settings_errors;
    bool checking_snapshot;
} KiN64EepromWrite;

static KiN64EepromWrite eeprom_save;
static uint64_t settings_notice_until, settings_retry_at;

/* Settings callers release their dirty flag when a write is queued. Keep
 * failed values for one delayed retry. A newer edit supersedes its copy. */
static struct {
    uint8_t bytes[SETTINGS_BYTES];
    uint8_t lengths[SETTINGS_BYTES / EEPROM_BLOCK_BYTES];
    uint64_t due;
    bool retrying;
} deferred;

static void settings_failure(void) {
    if (!settings_notice_until) {
        settings_notice_until = get_ticks() + 3 * TICKS_PER_SECOND;
    }
}

bool ki_n64_settings_notice(void) {
    return settings_notice_until && get_ticks() < settings_notice_until;
}

static struct {
    KiN64RecordsStore *owner;
    uint8_t blocks[KI_N64_RECORDS_BUFFER_BYTES / EEPROM_BLOCK_BYTES];
    uint8_t image[KI_SPLIT_SETTINGS * EEPROM_BLOCK_BYTES];
    unsigned scanned;
    bool publishing;
} split;

// Unlike the SDK cache, this reports the bytes and receive flags from the cart.
static bool read_block(uint8_t block, uint8_t data[EEPROM_BLOCK_BYTES]) {
    uint8_t input[JOYBUS_BLOCK_SIZE] = {0};
    uint8_t output[JOYBUS_BLOCK_SIZE];
    input[EEPROM_PORT] = 2;
    input[EEPROM_PORT + 1] = EEPROM_BLOCK_BYTES;
    input[EEPROM_PORT + 2] = 4;
    input[EEPROM_PORT + 3] = block;
    input[EEPROM_PORT + 4 + EEPROM_BLOCK_BYTES] = 0xfe;
    input[JOYBUS_BLOCK_SIZE - 1] = 1;
    joybus_exec(input, output);
    if (output[EEPROM_PORT + 1] & 0xc0) {
        return false;
    }
    memcpy(data, output + EEPROM_PORT + 4, EEPROM_BLOCK_BYTES);
    return true;
}

static int chip_ready(void) {
    uint8_t command = 0, response[3] = {255, 255, 255};
    joybus_exec_cmd(EEPROM_PORT, 1, 3, &command, response);
    unsigned id = (unsigned)response[0] << 8 | response[1];
    if (id != JOYBUS_IDENTIFIER_CART_EEPROM_16KBIT) {
        return -1;
    }
    return !(response[2] & JOYBUS_IDENTIFY_STATUS_EEPROM_BUSY);
}

bool ki_n64_eeprom_read(void *destination, size_t offset, size_t length) {
    if (offset % EEPROM_BLOCK_BYTES || length % EEPROM_BLOCK_BYTES ||
        length > KI_N64_RECORDS_EEPROM_BYTES || offset > KI_N64_RECORDS_EEPROM_BYTES - length) {
        return false;
    }
    uint8_t *bytes = destination;
    for (size_t i = 0; i < length; i += EEPROM_BLOCK_BYTES) {
        unsigned block = (offset + i) / EEPROM_BLOCK_BYTES;
        if (!read_block((uint8_t)block, bytes + i)) {
            if (offset >= KI_N64_SETTINGS_START) {
                settings_retry_at = get_ticks() + 5 * TICKS_PER_SECOND;
            }
            memset(destination, 0, length);
            return false;
        }
    }
    return true;
}

bool ki_n64_eeprom_write(const void *source, size_t offset, size_t length) {
    if (eeprom_save.active || !length || length > sizeof eeprom_save.bytes ||
        length % EEPROM_BLOCK_BYTES || offset % EEPROM_BLOCK_BYTES ||
        offset > KI_N64_SETTINGS_END - length || chip_ready() != 1) {
        return false;
    }
    if (offset >= KI_N64_SETTINGS_START) {
        deferred.lengths[(offset - KI_N64_SETTINGS_START) / EEPROM_BLOCK_BYTES] = 0;
        deferred.retrying = false;
    }
    split.owner = NULL;
    memcpy(eeprom_save.bytes, source, length);
    eeprom_save.offset = offset;
    eeprom_save.length = length;
    eeprom_save.cursor = 0;
    eeprom_save.attempts = 0;
    eeprom_save.active = true;
    eeprom_save.verifying = false;
    eeprom_save.failed = false;
    eeprom_save.checking_snapshot = false;
    return true;
}

static uint32_t settings_error_bit(size_t offset) {
    return UINT32_C(1) << ((offset - KI_N64_SETTINGS_START) / EEPROM_BLOCK_BYTES);
}

static void eeprom_complete(bool success) {
    eeprom_save.active = false;
    eeprom_save.failed = !success;
    if (eeprom_save.offset >= KI_N64_SETTINGS_START) {
        const uint32_t flag = settings_error_bit(eeprom_save.offset);
        if (success) {
            eeprom_save.settings_errors &= ~flag;
        } else {
            eeprom_save.settings_errors |= flag;
            settings_failure();
            if (!deferred.retrying) {
                size_t start = eeprom_save.offset - KI_N64_SETTINGS_START;
                memcpy(deferred.bytes + start, eeprom_save.bytes, eeprom_save.length);
                deferred.lengths[start / EEPROM_BLOCK_BYTES] = (uint8_t)eeprom_save.length;
                deferred.due = get_ticks() + 5 * TICKS_PER_SECOND;
            }
        }
        if (!eeprom_save.settings_errors && !settings_retry_at) {
            settings_notice_until = 0;
        }
    }
    debugf("EEPROM_SAVE offset=%u bytes=%u verified=%u\n", (unsigned)eeprom_save.offset,
           (unsigned)eeprom_save.length, success);
}

bool ki_n64_eeprom_settings_failed(void) {
    return eeprom_save.settings_errors != 0;
}

/* Scan in small groups so a consistency check does not stall the game for a
 * whole EEPROM read. The last queued block is the commit header. */
static bool split_scan(void) {
    if (!split.owner || eeprom_save.verifying) {
        return false;
    }
    bool complete = eeprom_save.cursor == eeprom_save.length;
    if (!complete &&
        (split.publishing || eeprom_save.cursor + EEPROM_BLOCK_BYTES != eeprom_save.length)) {
        return false;
    }
    for (unsigned i = 0; i < SCAN_BLOCKS_PER_FRAME && split.scanned < KI_SPLIT_SETTINGS; ++i) {
        if (!read_block(split.scanned, split.image + split.scanned * EEPROM_BLOCK_BYTES)) {
            eeprom_complete(false);
            return true;
        }
        ++split.scanned;
    }
    if (split.scanned == KI_SPLIT_SETTINGS) {
        bool valid = ki_split_matches(split.owner, split.image, !complete);
        if (!valid || complete) {
            eeprom_complete(valid);
        } else {
            split.publishing = true;
            split.scanned = 0;
        }
    }
    return true;
}

static void retry_settings(void) {
    if (!deferred.due || get_ticks() < deferred.due) {
        return;
    }
    for (unsigned i = 0; i < sizeof deferred.lengths; ++i) {
        if (deferred.lengths[i]) {
            size_t start = i * EEPROM_BLOCK_BYTES;
            if (ki_n64_eeprom_write(deferred.bytes + start, KI_N64_SETTINGS_START + start,
                                    deferred.lengths[i])) {
                deferred.retrying = true;
            } else {
                deferred.due = get_ticks() + 5 * TICKS_PER_SECOND;
            }
            return;
        }
    }
    deferred.due = 0;
}

void ki_n64_eeprom_poll(void) {
    if (!eeprom_save.active) {
        retry_settings();
        return;
    }
    if (eeprom_save.verifying &&
        TICKS_TO_MS(get_ticks() - eeprom_save.sent_at) < EEPROM_SETTLE_MS * eeprom_save.attempts) {
        return;
    }
    const size_t offset = eeprom_save.offset + eeprom_save.cursor;
    uint8_t block = (uint8_t)(offset / EEPROM_BLOCK_BYTES);
    if (split_scan()) {
        return;
    }
    if (split.owner) {
        block = split.blocks[eeprom_save.cursor / EEPROM_BLOCK_BYTES];
    }
    const uint8_t *expected = eeprom_save.bytes + eeprom_save.cursor;
    uint8_t actual[EEPROM_BLOCK_BYTES];
    if (read_block(block, actual) && !memcmp(actual, expected, sizeof actual)) {
        eeprom_save.cursor += EEPROM_BLOCK_BYTES;
        eeprom_save.attempts = 0;
        eeprom_save.verifying = false;
        if (split.owner) {
            return;
        }
        if (eeprom_save.cursor == eeprom_save.length) {
            if (eeprom_save.checking_snapshot || eeprom_save.length == EEPROM_BLOCK_BYTES) {
                eeprom_complete(true);
            } else {
                eeprom_save.checking_snapshot = true;
                eeprom_save.cursor = 0;
            }
        }
        return;
    }
    if (eeprom_save.checking_snapshot || eeprom_save.attempts == EEPROM_WRITE_ATTEMPTS) {
        eeprom_complete(false);
        return;
    }
    // The paired read is the final EEPROM data command before a 16K write.
    if (chip_ready() != 1 || !read_block(block ^ 1, actual)) {
        eeprom_complete(false);
        return;
    }
    uint8_t command[2 + EEPROM_BLOCK_BYTES] = {5, block};
    uint8_t reply;
    memcpy(command + 2, expected, EEPROM_BLOCK_BYTES);
    joybus_exec_cmd(EEPROM_PORT, sizeof command, 1, command, &reply);
    // The tested reproduction cart can return FF for a successful write.
    // Judge the operation by its bytes after the write has had time to settle.
    eeprom_save.sent_at = get_ticks();
    eeprom_save.verifying = true;
    ++eeprom_save.attempts;
}

void ki_n64_eeprom_drain(void) {
    while (eeprom_save.active) {
        ki_n64_eeprom_poll();
    }
}

/* A missing or stuck chip must not generate Joybus traffic every frame. */
bool ki_n64_settings_ready(void) {
    if (eeprom_save.active) {
        return false;
    }
    if (settings_retry_at && get_ticks() < settings_retry_at) {
        settings_failure();
        return false;
    }
    if (chip_ready() != 1) {
        settings_failure();
        settings_retry_at = get_ticks() + 5 * TICKS_PER_SECOND;
        return false;
    }
    settings_retry_at = 0;
    return true;
}

/* The CRT offset occupies the last settings block. */
enum { CRT_SETTING_OFFSET = KI_N64_SETTINGS_END - 8 };

_Static_assert(CRT_SETTING_OFFSET % 8 == 0 && CRT_SETTING_OFFSET >= (int)KI_N64_SETTINGS_START,
               "CRT setting must use its own EEPROM block");

int ki_n64_eeprom_ready(void) {
    return eeprom_save.active ? 0 : chip_ready();
}

bool ki_n64_hud_offset_load(unsigned *rows) {
    if (!rows || ki_n64_eeprom_ready() != 1) {
        return false;
    }
    uint8_t wire[8];
    if (!ki_n64_eeprom_read(wire, CRT_SETTING_OFFSET, sizeof wire)) {
        return false;
    }
    *rows = 0;
    if (!memcmp(wire, "KIY1", 4) && wire[4] <= KI_HUD_OFFSET_MAX &&
        !(wire[4] % KI_HUD_OFFSET_STEP) && wire[5] == (uint8_t)(wire[4] ^ 255u) && !wire[6] &&
        !wire[7]) {
        *rows = wire[4];
    }
    return true;
}

bool ki_n64_hud_offset_save_failed(void) {
    return (eeprom_save.settings_errors & settings_error_bit(CRT_SETTING_OFFSET)) != 0;
}

bool ki_n64_hud_offset_write(unsigned rows) {
    if (rows > KI_HUD_OFFSET_MAX || rows % KI_HUD_OFFSET_STEP) {
        return false;
    }
    uint8_t wire[8] = {'K', 'I', 'Y', '1', (uint8_t)rows, (uint8_t)(rows ^ 255u), 0, 0};
    return ki_n64_eeprom_write(wire, CRT_SETTING_OFFSET, sizeof wire);
}

const char *ki_n64_records_notice(const KiN64RecordsStore *s) {
    if (!s->notice_until || get_ticks() >= s->notice_until) {
        return NULL;
    }
    if (s->state == KI_N64_RECORDS_UNAVAILABLE) {
        return "RECORDS NEED EEPROM 16K";
    }
    return s->load_failed ? "RECORDS LOAD FAILED" : "RECORDS SAVE FAILED";
}

static KiN64RecordsSaveState records_failure(KiN64RecordsStore *s, KiN64RecordsSaveState state) {
    uint64_t now = get_ticks();
    if (!s->notice_until && state != KI_N64_RECORDS_UNAVAILABLE) {
        s->notice_until = now + 3 * TICKS_PER_SECOND;
    }
    s->retry_at = now + 5 * TICKS_PER_SECOND;
    s->retry_block = 0;
    return s->state = state;
}

KiN64RecordsSaveState ki_n64_records_load(KiN64RecordsStore *s, KiRecords *r) {
    if (!s || !r) {
        return KI_N64_RECORDS_IO_ERROR;
    }
    memset(s, 0, sizeof *s);
    s->slot = -1;
    s->pending_slot = -1;
    if (ki_n64_eeprom_ready() != 1) {
        s->load_failed = true;
        return records_failure(s, KI_N64_RECORDS_UNAVAILABLE);
    }
    uint8_t bytes[KI_N64_SETTINGS_START];
    if (!ki_n64_eeprom_read(bytes, 0, sizeof bytes)) {
        s->load_failed = true;
        return records_failure(s, KI_N64_RECORDS_IO_ERROR);
    }
    s->state = ki_split_load(s, r, bytes);
    if (s->state == KI_N64_RECORDS_IO_ERROR) {
        s->load_failed = true;
        return records_failure(s, s->state);
    }
    return s->state;
}

bool ki_n64_records_save(KiN64RecordsStore *s, const KiRecords *r) {
    if (!s || !r || (s->state != KI_N64_RECORDS_READY && s->state != KI_N64_RECORDS_EMPTY) ||
        !r->dirty || eeprom_save.active) {
        return false;
    }
    KiSplitWrites writes;
    if (!ki_split_plan(s, r, &writes) ||
        !ki_n64_eeprom_write(writes.data, 0, writes.count * EEPROM_BLOCK_BYTES)) {
        records_failure(s, KI_N64_RECORDS_IO_ERROR);
        return false;
    }
    memcpy(split.blocks, writes.blocks, writes.count);
    split.owner = s;
    split.scanned = 0;
    split.publishing = false;
    debugf("SPLIT_SAVE sequence=%u blocks=%u\n", (unsigned)(uint16_t)(s->sequence + 1),
           (unsigned)writes.count);
    s->state = KI_N64_RECORDS_SAVING;
    return true;
}

static bool records_changed(const KiN64RecordsStore *s, const KiRecords *r) {
    uint8_t current[KI_N64_COMPACT_SLOT_BYTES];
    return r->dirty && ki_n64_compact_records_encode(current, r, (uint16_t)(s->sequence + 1)) &&
           memcmp(current, s->wire, sizeof current);
}

static void retry_records(KiN64RecordsStore *s, KiRecords *r) {
    const uint64_t now = get_ticks();
    if (!s->notice_until && r->dirty) {
        s->notice_until = now + 3 * TICKS_PER_SECOND;
    }
    if (now < s->retry_at || eeprom_save.active) {
        return;
    }
    /* One delayed attempt per snapshot. A failed cartridge must not spend
     * the rest of the fight rewriting the same blocks. */
    if (s->retry_used) {
        s->retry_at = now + 5 * TICKS_PER_SECOND;
        if (!records_changed(s, r)) {
            return;
        }
        s->retry_used = false;
        s->retry_at = 0;
    }
    if (!s->retry_block && chip_ready() != 1) {
        s->retry_at = now + 5 * TICKS_PER_SECOND;
        return;
    }
    for (unsigned i = 0; i < SCAN_BLOCKS_PER_FRAME && s->retry_block < KI_SPLIT_SETTINGS; ++i) {
        unsigned block = s->retry_block++;
        if (!read_block(block, split.image + block * EEPROM_BLOCK_BYTES)) {
            s->retry_block = 0;
            s->retry_at = now + 5 * TICKS_PER_SECOND;
            return;
        }
    }
    if (s->retry_block == KI_SPLIT_SETTINGS) {
        /* Recovery replaces the failed image. Only a retry of that same
         * image consumes its allowance and keeps its original notice. */
        bool retry = !s->load_failed && !records_changed(s, r);
        uint64_t notice = s->notice_until;
        if (!ki_split_recover(s, r, split.image)) {
            /* The image is damaged or belongs to a different cabinet. */
            s->retry_at = UINT64_MAX;
            return;
        }
        s->retry_block = 0;
        s->retry_used = r->dirty && retry;
        s->notice_until = s->retry_used ? notice : 0;
    }
}

KiN64RecordsSaveState ki_n64_records_poll(KiN64RecordsStore *s, KiRecords *r) {
    if (!s || !r) {
        return KI_N64_RECORDS_IO_ERROR;
    }
    if (s->state == KI_N64_RECORDS_IO_ERROR || s->state == KI_N64_RECORDS_UNAVAILABLE) {
        retry_records(s, r);
        return s->state;
    }
    if (s->state != KI_N64_RECORDS_SAVING || eeprom_save.active) {
        return s->state;
    }
    if (eeprom_save.failed) {
        return records_failure(s, KI_N64_RECORDS_IO_ERROR);
    }
    s->notice_until = 0;
    s->retry_used = false;
    ki_split_accept(s, r);
    return s->state;
}
