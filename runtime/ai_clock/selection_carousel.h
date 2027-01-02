#pragma once

/* 250F4 blended portrait. Each 252E0 row contains eleven groups of
 * three loads, the blend and two stores, then pointer advance and branch. */
static inline void ki_carousel_blend(unsigned first, unsigned lines, unsigned due,
                                     unsigned *boundary) {
    if (due < first || due >= first + 158 * lines) {
        return;
    }
    unsigned x = (due - first) % 158;
    if (!x) {
        *boundary = due + 1;
    } else if (x >= 152) {
        /* The eleventh 25314 branch falls through after SDL. Its
         * pointer advance and delay slot retire with the row branch. */
        *boundary = due - x + 158;
    } else {
        unsigned p = (x - 1) % 14;
        *boundary = due - p + (p < 3 ? p + 1 : p < 10 ? 10 : p == 10 ? 11 : 14);
    }
}

/* 107A8 cursor. The first 14 rows (arrow, blank, three solid lines)
 * are always visible. The clip at the top of the screen shortens the
 * two-sided outline, then the final three solid lines. */
static inline unsigned ki_carousel_cursor(unsigned start, unsigned height, unsigned due,
                                          unsigned *boundary) {
    unsigned outline = height < 56 ? height - 14 : 42;
    unsigned first = start + 155 + (height < 59) + 1181 + 17 + 3 * 197;
    if (due >= first && due < first + 97 * outline) {
        unsigned x = (due - first) % 97;
        /* 10D24 row dispatch, then two 10DC4 spans. The three byte
         * loads precede a multiply through the 10DF0 branch and delay. */
        if (x >= 19) {
            unsigned span = x < 59 ? 19 : 59;
            unsigned p = x - span;
            if (p < 15) {
                *boundary = due - p + (p < 3 ? p + 1 : 15);
            }
        }
    }
    unsigned solid = first + 97 * outline;
    unsigned end = solid + 197 * (height - 14 - outline);
    /* 10D70 jumps to the first solid span via the delay slot. */
    if (due >= solid && due < end) {
        unsigned x = (due - solid) % 197;
        if (x == 17 || x == 18) {
            *boundary = due - x + 19;
        }
    }
    return end + 7;
}

/* 2B22C..2B240. First Arcade selection, stationary P1 and inactive P2.
 * Pass is one-based, age is zero through the confirm callback and one
 * at the first update consuming it. Only report modeled Compare groups. */
static inline unsigned ki_selection_carousel(unsigned pass, unsigned age, unsigned due,
                                             unsigned *boundary) {
    if (!pass || age > pass) {
        *boundary = 0;
        return 0;
    }
    *boundary = due < 2 ? 2 : 0; /* JAL 244FC */
    if (age > 1) {
        /* 24840 retracts from y=6 by two per update. */
        return age > 27 ? 27 : 50 + 3 * (age == 27);
    }
    unsigned lines = pass < 23 ? 2 * pass : 46;
    unsigned clip = lines < 46 ? 9 : 0;
    unsigned work = 79 + 2 * (pass <= 25);
    /* 248C4 draws two runs of ten. Seven slots on the left and six
     * on the right are offscreen. Only the center is opaque (253AC). */
    work += 7 * 96;
    for (unsigned i = 0; i < 7; ++i) {
        if (i == 3) {
            work += 74 + clip;
            /* 253AC copies eleven opaque doublewords. Each SDR
             * retires four instructions after the preceding SDL. */
            if (due >= work && due < work + lines * 81) {
                unsigned x = (due - work) % 81;
                if (x >= 1 && x < 78) {
                    unsigned part = (x - 1) % 7;
                    *boundary = due - part + (part == 0 ? 1 : part < 4 ? 4 : 7);
                }
            }
            work += lines * 81 + 32 + 23;
        } else {
            work += 77 + clip;
            ki_carousel_blend(work, lines, due, boundary);
            work += lines * 158 + 32 + (i < 3 ? 25 : 23);
            if (i == 2) {
                work += 7; /* reset list and enter center slot */
            }
        }
    }
    work += 6 * 96 + 10 + 449 + 11;
    work = ki_carousel_cursor(work, pass < 24 ? 12 + 2 * pass : 59, due, boundary);
    if (age == 1) {
        /* 2473C..247AC lock, 247AC..247FC announcement via 03E08
         * (DCS ready), then 247FC..24830 initialize the hold. */
        work += 106 + 17 + 20 + 10260 + 12;
    } else {
        work += 108; /* idle path to 24830 */
    }
    return work + 4 + 9;
}
