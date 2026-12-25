#include "platform/n64/src/io/records_store.h"
#include "records_store_test_api.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    FIRST_DIRECTORY = 4,
    DIRECTORY_BLOCKS = 3,
    FIRST_PAGE = 10,
    PAGE_BLOCKS = 5,
    SETTINGS = 100,
    MAX_WRITES = 2 * PAGE_BLOCKS + DIRECTORY_BLOCKS,
};

static uint8_t storage[KI_N64_RECORDS_EEPROM_BYTES];
static uint8_t images[MAX_WRITES + 1][sizeof storage];
static unsigned addresses[MAX_WRITES], writes, drop_block, dropped;
static bool capture, settings;
static unsigned last_read;
static uint64_t clock_ms = 1, last_write_ms;

uint64_t get_ticks(void) {
    return clock_ms;
}

void joybus_exec(const void *raw, void *reply) {
    const uint8_t *in = raw;
    uint8_t *out = reply;
    assert(in[4] == 2 && in[5] == 8 && in[6] == 4);
    last_read = in[7];
    memset(out, 0, JOYBUS_BLOCK_SIZE);
    memcpy(out + 8, storage + 8 * in[7], 8);
}

void joybus_exec_cmd(int port, size_t send, size_t receive, const void *raw, void *reply) {
    const uint8_t *cmd = raw;
    uint8_t *out = reply;
    assert(port == 4);
    if (cmd[0] == 0) {
        assert(send == 1 && receive == 3);
        out[0] = 0;
        out[1] = 0xc0;
        out[2] = 0;
        return;
    }
    assert(cmd[0] == 5 && send == 10 && receive == 1);
    assert(!last_write_ms || clock_ms - last_write_ms >= 30);
    last_write_ms = clock_ms;
    unsigned block = cmd[1];
    assert(last_read == (block ^ 1));
    if (settings) {
        assert(block >= SETTINGS && block < 120);
    } else {
        assert(block >= FIRST_DIRECTORY && block < SETTINGS);
    }
    out[0] = 0xff;
    if (block == drop_block && dropped < 3) {
        ++dropped;
        return;
    }
    memcpy(storage + 8 * block, cmd + 2, 8);
    if (capture) {
        assert(writes < MAX_WRITES);
        addresses[writes++] = block;
        memcpy(images[writes], storage, sizeof storage);
    }
}

static KiRecords full_tables(void) {
    KiRecords records = {.arcade_clears = 0x455, .dirty = true};
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        records.scores[i] =
            (KiRecord){.score = 20000000 - i * 401, .initials = {'S', 'C', (char)('A' + i)}};
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        records.speed[i] = (KiSpeedRecord){.centiseconds = (uint16_t)(1200 + i * 21),
                                           .initials = {'S', 'D', (char)('A' + i)}};
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            records.combos[c][i] = (KiRecord){.character = c,
                                              .hits = 12 - i,
                                              .amount = 50000 + c * 1103 - i * 257,
                                              .initials = {'C', (char)('A' + c), (char)('A' + i)}};
        }
    }
    return records;
}

static void check_load(KiN64RecordsStore *store, const KiRecords *expected) {
    KiRecords got;
    assert(ki_n64_records_load(store, &got) == KI_N64_RECORDS_READY);
    assert(!got.dirty && got.arcade_clears == expected->arcade_clears);
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        assert(got.scores[i].score == expected->scores[i].score);
        assert(!memcmp(got.scores[i].initials, expected->scores[i].initials, 4));
    }
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        assert(got.speed[i].centiseconds == expected->speed[i].centiseconds);
        assert(!memcmp(got.speed[i].initials, expected->speed[i].initials, 4));
    }
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            const KiRecord *a = &got.combos[c][i], *b = &expected->combos[c][i];
            assert(a->character == b->character && a->amount == b->amount && a->hits == b->hits);
            assert(!memcmp(a->initials, b->initials, 4));
        }
    }
}

static void save(KiN64RecordsStore *store, const KiRecords *expected, KiN64RecordsSaveState end) {
    KiRecords records = *expected;
    assert(ki_n64_records_save(store, &records));
    for (int i = 0; i < 2000 && store->state == KI_N64_RECORDS_SAVING; ++i) {
        clock_ms += 17;
        ki_n64_eeprom_poll();
        ki_n64_records_poll(store, &records);
    }
    assert(store->state == end && records.dirty == (end == KI_N64_RECORDS_IO_ERROR));
}

