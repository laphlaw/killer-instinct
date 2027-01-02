#pragma once
#include "runtime/selection.h"
#include "boot.h"

/* Color bytes have no effect on the C598 instruction path. The five
 * validated run lists borrow the selection UI bank. */
typedef struct {
    const uint8_t *runs[5];
    unsigned count[5];
    KiSelectionBackdrop animation;
} KiBackdropClock;

static inline bool ki_backdrop_cold(KiBackdropClock *clock, const uint8_t *ui, size_t bytes,
                                    bool freeplay) {
    if (!ui || bytes < 18720 + 0xec || memcmp(ui, "KISU", 4) || castle_word(ui + 8) != bytes ||
        castle_word(ui + 20) != 18720) {
        return false;
    }
    ui += 18720;
    bytes -= 18720;
    for (unsigned i = 0; i < 5; ++i) {
        unsigned pos = castle_word(ui + 0xd4 + 4 * i) - 0x885a0000u;
        unsigned end = castle_word(ui + 0xd8 + 4 * i) - 0x885a0000u;
        if (end > bytes || pos >= end || end - pos < 4 ||
            castle_word(ui + pos) != (240u << 16 | 320)) {
            return false;
        }
        clock->runs[i] = ui + pos + 4;
        unsigned pixels = 0, runs = 0;
        for (pos += 4; pixels < 320 * 240; pos += 3) {
            if (end - pos < 3) {
                return false;
            }
            pixels += ui[pos] + 1;
            ++runs;
        }
        if (pixels != 320 * 240 || end - pos > 3) {
            return false;
        }
        clock->count[i] = runs;
    }
    KiSession session = {0};
    uint32_t count = (uint32_t)((ki_fresh_boot_sample() + freeplay - ki_cold_count_epoch()) >> 1);
    ki_session_ladder_init(&session, count | 0xaaaaaaaau);
    clock->animation = (KiSelectionBackdrop){.rng = session.rng};
    return true;
}

static inline bool ki_backdrop_start(KiBackdropClock *clock, const uint8_t *ui, size_t bytes) {
    return ki_backdrop_cold(clock, ui, bytes, false);
}

/* A taken C624 ends the repeat branch. On fallthrough the next
 * accounting point is the jump and delay slot at C62C. A run can
 * straddle a scanline, including at its final pixel. */
static inline unsigned ki_backdrop_boundary(const uint8_t *run, unsigned due, unsigned start) {
    if (due < start) {
        return 0;
    }
    unsigned pixels = 0, at = start;
    while (pixels < 320 * 240) {
        unsigned n = 1 + *run;
        run += 3;
        at += 4;
        if (at > due) {
            return at;
        }
        if (due < at + 2) {
            return due + 1;
        }
        at += 5;
        if (at > due) {
            return at;
        }
        for (unsigned j = 0; j < n; ++j) {
            if (++at > due) {
                return at;
            }
            at += 2;
            if (at > due) {
                return at;
            }
            if (++pixels % 320 == 0) {
                at += 5;
                if (at > due) {
                    return at;
                }
            }
            if (j + 1 < n) {
                at += 2;
                if (at > due) {
                    return at;
                }
            }
        }
    }
    return 0;
}

/* One 2B1DC..2B1E4. A zero boundary means no qualified service.
 * The caller adds interrupt duration separately. */
static inline unsigned ki_backdrop_step(KiBackdropClock *clock, unsigned pass, unsigned due,
                                        unsigned *boundary) {
    KiSelectionBackdrop *b = &clock->animation;
    unsigned phase = b->phase;
    ki_selection_backdrop_step(b);
    unsigned update = phase ? 21 + !b->phase : 25 + 32 * !!b->phase;
    update += 31 * !(b->countdown & 3) + (b->variant < 2) + (b->variant < 3);
    unsigned setup = update + 26 + 3 * !(pass & 1);
    unsigned total = setup + 5 * 320 * 240 + 7 * clock->count[b->frame] + 5 * 240 + 6;
    *boundary = due < total ? ki_backdrop_boundary(clock->runs[b->frame], due, setup) : 0;
    return total;
}
