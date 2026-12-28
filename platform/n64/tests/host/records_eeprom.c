#include "platform/n64/src/io/records_store.h"
#include "records_store_test_api.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t storage[KI_N64_RECORDS_EEPROM_BYTES];
static unsigned writes[256];
static unsigned drops[256];
static uint64_t clock_ms;
static uint64_t last_write_ms;
static bool started, missing, read_error;
static unsigned probes;

uint64_t get_ticks(void) {
    return clock_ms;
}

void joybus_exec(const void *raw, void *reply) {
    const uint8_t *in = raw;
    uint8_t *out = reply;
    memset(reply, 0, JOYBUS_BLOCK_SIZE);
    assert(in[6] == 4);
    if (read_error) {
        out[5] = 0x80;
        return;
    }
    memcpy(out + 8, storage + 8 * in[7], 8);
}

void joybus_exec_cmd(int port, size_t send, size_t receive, const void *raw, void *reply) {
    const uint8_t *cmd = raw;
    uint8_t *out = reply;
    assert(port == 4);
    if (cmd[0] == 0) {
        assert(send == 1 && receive == 3);
        out[0] = 0;
        ++probes;
        out[1] = missing ? 0 : 0xc0;
        out[2] = 0;
    } else {
        assert(cmd[0] == 5 && send == 10 && receive == 1);
        assert(!started || clock_ms - last_write_ms >= 30);
        started = true;
        last_write_ms = clock_ms;
        unsigned block = cmd[1];
        ++writes[block];
        if (drops[block]) {
            --drops[block];
        } else {
            memcpy(storage + 8 * block, cmd + 2, 8);
        }
        out[0] = 0xff;
    }
}

static void tick(void) {
    clock_ms += 17;
    ki_n64_eeprom_poll();
}

/* Match the frontend order including automatic saves after recovery. */
static void frames(KiN64RecordsStore *store, KiRecords *r, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        tick();
        ki_n64_records_poll(store, r);
        if (r->dirty &&
            (store->state == KI_N64_RECORDS_READY || store->state == KI_N64_RECORDS_EMPTY)) {
            assert(ki_n64_records_save(store, r));
        }
    }
}

static void test_recovery(KiN64RecordsStore *store, KiRecords *r) {
    /* A failed page must leave the previous directory and live scores intact. */
    uint8_t previous[sizeof storage];
    memcpy(previous, storage, sizeof storage);
    r->scores[0].score = 300;
    r->dirty = true;
    memset(drops, 0, sizeof drops);
    for (unsigned i = 10; i < 100; ++i) {
        drops[i] = 3;
    }
    frames(store, r, 40);
    assert(store->state == KI_N64_RECORDS_IO_ERROR && r->dirty);
    assert(!strcmp(ki_n64_records_notice(store), "RECORDS SAVE FAILED"));
    assert(!memcmp(previous, storage, sizeof storage));
    clock_ms = store->notice_until;
    assert(!ki_n64_records_notice(store));
    r->scores[0].score = 400;
    memset(drops, 0, sizeof drops);
    frames(store, r, 350);
    assert(store->state == KI_N64_RECORDS_READY && !r->dirty);
    assert(ki_n64_records_load(store, r) == KI_N64_RECORDS_READY && r->scores[0].score == 400);

    /* Lose the last verification scan after the commit header landed. */
    r->scores[0].score = 500;
    r->dirty = true;
    unsigned header = store->slot == 0 ? 7 : 4;
    unsigned before = writes[header];
    for (unsigned i = 0; i < 150 && writes[header] == before; ++i) {
        frames(store, r, 1);
    }
    assert(writes[header] == before + 1);
    frames(store, r, 2);
    read_error = true;
    frames(store, r, 1);
    assert(store->state == KI_N64_RECORDS_IO_ERROR);
    read_error = false;
    frames(store, r, 350);
    assert(store->state == KI_N64_RECORDS_READY && !r->dirty && r->scores[0].score == 500);
    assert(writes[header] == before + 1);

    /* No EEPROM at boot. New RAM records must not overwrite unseen progress. */
    memcpy(previous, storage, sizeof storage);
    missing = true;
    *r = (KiRecords){0};
    assert(ki_n64_records_load(store, r) == KI_N64_RECORDS_UNAVAILABLE);
    const KiRecord score = {.score = 600, .initials = "ABC"};
    assert(ki_records_submit(r, &score) == KI_RECORD_SCORE);
    unsigned start = probes;
    frames(store, r, 190);
    assert(probes == start && !ki_n64_records_notice(store));
    missing = false;
    frames(store, r, 700);
    assert(r->dirty && r->scores[0].score == 600 && !memcmp(previous, storage, sizeof storage));

    /* A transient boot read error can recover before a new award. */
    *r = (KiRecords){0};
    read_error = true;
    assert(ki_n64_records_load(store, r) == KI_N64_RECORDS_IO_ERROR);
    assert(!strcmp(ki_n64_records_notice(store), "RECORDS LOAD FAILED"));
    read_error = false;
    frames(store, r, 350);
    assert(store->state == KI_N64_RECORDS_READY && r->scores[0].score == 500);

    memset(storage, 0xff, KI_N64_SETTINGS_START);
    memcpy(storage + 32, "S4", 2);
    memcpy(previous, storage, sizeof storage);
    assert(ki_n64_records_load(store, r) == KI_N64_RECORDS_IO_ERROR);
    assert(ki_records_submit(r, &score) == KI_RECORD_SCORE);
    frames(store, r, 700);
    assert(r->dirty && r->scores[0].score == 600 && !ki_n64_records_notice(store));
    assert(!memcmp(previous, storage, sizeof storage));
}