int main(void) {
    memset(storage, 0xff, sizeof storage);
    KiN64RecordsStore store;
    KiRecords empty;
    assert(ki_n64_records_load(&store, &empty) == KI_N64_RECORDS_EMPTY);
    const KiRecords original = full_tables();
    save(&store, &original, KI_N64_RECORDS_READY);
    check_load(&store, &original);
    memcpy(images[0], storage, sizeof storage);

    KiRecords updated = original;
    const KiRecord award = {
        .character = 10, .amount = 73219, .hits = 19, .centiseconds = 985, .initials = "G7 "};
    assert(ki_records_submit(&updated, &award) == (KI_RECORD_COMBO | KI_RECORD_SPEED));
    capture = true;
    save(&store, &updated, KI_N64_RECORDS_READY);
    capture = false;
    assert(writes && addresses[writes - 1] < FIRST_PAGE);
    bool touched[(SETTINGS - FIRST_PAGE) / PAGE_BLOCKS] = {false};
    unsigned pages = 0;
    for (unsigned i = 0; i < writes; ++i) {
        if (addresses[i] >= FIRST_PAGE) {
            unsigned page = (addresses[i] - FIRST_PAGE) / PAGE_BLOCKS;
            if (!touched[page]) {
                touched[page] = true;
                ++pages;
            }
        }
    }
    assert(pages == 2);

    /* Move through every fighter with the tables full and no spare rows. */
    for (unsigned c = 0; c < KI_RECORD_CHARACTERS; ++c) {
        const KiRecord win = {.score = 30000000 + c,
                              .character = c,
                              .amount = 86000 + c,
                              .hits = 24,
                              .centiseconds = (uint16_t)(900 - c),
                              .initials = {'T', '0', (char)('A' + c)}};
        assert(ki_records_submit(&updated, &win) ==
               (KI_RECORD_SCORE | KI_RECORD_COMBO | KI_RECORD_SPEED));
        save(&store, &updated, KI_N64_RECORDS_READY);
        KiN64RecordsStore verify;
        check_load(&verify, &updated);
    }
    settings = true;
    assert(ki_n64_hud_offset_write(0));
    for (unsigned i = 0; i < 30 && !ki_n64_eeprom_ready(); ++i) {
        clock_ms += 17;
        ki_n64_eeprom_poll();
    }
    unsigned rows;
    assert(ki_n64_hud_offset_load(&rows) && rows == 0);
    assert(!memcmp(storage + 119 * 8, "KIY1", 4));
    assert(!memcmp(storage + 120 * 8, images[0] + 120 * 8, sizeof storage - 120 * 8));
    settings = false;
    check_load(&store, &updated);

    /* Reset without reloading, while all fourteen groups still have live pages. */
    KiRecords defaults;
    ki_records_init(&defaults);
    defaults.dirty = true;
    save(&store, &defaults, KI_N64_RECORDS_READY);
    check_load(&store, &defaults);

    /* Cut power after each physical write, including each partial directory. */
    updated = original;
    assert(ki_records_submit(&updated, &award) == (KI_RECORD_COMBO | KI_RECORD_SPEED));
    for (unsigned i = 1; i <= writes; ++i) {
        memcpy(storage, images[i], sizeof storage);
        check_load(&store, i == writes ? &updated : &original);
    }

    /* Exhaust retries once on a replacement page and once at the final commit. */
    assert(addresses[0] >= FIRST_PAGE);
    const unsigned failures[] = {addresses[0], addresses[writes - 1]};
    for (unsigned i = 0; i < sizeof failures / sizeof failures[0]; ++i) {
        memcpy(storage, images[0], sizeof storage);
        check_load(&store, &original);
        drop_block = failures[i];
        dropped = 0;
        save(&store, &updated, KI_N64_RECORDS_IO_ERROR);
        assert(dropped == 3);
        check_load(&store, &original);
    }
    /* A version 1 KIR1 snapshot with score 12345 for OLD, including its checksum. */
    static const uint8_t legacy[944] = {0x4b, 0x49, 0x52, 0x31, 0x00, 0x01, 0x00, 0x20, 0x03, 0xb0,
                                        0x00, 0x41, 0x00, 0x00, 0x00, 0x07, 0x00, 0x0a, 0x00, 0x0b,
                                        0x00, 0x05, 0x00, 0x0e, 0xaf, 0x48, 0xdc, 0xb8, 0x00, 0x00,
                                        0x00, 0x00, 0x00, 0x00, 0x30, 0x39, 0x00, 0x00, 0x00, 0x00,
                                        0x00, 0x00, 0x4f, 0x4c, 0x44, 0x00};
    memset(storage, 0xff, sizeof storage);
    memcpy(storage, legacy, sizeof legacy);
    assert(ki_n64_records_load(&store, &empty) == KI_N64_RECORDS_EMPTY);
    assert(!empty.scores[0].score && !empty.dirty);
    assert(!memcmp(storage, legacy, sizeof legacy));
    save(&store, &updated, KI_N64_RECORDS_READY);
    check_load(&store, &updated);
    settings = true;
    assert(ki_n64_hud_offset_write(0));
    for (unsigned i = 0; i < 30 && !ki_n64_eeprom_ready(); ++i) {
        clock_ms += 17;
        ki_n64_eeprom_poll();
    }
    assert(ki_n64_hud_offset_load(&rows) && rows == 0);
    check_load(&store, &updated);
    printf("All 75 ranks and clears verified across %u writes and two retry failures.\n", writes);
}
