/* Draws initials entry and the cabinet record pages. */
#include "records_ui.h"
#include "movie.h"
#include "session.h"
#include "core/simulation/simulation.h"
#include <stdio.h>
#include <string.h>

#include "build/generated/records_ui_data.h"

void ki_records_grid_draw(KiSelection *s, uint16_t *p, const KiRecord *entry,
                          const KiRecordEntryVisual *v) {
    /*22154: glyph IDs, fixed17-pixel cells and original centering offsets.
     *DEL/END use sourcefont0 and grid cells bypass the ordinary glyph baseline. */
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned col = 0; col < 7; ++col) {
            unsigned glyph = ki_record_grid[row * 7 + col];
            ki_selection_grid_glyph(s, p, glyph,
                                    v->origin_x + 20 + (int)col * 17 +
                                        (int8_t)ki_record_glyph_offset[glyph],
                                    100 + (int)row * 17);
        }
    }
    /*21c60:19×20 yellow outline, with the original asymmetric inner cutout. */
    if (!v->completion_ticks) {
        int x = v->origin_x + 17 + (int)v->grid_x * 17, y = 98 + (int)v->grid_y * 17;
        for (int row = 0; row < 20; ++row) {
            for (int col = 0; col < 19; ++col) {
                if (!(row >= 2 && row < 18 && col >= 2 && col < 17) && (unsigned)(x + col) < 320 &&
                    (unsigned)(y + row) < 240) {
                    p[(y + row) * 320 + x + col] = 0x03ff;
                }
            }
        }
    }
    /*21ef0: blink was incremented before drawing; active underline appears
     *at17..31, while the current preview glyph disappears at20..31. */
    for (unsigned i = 0; i < 3; ++i) {
        if (i != v->cursor || v->blink >= 17) {
            for (int row = 194; row < 197; ++row) {
                for (int col = 0; col < 17; ++col) {
                    p[row * 320 + v->origin_x + 49 + (int)i * 20 + col] = 0x0018;
                }
            }
        }
    }
    for (unsigned i = 0; i < 3 && i <= v->cursor; ++i) {
        unsigned glyph = entry->initials[i] >= 'A' && entry->initials[i] <= 'Z'
                             ? 10 + (unsigned)(entry->initials[i] - 'A')
                             : 0;
        if (glyph && (i != v->cursor || v->blink < 20)) {
            char letter[2] = {entry->initials[i], 0};
            ki_selection_text_left(
                s, p, letter,
                v->origin_x + 50 + (int)i * 20 + (int8_t)ki_record_glyph_offset[glyph], 180, 1, 0);
        }
    }
}

void ki_records_initials_draw(KiSelection *s, uint16_t *p, const KiRecord *entry, unsigned flags,
                              const KiRecordEntryVisual *v) {
    int center = v->origin_x == 80 ? 160 : v->origin_x + 77;
    ki_selection_text(s, p, v->winner ? "WINNER" : "GAME OVER", center, v->origin_x == 80 ? 25 : 35,
                      v->origin_x == 80 ? 0 : 1, 0);
    /*2c25c: labels are authored sprite frames, not replacement font strings. */
    int y = 55;
    if (flags & KI_RECORD_SCORE) {
        ki_selection_qualify(s, p, 2, ki_record_qualify_palette, center - 35, y);
        ki_selection_qualify(s, p, 5, ki_record_qualify_palette, center, y);
        y += 9;
    }
    if (flags & KI_RECORD_COMBO) {
        ki_selection_qualify(s, p, 0, ki_record_qualify_palette, center - 35, y);
        ki_selection_qualify(s, p, 5, ki_record_qualify_palette, center, y);
        y += 9;
    }
    if (flags & KI_RECORD_SPEED) {
        ki_selection_qualify(s, p, 1, ki_record_qualify_palette, center - 35, y);
        ki_selection_qualify(s, p, 5, ki_record_qualify_palette, center, y);
    }
    if (v->qualify_only) {
        return;
    }
    ki_records_grid_draw(s, p, entry, v);
    /*220d4: 900 update countdown, sourcefont2, no host time approximation. */
    unsigned count = v->remaining_ticks * 10 / 900;
    if (count > 0 && count < 10) {
        char digit[2] = {(char)('0' + count), 0};
        ki_selection_text_left(s, p, digit, v->origin_x + 73, 200, 2, 0);
    }
}

