#pragma once

/* 2A848 and 250F4 draw the shadow and opaque portrait respectively.
 * Return the cost including register restoration. Only publish a Compare
 * boundary for groups covered by the selection or movie controls. */
static inline unsigned ki_ladder_sprite(int y, bool shadow, unsigned start, unsigned due,
                                        unsigned *boundary) {
    if (y < -45) {
        return (shadow ? 35 : 44) + 32;
    }
    if (y >= 240) {
        return (shadow ? 38 : 46) + 32;
    }
    unsigned lines = y < 0 ? 46 + y : y >= 194 ? 240 - y : 46;
    unsigned setup = (shadow ? 64 : 74) + 9 * (y < 0) + 2 * (y >= 194);
    unsigned stride = shadow ? 114 : 81;
    unsigned first = start + setup;
    unsigned end = first + stride * lines;
    if (shadow && y >= 0 && due >= start + 38 && due < start + 42) {
        *boundary = start + 42; /* 2A8E8 branches past the top clip. */
    } else if (due >= first && due < end) {
        unsigned x = (due - first) % stride;
        unsigned row = due - x;
        /* 2A96C or 253AC, eleven eight-byte groups and the row branch. */
        if (!x) {
            *boundary = row + 1;
        } else if (x >= stride - 3) {
            *boundary = row + stride;
        } else if (shadow) {
            unsigned p = (x - 1) % 10;
            *boundary = due - p + (p < 2 ? p + 1 : p < 7 ? 7 : p == 7 ? 8 : 10);
        } else {
            unsigned p = (x - 1) % 7;
            *boundary = due - p + (p == 0 ? 1 : p < 4 ? 4 : 7);
        }
    } else if (!shadow && due >= first - 11 && due < first - 1) {
        *boundary = first - 1; /* JR to 253A8 */
    } else if (!shadow && due >= end && due < end + 30) {
        *boundary = due + 1;
    }
    return end - start + 32;
}

/* 2B1E4..2B1EC on the opening rung. A zero age means the second
 * portrait is still unconfirmed. The scroll advances before drawing. */
static inline unsigned ki_selection_ladder(unsigned age, unsigned due, unsigned *boundary) {
    *boundary = 0;
    if (!age) {
        return 21;
    }
    int scroll = age < 154 ? 616 - 4 * age : 0;
    unsigned work = age <= 154 ? 56 : 51;
    for (int i = 0; i < 11; ++i) {
        int y = 90 + scroll - 56 * i;
        work += 9;
        work += ki_ladder_sprite(y + 4, true, work, due, boundary);
        work += 2;
        work += ki_ladder_sprite(y, false, work, due, boundary);
        work += 5;
    }
    return work + 8;
}
