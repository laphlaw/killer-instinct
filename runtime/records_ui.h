#pragma once
#include "selection.h"
#include "records.h"

/* Source21ab0 grid/underline presentation. Caller owns the once-dimmed prior
 * movie/fight image (23008); drawing never clears or dims that image again. */
typedef struct {
    unsigned grid_x, grid_y, cursor, blink, completion_ticks, remaining_ticks;
    int origin_x; /* Source27be0:80 single human,3/163 two-human columns. */
    bool winner, qualify_only;
} KiRecordEntryVisual;

void ki_records_grid_draw(KiSelection *, uint16_t *, const KiRecord *, const KiRecordEntryVisual *);
void ki_records_initials_draw(KiSelection *, uint16_t *, const KiRecord *, unsigned flags,
                              const KiRecordEntryVisual *);
void ki_records_short_attract_draw(KiSelection *, uint16_t *, const KiRecords *, unsigned tick,
                                   unsigned character);
/* Original27038 Combo City still. The decoded immutable cache affects no input
 * or sequencing state; failed bank initialization leaves it unavailable. */
int ki_records_attract_init(const void *, size_t);
int ki_records_attract_init_with_service(const void *, size_t, void (*service)(void));

enum {
    KI_RECORD_SPEED_PAGE_TICKS = 300,
    KI_RECORD_SCORE_PAGE_TICKS = 300,
    KI_RECORD_COMBO_PAGE_TICKS = 301,
    KI_RECORD_SCORE_PAGE_START = KI_RECORD_SPEED_PAGE_TICKS,
    KI_RECORD_COMBO_PAGE_START = KI_RECORD_SCORE_PAGE_START + KI_RECORD_SCORE_PAGE_TICKS,
    KI_RECORD_COMBO_PAGES = (KI_RECORD_CHARACTERS + 1) / 2,
    KI_RECORD_TABLE_PAGES = 2 + KI_RECORD_COMBO_PAGES,
    KI_RECORD_ATTRACT_TICKS =
        KI_RECORD_COMBO_PAGE_START + KI_RECORD_COMBO_PAGES * KI_RECORD_COMBO_PAGE_TICKS
};

unsigned ki_records_page_start(unsigned page);
void ki_records_attract_overlay(KiSelection *, uint16_t *, const KiRecords *, unsigned tick);
void ki_records_attract_draw(KiSelection *, uint16_t *, const KiRecords *, unsigned tick);

#ifndef KI_RECORDS_BACKDROP_EXTERNAL
#define KI_RECORDS_BACKDROP_EXTERNAL 0
#endif
#if KI_RECORDS_BACKDROP_EXTERNAL
/* Caller retains an exclusive full-size plane until the next bind. */
void ki_records_attract_bind(uint16_t *pixels);
#endif