/* Source26cf8/27038: original record browser artwork and column geometry. */
#if KI_RECORDS_BACKDROP_EXTERNAL
static uint16_t *combo_backdrop;
#else
static uint16_t combo_backdrop[320 * 240];
#endif
static int combo_backdrop_ready;
#if KI_RECORDS_BACKDROP_EXTERNAL
void ki_records_attract_bind(uint16_t *pixels) {
    combo_backdrop = pixels;
    combo_backdrop_ready = 0;
}
#endif
static unsigned read32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

int ki_records_attract_init(const void *data, size_t bytes) {
    return ki_records_attract_init_with_service(data, bytes, NULL);
}

int ki_records_attract_init_with_service(const void *data, size_t bytes, void (*service)(void)) {
    combo_backdrop_ready = 0;
    const uint8_t *p = data;
    KiMovie movie;
#if KI_RECORDS_BACKDROP_EXTERNAL
    if (!combo_backdrop) {
        return 0;
    }
#endif
    if (!p || bytes < 213 || memcmp(p, "KIRP", 4) || read32(p + 4) != 1 || read32(p + 8) != bytes ||
        read32(p + 12) != 208 || !ki_movie_init(&movie, p + 208, bytes - 208, p + 16, p + 144) ||
        movie.frames != 1) {
        return 0;
    }
    memset(combo_backdrop, 0, (320 * 240 * sizeof(uint16_t)));
    if (ki_movie_frame_with_service(&movie, combo_backdrop, service) != 1 || movie.width != 320 ||
        movie.height != 240) {
        return 0;
    }
    combo_backdrop_ready = 1;
    return 1;
}

/* Original2235c preserves the leading digit's advance even when not drawn.
 * Values with the original signed high bit set draw no number. */
static void number(KiSelection *s, uint16_t *p, unsigned value, int x, int y, unsigned width,
                   unsigned minimum, unsigned fade) {
    if (value & 0x80000000u) {
        return;
    }
    char digits[16];
    snprintf(digits, sizeof digits, "%0*u", (int)width, value);
    unsigned scale = s->metadata[182] | (unsigned)s->metadata[183] << 8, started = 0;
    for (unsigned i = 0; i < width; ++i) {
        unsigned digit = (unsigned)(digits[i] - '0');
        if (digit) {
            started = 1;
        }
        if (started || width - i <= minimum) {
            char glyph[2] = {digits[i], 0};
            ki_selection_text_source(s, p, glyph, x, y, 1, 0x7fff, fade);
        }
        x += (s->metadata[digit] * scale) >> 12;
    }
}

static void initials(KiSelection *s, uint16_t *p, const char name[4], int x, int y, unsigned fade) {
    char label[4];
    memcpy(label, name, 3);
    label[3] = 0;
    /* Use blank glyphs for empty cabinet slots. */
    for (unsigned j = 0; j < 3; ++j) {
        if (!label[j]) {
            label[j] = ' ';
        }
    }
    ki_selection_text_source(s, p, label, x, y, 1, 0x7fff, fade);
}

/* The two storm-backed tables share the same heading animation and palette. */
static void record_table_heading(KiSelection *s, uint16_t *p, unsigned frame, unsigned tick,
                                 bool background) {
    if (background) {
        ki_selection_art_background(&s->art, p);
    }
    unsigned scale = (tick + 1) * 256;
    if (scale > 4096) {
        scale = 4096;
    }
    ki_selection_widget_scale(s, p, 0x40, frame, 160, 30, scale);
}

static void scores(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick,
                   bool background) {
    record_table_heading(s, p, 1, tick, background);
    unsigned fade = tick < 30 ? (60 - tick * 2) / 4 : 0;
    for (unsigned i = 0; i < KI_RECORD_SCORE_ROWS; ++i) {
        int y = 51 + (int)i * 17;
        number(s, p, i + 1, 35, y, 3, 1, fade);
        initials(s, p, r->scores[i].initials, 75, y, fade);
        number(s, p, r->scores[i].score, 139, y, 10, 6, fade);
    }
}

