#pragma once
#include "records_store.h"

enum { KI_SPLIT_BLOCK = 8, KI_SPLIT_SETTINGS = KI_N64_SETTINGS_START / KI_SPLIT_BLOCK };

typedef struct {
    uint8_t blocks[KI_N64_RECORDS_BUFFER_BYTES / KI_SPLIT_BLOCK];
    uint8_t data[KI_N64_RECORDS_BUFFER_BYTES];
    size_t count;
} KiSplitWrites;

/* Read or plan a transaction from a physical image. Planning never overwrites
 * an active page. The last 8-byte transfer publishes the new directory. */
KiN64RecordsSaveState ki_split_load(KiN64RecordsStore *store, KiRecords *records,
                                    const uint8_t *image);
bool ki_split_recover(KiN64RecordsStore *, KiRecords *, const uint8_t *image);
bool ki_split_plan(KiN64RecordsStore *store, const KiRecords *records, KiSplitWrites *writes);
bool ki_split_matches(const KiN64RecordsStore *store, const uint8_t *image, bool committing);
void ki_split_accept(KiN64RecordsStore *store, KiRecords *records);
