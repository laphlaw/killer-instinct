#pragma once
#include "selection_title.h"

/* Two single-frame coin pulses during the records display. The Start
 * used to shorten that display is distinct from the paid Start. */
typedef struct {
    KiTitleInputs inputs;
    unsigned skip;
} KiPaidRetry;

static inline unsigned retry_text_end(KiSelectionFonts fonts, const char *text, unsigned font,
                                      unsigned start, unsigned due) {
    while (*text && start <= due) {
        unsigned ch = *text++;
        if (ch == ' ') {
            start += 23;
            continue;
        }
        unsigned glyph = ch >= 'A' ? ch - 'A' + 10 : ch - '0';
        unsigned end;
        unsigned n = ki_selection_bank_glyph(fonts, font, glyph, 0, due - start, &end);
        if (!n || end) {
            return n ? start + end : 0;
        }
        start += n + 28;
    }
    return 0;
}

/* 278EC to the wait at 12614, or to 279E4 on the last pass.
 * Only the initial countdown digit and the paid two-credit prompt are
 * covered. Resolve the actual load/store group when Compare interrupts. */
static inline bool retry_pass(KiTitleClock *t, unsigned flip, unsigned remaining, unsigned age,
                              bool skip, bool accept) {
    KiCastleSelection *s = &t->state;
    unsigned due = castle_start_due(s) - s->now;
    unsigned end = 0;
    unsigned cost;
    unsigned copy = 49 + flip;
    if (due >= copy && due < copy + 19200 * 6) {
        unsigned off = (due - copy) % 6;
        end = due - off + (off == 0 ? 1 : off < 3 ? 3 : 6);
    }
    if (remaining) {
        cost = 213888 + flip + (remaining == 1 ? (skip ? 37 : 41) : 0);
        if (!end && due < cost) {
            end = retry_text_end(t->fonts, "GAME OVER", 0, 115754 + flip, due);
        }
    } else {
        if (age >= 64 || t->credits != 2) {
            return false;
        }
        /* 285E8 starts the sound once. 28854 blinks the Start
         * message. Accepting spends the credits before 23208. */
        unsigned setup = flip + 2 * accept + 10278 * (age == 0);
        unsigned blink = ((age + 1) & 31) >= 13 ? 30097 : 0;
        cost = 236932 + setup + blink + 476 * accept;
        if (!end && due < cost) {
            end = retry_text_end(t->fonts, "CONTINUE", 0, 115750 + setup, due);
            if (!end) {
                end = retry_text_end(t->fonts, "9", 1, 210158 + setup, due);
            }
            if (!end && blink) {
                end = retry_text_end(t->fonts, "PRESS START", 2, 214118 + setup, due);
            }
            if (!end) {
                unsigned credits = setup + blink + 7 * accept;
                end = retry_text_end(t->fonts, "CREDITS", 2, 214040 + credits, due);
                if (!end) {
                    end = retry_text_end(t->fonts, accept ? "0" : "2", 2, 234527 + credits, due);
                }
            }
        }
    }
    return title_work(t, cost, end);
}

/* Paired writes at 2DA58 and 2DA84 for each of three records
 * blocks on cylinder zero. 2DA1C waits one million iterations after
 * each write. Multiple Compare services may cross a single wait. */
static inline bool retry_store(KiTitleClock *t) {
    KiCastleSelection *s = &t->state;
    static const unsigned gaps[] = {21, 6615, 21, 8089, 21, 202506};
    if (s->cylinder || !title_work(t, 4 + 15333, 0)) {
        return false;
    }
    for (unsigned i = 0; i < 6; ++i) {
        if (!title_work(t, i < 4 ? 15164 : 37258, 0)) {
            return false;
        }
        uint64_t stop = s->now + 3000001;
        while (castle_start_due(s) < stop) {
            uint64_t end = title_round(castle_start_due(s) + 1, stop, 3);
            if (end <= s->now || end > stop) {
                return false;
            }
            unsigned service = title_service(t, end);
            stop += service;
            s->now = end + service;
        }
        s->now = stop;
        if (!title_work(t, gaps[i], 0)) {
            return false;
        }
    }
    return true;
}

/* Input callbacks use the same video numbering as the title.
 * Begin at the first records poll and finish at 22E74. */
static inline bool ki_paid_retry(KiCastleSelection *state, KiPaidRetry retry, KiSelectionFonts fonts,
                                 void (*observe)(const char *, uint64_t)) {
    KiTitleClock t = {.state = *state, .inputs = retry.inputs, .fonts = fonts, .observe = observe};
    unsigned first = state->now / KI_TITLE_VIDEO + 1;
    unsigned hold = retry.skip ? retry.skip - first + 1 : 80;
    if (!fonts.bank || !hold || hold > 80 || t.inputs.coin[0] < first ||
        t.inputs.coin[1] <= t.inputs.coin[0] || t.inputs.coin[1] - t.inputs.coin[0] < 20 ||
        t.inputs.coin[1] >= first + hold || t.inputs.start < first + hold ||
        t.inputs.start >= first + hold + 64) {
        return false;
    }
    for (unsigned i = 0;; ++i) {
        bool accept = first + i == t.inputs.start;
        title_report(&t, "PASS", t.state.now);
        if (!retry_pass(&t, (10 + i) % 51 == 50, i < hold ? hold - i : 0,
                        i < hold ? 0 : i - hold, retry.skip != 0, accept)) {
            return false;
        }
        if (accept) {
            break;
        }
        if (!title_video(&t) || !title_work(&t, 11, 0)) {
            return false;
        }
    }
    if (!retry_store(&t)) {
        return false;
    }
    *state = t.state;
    return true;
}