static void speed(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick, bool background) {
    record_table_heading(s, p, 0, tick, background);
    unsigned fade = tick < 30 ? (60 - tick * 2) / 4 : 0;
    for (unsigned i = 0; i < KI_RECORD_SPEED_ROWS; ++i) {
        const KiSpeedRecord *row = &r->speed[i];
        unsigned time = row->centiseconds;
        char label[16] = "0:00";
        if (time) {
            snprintf(label, sizeof label, "%u:%02u.%02u", time / 6000, time / 100 % 60, time % 100);
        }
        int y = 51 + (int)i * 17;
        number(s, p, i + 1, 35, y, 3, 1, fade);
        initials(s, p, time ? row->initials : "AAA", 75, y, fade);
        ki_selection_text_source(s, p, label, 160, y, 1, 0x7fff, fade);
    }
}

/* Original 3c568 descriptors in display order, paired with the native record index. */
static const struct {
    unsigned character, title_frame;
} combo_table[KI_RECORD_CHARACTERS] = {
    {KI_CHARACTER_JAGO, 3},    {KI_CHARACTER_COMBO, 4},     {KI_CHARACTER_SPINAL, 11},
    {KI_CHARACTER_THUNDER, 5}, {KI_CHARACTER_GLACIUS, 10},  {KI_CHARACTER_FULGORE, 12},
    {KI_CHARACTER_CINDER, 9},  {KI_CHARACTER_SABREWULF, 8}, {KI_CHARACTER_ORCHID, 7},
    {KI_CHARACTER_RIPTOR, 6},  {KI_CHARACTER_EYEDOL, 13},
};

static void combos(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned pair, unsigned tick,
                   bool background) {
    if (background && combo_backdrop_ready) {
        memcpy(p, combo_backdrop, (320 * 240 * sizeof(uint16_t)));
    } else if (background) {
        memset(p, 0, (320 * 240 * sizeof(uint16_t)));
    }
    unsigned scale = (tick + 1) * 256;
    if (scale > 4096) {
        scale = 4096;
    }
    unsigned fade = tick < 31 ? (62 - tick * 2) / 4 : 0;
    for (unsigned side = 0; side < 2; ++side) {
        unsigned slot = pair * 2 + side;
        if (slot >= KI_RECORD_CHARACTERS) {
            continue;
        }
        ki_selection_widget_scale(s, p, 0x40, combo_table[slot].title_frame, 160, side ? 135 : 27,
                                  scale);
        const KiRecord *rows = r->combos[combo_table[slot].character];
        for (unsigned i = 0; i < KI_RECORD_COMBO_ROWS; ++i) {
            int y = 44 + (int)i * 15 + (side ? 108 : 0);
            number(s, p, i + 1, 35, y, 3, 1, fade);
            initials(s, p, rows[i].initials, 75, y, fade);
            number(s, p, rows[i].hits, 155, y, 2, 2, fade);
            number(s, p, rows[i].amount, 155, y, 10, 6, fade);
        }
    }
}

unsigned ki_records_page_start(unsigned page) {
    if (page < 2) {
        return page * KI_RECORD_SCORE_PAGE_START;
    }
    return KI_RECORD_COMBO_PAGE_START + (page - 2) * KI_RECORD_COMBO_PAGE_TICKS;
}

static void records_attract(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick,
                            bool background) {
    tick %= KI_RECORD_ATTRACT_TICKS;
    if (tick < KI_RECORD_SCORE_PAGE_START) {
        speed(s, p, r, tick, background);
    } else if (tick < KI_RECORD_COMBO_PAGE_START) {
        scores(s, p, r, tick - KI_RECORD_SCORE_PAGE_START, background);
    } else {
        tick -= KI_RECORD_COMBO_PAGE_START;
        combos(s, p, r, tick / KI_RECORD_COMBO_PAGE_TICKS, tick % KI_RECORD_COMBO_PAGE_TICKS,
               background);
    }
}

void ki_records_attract_draw(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick) {
    records_attract(s, p, r, tick, true);
}

void ki_records_attract_overlay(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick) {
    records_attract(s, p, r, tick, false);
}

void ki_records_short_attract_draw(KiSelection *s, uint16_t *p, const KiRecords *r, unsigned tick,
                                   unsigned character) {
    if (tick < 4 * KI_SESSION_SECOND) {
        speed(s, p, r, 32, true);
    } else if (tick < 8 * KI_SESSION_SECOND) {
        scores(s, p, r, 32, true);
    } else {
        unsigned slot = 0;
        while (slot < KI_RECORD_CHARACTERS && combo_table[slot].character != character) {
            ++slot;
        }
        combos(s, p, r, slot < KI_RECORD_CHARACTERS ? slot / 2 : 0, 32, true);
    }
}
