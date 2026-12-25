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
static bool started;

uint64_t get_ticks(void) {
    return clock_ms;
}

void joybus_exec(const void *raw, void *reply) {
    const uint8_t *in = raw;
    uint8_t *out = reply;
    memset(reply, 0, JOYBUS_BLOCK_SIZE);
    assert(in[6] == 4);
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
    puts("Verified EEPROM accepts FF with matching bytes, retries only a mismatch, bounds "
         "failures, and preserves the last records slot.");
}
