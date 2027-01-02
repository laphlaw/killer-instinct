#pragma once
#include "altar_sprites.h"
#include "selection_glyph.h"

typedef struct {
    unsigned frame[2], hold, prompt;
    bool retry;
    KiLabelCosts labels;
} KiSelectionFighters;

/* 224F4 centered font 2 strings in the cold one-player cabinet.
 * 226A4 advances a space without entering the pixel renderer. */
static inline unsigned ki_selection_bank_string(KiLabelCosts *cache, KiSelectionFonts fonts,
                                                const char *s, unsigned work, unsigned due,
                                                unsigned *boundary) {
    for (; *s; ++s) {
        if (*s == ' ') {
            work += 23;
            continue;
        }
        unsigned end;
        unsigned cost = ki_selection_label_glyph(cache, fonts, *s - 'A' + 10, due - work, &end);
        if (!cost) {
            return 0;
        }
        if (end) {
            *boundary = work + end;
        }
        work += cost + (s[1] ? 28 : 0);
    }
    return work;
}

static inline unsigned ki_selection_string(const uint8_t *ram, size_t bytes, const char *s,
                                           unsigned work, unsigned due, unsigned *boundary) {
    return ki_selection_bank_string(NULL, ki_selection_ram_fonts(ram, bytes), s, work, due,
                                    boundary);
}

/* 2B1EC..2B204, P1 Combo and the shuffled first CPU opponent. The second portrait
 * starts one step into its animation. Age one is the first ladder pass. */
static inline unsigned ki_selection_bank_fighters(KiSelectionFighters *state, bool freeplay,
                                                  KiSelectionFonts fonts, const uint8_t *ui,
                                                  size_t size, unsigned pass, unsigned age,
                                                  unsigned due, unsigned *boundary) {
    *boundary = 0;
    if (!ui || size < 18720 + 0xec || !pass || state->hold > 30) {
        return 0;
    }
    ui += 18720;
    size -= 18720;
    unsigned scroll = age < 154 ? 616 - age * 4 : 0;
    bool names = (pass - 1 + state->prompt) % 79 < 29;
    unsigned work = 3;
    for (unsigned side = 0; side < 2; ++side) {
        if (side) {
            work += 3;
            if (!age) {
                /* The inactive slot is retained on reselect. */
                state->frame[1] = !state->retry;
                if (names) {
                    return work + 15;
                }
                work = ki_selection_bank_string(&state->labels, fonts,
                                                freeplay ? "FREE PLAY" : "INSERT COIN",
                                                work + (freeplay ? 317 : 374), due, boundary);
                return work ? work + 44 : 0;
            }
        }
        bool frozen = age > 154 && state->frame[side] == 10;
        if (!frozen) {
            state->frame[side] = (state->frame[side] + 1) % 80;
        }
        unsigned frame = state->frame[side];
        unsigned group = castle_word(ui + 0x5c + 8 * (side ? (freeplay ? 2 : 6) : 0)) - 0x885a0000u;
        if (group > size - 88) {
            return 0;
        }
        unsigned offset = castle_word(ui + group + 8 + 4 * (frame / 4));
        unsigned limit = castle_word(ui + group + 4);
        if (limit > size - group || offset > limit || limit - offset < 8) {
            return 0;
        }
        const uint8_t *sprite = ui + group + offset;
        unsigned setup = age ? (side ? 345 : 332) : 315;
        if (age > 154) {
            setup += side ? 6 : 2;
            if (side && age == 155) {
                setup += 10274; /* 242F8 announces the opponent once */
            }
        }
        work += setup + (frame == 0) - 4 * frozen;
        /* 25718 resolves the fighter table and the palette pair. */
        if (!age && due >= work - 273 && due < work - 263) {
            *boundary = work - (due < work - 268 ? 268 : 263);
        }
        /* Palette copy at 02018 before the scrolling fighter draw. */
        if (age && age <= 154 && due >= work - 250 && due < work - 58) {
            unsigned p = (due - (work - 250)) % 6;
            *boundary = due - p + (p == 0 ? 1 : p < 3 ? 3 : 6);
        }
        unsigned x = side ? 240 + scroll : 80;
        KiCastleSprite actor = {
            .sx = x << 16, .sy = 176 << 16, .mirror = side, .scale = 4096, .stretch = 4096};
        KiCastleDisplay profile = {0};
        unsigned cost = castle_regular(&profile, &actor, sprite, limit - offset);
        if (!cost || profile.failed) {
            return 0;
        }
        int left = (int)(side ? 320 - x : x) - (int16_t)castle_word(sprite);
        bool full = left >= (int)side && left + (int)(castle_word(sprite + 4) & 65535) <= 320;
        if (due >= work && due < work + cost && full) {
            unsigned lag = altar_sprite_delay(sprite, limit - offset, side, due - work);
            if (lag) {
                *boundary = due + lag - 29;
            }
        }
        work += cost + 2 * (cost == 106);
        if (!age || (names && x <= 260)) {
            work += age ? 57 : 51;
            work = ki_selection_bank_string(
                &state->labels, fonts, side ? (freeplay ? "THUNDER" : "SABREWULF") : "COMBO",
                work + (side ? (freeplay ? 249 : 297) : 201), due, boundary);
            if (!work) {
                return 0;
            }
            /* 226EC reads the string terminator. */
            if (due == work + 12) {
                *boundary = work + 13;
            }
            work += age ? 58 : 48;
        } else {
            work += names ? 70 : 52;
        }
        if (state->hold == 30) {
            work += 3;
        }
    }
    if (age > 154 && state->frame[0] == 10 && state->frame[1] == 10) {
        ++state->hold;
    }
    return work;
}

static inline unsigned ki_selection_fighters(KiSelectionFighters *state, const uint8_t *ram,
                                             size_t bytes, const uint8_t *ui, size_t size,
                                             unsigned pass, unsigned age, unsigned due,
                                             unsigned *boundary) {
    return ki_selection_bank_fighters(state, false, ki_selection_ram_fonts(ram, bytes), ui, size,
                                      pass, age, due, boundary);
}