static void test_score_during_backoff(void) {
    KiN64RecordsStore store;
    KiRecords records;
    memset(storage, 0xff, KI_N64_SETTINGS_START);
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_EMPTY);
    const KiRecord first = {.score = 100, .initials = "AAA"};
    const KiRecord next = {.score = 200, .initials = "BBB"};
    drops[10] = 6;
    assert(ki_records_submit(&records, &first) == KI_RECORD_SCORE);
    frames(&store, &records, 40);
    assert(drops[10] == 3 && store.state == KI_N64_RECORDS_IO_ERROR);

    /* The newer score gets its own failure notice and delayed attempt. */
    assert(ki_records_submit(&records, &next) == KI_RECORD_SCORE);
    frames(&store, &records, 350);
    assert(!drops[10] && records.dirty && ki_n64_records_notice(&store));
    frames(&store, &records, 400);
    assert(!records.dirty && !ki_n64_records_notice(&store));
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_READY);
    assert(records.scores[0].score == 200 && records.scores[1].score == 100);
}

static void test_dead_writes(void) {
    KiN64RecordsStore store;
    KiRecords records;
    memset(storage, 0xff, KI_N64_SETTINGS_START);
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_EMPTY);
    drops[10] = 100;
    const KiRecord score = {.score = 100, .initials = "AAA"};
    assert(ki_records_submit(&records, &score) == KI_RECORD_SCORE);
    frames(&store, &records, 1200);
    assert(drops[10] == 94 && records.dirty && !ki_n64_records_notice(&store));
    assert(records.scores[0].score == 100);
    drops[10] = 0;
    const KiRecord next = {.score = 200, .initials = "BBB"};
    assert(ki_records_submit(&records, &next) == KI_RECORD_SCORE);
    frames(&store, &records, 500);
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_READY);
    assert(records.scores[0].score == 200 && records.scores[1].score == 100);
}

