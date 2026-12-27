#pragma once
#include "runtime/records.h"
#include <stddef.h>

enum {
    KI_N64_RECORDS_EEPROM_BYTES = 2048,
    KI_N64_SETTINGS_START = 100 * 8,
    KI_N64_SETTINGS_END = 120 * 8,
    /* Fourteen five-block pages and one three-block directory. */
    KI_N64_RECORDS_BUFFER_BYTES = (14 * 5 + 3) * 8
};

typedef enum {
    KI_N64_RECORDS_UNAVAILABLE,
    KI_N64_RECORDS_EMPTY,
    KI_N64_RECORDS_READY,
    KI_N64_RECORDS_SAVING,
    KI_N64_RECORDS_IO_ERROR
} KiN64RecordsSaveState;

typedef struct {
    uint8_t wire[KI_N64_RECORDS_BUFFER_BYTES];
    uint32_t sequence;
    int slot, pending_slot;
    KiN64RecordsSaveState state;
    uint64_t notice_until, retry_at;
    unsigned retry_block;
    bool retry_used, load_failed;
} KiN64RecordsStore;

/* Initialize once before any save; own the EEPROM exclusively.16K only; EMPTY zeroes output.
 * UNAVAILABLE leaves output untouched. No writes. */
KiN64RecordsSaveState ki_n64_records_load(KiN64RecordsStore *, KiRecords *);
/* Refuse overlapping saves; dirty stays set until completed snapshot matches. */
bool ki_n64_records_save(KiN64RecordsStore *, const KiRecords *);
/* UI should show SAVING; commits only a verified snapshot.
 * Poll once per UI/frame, never from an interrupt. Does not wait for the cartridge. */
KiN64RecordsSaveState ki_n64_records_poll(KiN64RecordsStore *, KiRecords *);

const char *ki_n64_records_notice(const KiN64RecordsStore *);

/* CRT setting uses one aligned block at the end of the settings area. */
bool ki_n64_hud_offset_load(unsigned *rows);
bool ki_n64_hud_offset_write(unsigned rows);
bool ki_n64_hud_offset_save_failed(void);
/* 1 means ready, 0 means a write is active, -1 means EEPROM is unavailable. */
int ki_n64_eeprom_ready(void);

/* Shared, frame-polled writer for aligned 16K EEPROM ranges. */
bool ki_n64_eeprom_read(void *, size_t offset, size_t length);
bool ki_n64_eeprom_write(const void *, size_t offset, size_t length);
void ki_n64_eeprom_poll(void);
void ki_n64_eeprom_drain(void);
bool ki_n64_eeprom_settings_failed(void);
bool ki_n64_settings_notice(void);
bool ki_n64_settings_ready(void);
