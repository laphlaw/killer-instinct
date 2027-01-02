#pragma once
#include "selection_glyph.h"

/* The cold one-player prompt counts passes from one. Confirmation
 * occurs on the pass after the button edge. First finish the ladder
 * scroll, then stop each looping portrait on pose ten. */
static inline unsigned ki_selection_lock(unsigned first, unsigned initial) {
    return first + (90 - initial % 80) % 80;
}

/* 2B240..2B344. Includes menu input, the portrait hold counter and
 * the fading selection countdown. Excludes any Compare service. */
static inline unsigned ki_selection_bank_status(KiSelectionFonts fonts, unsigned pass,
                                                unsigned confirm, unsigned due,
                                                unsigned *boundary) {
    if (boundary) {
        *boundary = 0;
    }
    if (!pass || !confirm || pass > 1500 || confirm > 1500) {
        return 0;
    }
    /* 2C0E4 and 2B3F0 take 41 cycles. The next three input calls
     * change path as the second player joins. */
    unsigned work = 41 + (pass < confirm ? 56 : pass == confirm ? 48 : 52);
    if (pass > confirm) {
        unsigned first = confirm + 154;
        unsigned left = ki_selection_lock(first, first);
        unsigned right = ki_selection_lock(first, 155);
        unsigned both = left > right ? left : right;
        work += 13;
        if (pass % 80 == 10 || pass >= left) {
            work += 5;
            if ((pass - confirm + 1) % 80 == 10 || pass >= right) {
                work += 12 + 3 * (pass < both + 30);
            }
        }
        return work;
    }
    /* 2C1A8 divides the scaled countdown by 1500. The remainder
     * controls the fade and the quotient selects a single digit. */
    unsigned count = (1501 - pass) * 10;
    unsigned digit = count / 1500, remainder = count % 1500;
    unsigned fade = (remainder < 750 ? 750 - remainder : remainder - 750) / 8;
    work += 85 + 4 * (pass == confirm) + (remainder < 750) + (fade >= 63) + (digit > 9) +
            5 * (pass % 80 == 10);
    if (digit > 9) {
        digit = 9;
    }
    if (fade > 63) {
        fade = 63;
    }
    if (!digit) {
        return work + 1;
    }
    unsigned end;
    unsigned cost = ki_selection_bank_glyph(fonts, 1, digit, fade, due - work, &end);
    if (!cost) {
        return 0;
    }
    if (boundary && end) {
        *boundary = work + end;
    }
    return work + cost + 4;
}

static inline unsigned ki_selection_status(const uint8_t *ram, size_t size, unsigned pass,
                                           unsigned confirm, unsigned due, unsigned *boundary) {
    return ki_selection_bank_status(ki_selection_ram_fonts(ram, size), pass, confirm, due,
                                    boundary);
}

/* 2B364 through the next 2B178. The 125D4 cache sweep visits
 * 256 pairs of lines, with a branch every five instructions. */
static inline unsigned ki_selection_tail(unsigned pass, unsigned confirm, unsigned due,
                                         unsigned *boundary) {
    if (boundary) {
        *boundary = 0;
    }
    if (!pass || !confirm || pass > 1500 || confirm > 1500) {
        return 0;
    }
    if (boundary && due >= 16 && due < 16 + 256 * 5) {
        *boundary = due + 5 - (due - 16) % 5;
    }
    /* The prompt delay runs down over the first 29 passes. The
     * input edge arrives one pass before the confirmation. */
    return 1445 + 2 * (pass < 30) + (pass + 1 == confirm);
}