static void test_settings(void) {
    drops[119] = 3;
    assert(ki_n64_hud_offset_write(4));
    for (unsigned i = 0; i < 40; ++i) {
        tick();
    }
    assert(ki_n64_settings_notice() && ki_n64_hud_offset_save_failed());
    clock_ms += 3000;
    assert(!ki_n64_settings_notice() && ki_n64_hud_offset_save_failed());
    for (unsigned i = 0; i < 160; ++i) {
        tick();
    }
    unsigned rows;
    assert(!ki_n64_eeprom_settings_failed() && ki_n64_hud_offset_load(&rows) && rows == 4);
    drops[119] = 3;
    assert(ki_n64_hud_offset_write(0));
    for (unsigned i = 0; i < 40; ++i) {
        tick();
    }
    assert(ki_n64_hud_offset_save_failed());
    assert(ki_n64_hud_offset_write(4));
    for (unsigned i = 0; i < 400; ++i) {
        tick();
    }
    assert(ki_n64_hud_offset_load(&rows) && rows == 4);
}

int main(void) {
    memset(storage, 0xff, sizeof storage);
    const uint8_t settings[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    drops[117] = 1;
    assert(ki_n64_eeprom_write(settings, 928, sizeof settings));
    assert(!ki_n64_eeprom_write(settings, 880, sizeof settings));
    for (int i = 0; i < 30; ++i) {
        tick();
    }
    assert(!memcmp(settings, storage + 928, sizeof settings));
    assert(writes[116] == 1 && writes[117] == 2);
    assert(!ki_n64_eeprom_settings_failed());
    assert(ki_n64_eeprom_write(settings, 928, sizeof settings));
    for (int i = 0; i < 10; ++i) {
        tick();
    }
    assert(writes[116] == 1 && writes[117] == 2);

    KiN64RecordsStore store;
    KiRecords records;
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_EMPTY);
    records.scores[0] = (KiRecord){.score = 100, .initials = "AAA"};
    records.dirty = true;
    assert(ki_n64_records_save(&store, &records));
    for (int i = 0; i < 1100 && store.state == KI_N64_RECORDS_SAVING; ++i) {
        tick();
        ki_n64_records_poll(&store, &records);
    }
    assert(store.state == KI_N64_RECORDS_READY && store.slot == 0 && !records.dirty);
    /* The active directory is in blocks 4..6 and the score page in 10..14. */
    uint8_t old_slot[15 * 8];
    memcpy(old_slot, storage, sizeof old_slot);

    records.scores[0].score = 200;
    records.dirty = true;
    drops[15] = 4;
    assert(ki_n64_records_save(&store, &records));
    for (int i = 0; i < 50 && store.state == KI_N64_RECORDS_SAVING; ++i) {
        tick();
        ki_n64_records_poll(&store, &records);
    }
    assert(writes[15] == 3);
    assert(store.state == KI_N64_RECORDS_IO_ERROR && store.slot == 0 && records.dirty);
    assert(!memcmp(storage, old_slot, sizeof old_slot));
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_READY);
    assert(records.scores[0].score == 100);
    assert(!records.speed[0].centiseconds);

    const KiRecord win = {.centiseconds = 1234, .initials = "KI "};
    assert(ki_records_submit(&records, &win) == KI_RECORD_SPEED);
    assert(ki_n64_records_save(&store, &records));
    for (int i = 0; i < 1100 && store.state == KI_N64_RECORDS_SAVING; ++i) {
        tick();
        ki_n64_records_poll(&store, &records);
    }
    assert(store.state == KI_N64_RECORDS_READY && store.slot == 1 && !records.dirty);
    assert(!memcmp(storage, old_slot, 7 * 8));
    assert(!memcmp(storage + 10 * 8, old_slot + 10 * 8, 5 * 8));
    assert(ki_n64_records_load(&store, &records) == KI_N64_RECORDS_READY);
    assert(records.scores[0].score == 100 && records.speed[0].centiseconds == 1234 &&
           !strcmp(records.speed[0].initials, "KI "));
    test_recovery(&store, &records);
    test_score_during_backoff();
    test_dead_writes();
    test_settings();
    puts("Verified EEPROM accepts FF with matching bytes, retries only a mismatch, bounds "
         "failures, and preserves the last records slot.");
}
