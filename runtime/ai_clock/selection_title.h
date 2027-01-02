#pragma once
#include "castle_ready.h"
#include "selection_glyph.h"
#include "selection_transition.h"

#ifdef KI_CASTLE_CLOCK
/* Cold v1.5d cabinet, coin pulses at callbacks 600 and 630, Start
 * at 700. Constants between modeled routines are calibrated setup,
 * sound and return costs for this path. No captured timing inputs. */
enum { KI_TITLE_VIDEO = 1695456, KI_TITLE_RAM = 0x800000 };

typedef struct {
    KiCastleSelection state;
    unsigned pulse, age, credits;
    const uint8_t *ram;
    void (*observe)(const char *, uint64_t);
} KiTitleClock;

static inline void title_report(KiTitleClock *t, const char *tag, uint64_t stamp) {
    if (t->observe) {
        t->observe(tag, stamp);
    }
}

static inline uint64_t title_round(uint64_t low, uint64_t phase, unsigned period) {
    return low + (phase % period + period - low % period) % period;
}

/* The deadline belongs to the first instruction group ending after
 * Compare. Recognition on the fourth service includes a sound command. */
static inline unsigned title_service(KiTitleClock *t, uint64_t end) {
    uint64_t stamp = end + 29;
    unsigned cost = castle_start_service(&t->state, stamp);
    title_report(t, "TIMER", stamp);
    unsigned frame = stamp / KI_TITLE_VIDEO;
    if (frame >= 600) {
        unsigned pulse = frame >= 630 ? 2 : 1;
        if (pulse != t->pulse) {
            t->pulse = pulse;
            t->age = 0;
        }
        ++t->age;
        if (t->age == 4) {
            ++t->credits;
            cost += 10364;
        } else if (t->age <= 11) {
            cost -= 2;
        } else if (t->age <= 19) {
            cost--;
        } else if (t->age == 20) {
            cost += 7;
        }
    }
    return cost;
}

static inline unsigned title_poll(KiTitleClock *t, uint64_t start, unsigned period, unsigned a,
                                  unsigned b) {
    uint64_t low = castle_start_due(&t->state) + 1;
    if (low <= start) {
        return 0;
    }
    uint64_t x = title_round(low, start + a, period), y = title_round(low, start + b, period);
    return title_service(t, x < y ? x : y);
}

/* 12614 to 1264C. The six-cycle Cause poll phase includes
 * interrupt time. This profile has at most one service per wait. */
static inline bool title_video(KiTitleClock *t) {
    KiCastleSelection *s = &t->state;
    uint64_t edge = s->now + KI_TITLE_VIDEO - s->now % KI_TITLE_VIDEO;
    title_report(t, "WAIT", s->now);
    if (castle_start_due(s) < edge) {
        s->now += title_poll(t, s->now, 6, 4, 4);
    }
    if (s->now >= edge || castle_start_due(s) <= edge) {
        return false;
    }
    s->now = title_round(edge + 1, s->now + 4, 6);
    title_report(t, "VIDEO", s->now);
    return true;
}

/* Runs, glyphs and projected objects each fit within one Compare
 * interval. Refuse an unsupported boundary even when total work is known. */
static inline bool title_work(KiTitleClock *t, unsigned cost, unsigned end) {
    KiCastleSelection *s = &t->state;
    uint64_t due = castle_start_due(s);
    if (!cost || due < s->now || end > cost) {
        return false;
    }
    if (due < s->now + cost) {
        if (s->now + end <= due) {
            return false;
        }
        s->now += title_service(t, s->now + end);
    } else if (end) {
        return false;
    }
    s->now += cost;
    return s->now <= castle_start_due(s);
}

static inline bool title_still(KiTitleClock *t, unsigned image) {
    const uint8_t *table = t->ram + 0x5a00d4 + 4 * image;
    unsigned off = castle_word(table) - 0x88000000u, limit = castle_word(table + 4) - 0x88000000u;
    if (off >= limit || limit > KI_TITLE_RAM || limit - off < 4 ||
        castle_word(t->ram + off) != (240u << 16 | 320)) {
        return false;
    }
    const uint8_t *runs = t->ram + off + 4;
    unsigned pos = off + 4, pixels = 0;
    while (pixels < 320 * 240) {
        if (limit - pos < 3) {
            return false;
        }
        pixels += 1 + t->ram[pos];
        pos += 3;
    }
    if (pixels != 320 * 240 || limit - pos > 3) {
        return false;
    }
    unsigned cost = 5 * 320 * 240 + 7 * ((pos - off - 4) / 3) + 5 * 240;
    uint64_t due = castle_start_due(&t->state) - t->state.now;
    return title_work(t, cost, due < cost ? ki_backdrop_boundary(runs, (unsigned)due, 0) : 0);
}

static inline bool title_label(KiTitleClock *t, unsigned setup, const char *text) {
    KiCastleSelection *s = &t->state;
    s->now += setup;
    for (; *text; text++) {
        if (*text == ' ') {
            s->now += 23;
            continue;
        }
        unsigned glyph = *text == '/' ? 37 : *text <= '9' ? *text - '0' : *text - 'A' + 10;
        unsigned end;
        unsigned cost = ki_selection_glyph(t->ram, KI_TITLE_RAM, 2, glyph, 0,
                                           castle_start_due(s) - s->now, &end);
        if (!title_work(t, cost, end)) {
            return false;
        }
        if (text[1]) {
            s->now += 28;
        }
    }
    return true;
}

static inline bool title_credits(KiTitleClock *t, unsigned flip) {
    KiCastleSelection *s = &t->state;
    unsigned displayed = 0;
    for (unsigned i = 0; i < 100; i++) {
        unsigned frame = s->now / KI_TITLE_VIDEO + 1;
        bool start = frame == 700;
        if (!t->credits || t->credits > 2 || frame > 700 ||
            (start && (t->credits != 2 || i < 55))) {
            return false;
        }
        /* Screen page alternates and the flip counter wraps at 51. */
        s->now += 67 + ((i + flip) % 51 == 50) + 183 + 3 * !(i % 2) + 8 * (t->credits == 2) +
                  10338 * start;
        if (!title_still(t, 5)) {
            return false;
        }
        s->now += 2;
        title_report(t, "RLE", s->now);
        /* Recognition can change credits during the redraw. Start
         * spends both credits before the prompt is drawn. */
        unsigned value = start ? 0 : t->credits;
        bool prompt = (i + 1) % 32 >= 13;
        if ((prompt && !title_label(t, 367, value == 2 ? "PRESS START" : "INSERT COIN")) ||
            !title_label(t, prompt ? 304 + 2 * (value == 2) : 277, "CREDITS") ||
            !title_label(t, 151,
                         value == 2 ? "2"
                         : value    ? "1"
                                    : "0") ||
            !title_label(t, 500 + 3 * (value != displayed && !start), "1 CREDIT/1 COIN") ||
            !title_label(t, 900, "CREDITS TO START") || !title_label(t, 282, "2") ||
            !title_label(t, 593, "CREDITS TO CONTINUE") || !title_label(t, 282, "2")) {
            return false;
        }
        displayed = value;
        if (i < 55) {
            s->now += 48;
            title_report(t, "ANIM", s->now);
            unsigned end;
            unsigned cost = ki_selection_transition(t->ram, KI_TITLE_RAM, KI_TRANSITION_TITLE, i,
                                                    castle_start_due(s) - s->now, &end);
            if (!title_work(t, cost, end)) {
                return false;
            }
            s->now += 22;
        } else if (start) {
            s->now += 202739;
            title_report(t, "TAIL", s->now - 2);
        } else {
            /* Sound 9 immediately after the last rotation. */
            s->now += 70 + 10265 * (i == 55);
        }
        if (!title_video(t)) {
            return false;
        }
        if (start) {
            return s->now / KI_TITLE_VIDEO == 700;
        }
    }
    return false;
}

static inline bool title_load(KiTitleClock *t, unsigned lba, unsigned count) {
    title_report(t, "DISK", t->state.now);
    if (!castle_start_read(&t->state, lba, count)) {
        return false;
    }
    title_report(t, "END", t->state.now);
    return true;
}

static inline bool title_first_image(KiTitleClock *t, const uint8_t *clip, size_t clip_bytes,
                                     const uint8_t *bank, size_t bank_bytes) {
    KiCastleSelection *s = &t->state;
    if (!title_load(t, 0x1adb0, 0x119e) || s->tick != 3) {
        return false;
    }
    title_report(t, "FOURTH", s->timer);
    s->now += 398;
    if (!title_load(t, 0xa50, 10)) {
        return false;
    }
    s->now += 57787;
    if (!title_still(t, 6)) {
        return false;
    }
    s->now += 20567;
    if (!title_video(t)) {
        return false;
    }
    s->now += 123172;
    /* The single title image is outside the fight loader's LBA
     * range. The Compare service fits inside the seek. */
    title_report(t, "DISK", s->now);
    s->now += 4114;
    unsigned delta = (KI_TITLE_LAST_SECTOR - 49) / 560 - s->cylinder;
    if (castle_start_due(s) >= s->now + castle_start_wait(delta, 0)) {
        return false;
    }
    unsigned paused = title_poll(t, s->now, 7, 3, 4);
    if (!paused || s->tick != 5) {
        return false;
    }
    s->now += castle_start_wait(delta, paused) + 50 * 1295 + 49 * (2 + 32);
    s->cylinder = KI_TITLE_LAST_SECTOR / 560;
    title_report(t, "END", s->now);
    s->now += 7812;
    if (!title_video(t)) {
        return false;
    }
    s->now += 932;
    /* One frame spans several deadlines. Move its origin by each
     * service duration and ask the decoder for the next group. */
    unsigned cost = 0;
    while (!cost || castle_start_due(s) < s->now + cost) {
        if (castle_start_due(s) < s->now) {
            return false;
        }
        unsigned due = castle_start_due(s) - s->now, end;
        cost = ki_movie_title_work(clip, clip_bytes, bank, bank_bytes, due, &end);
        if (!cost || end <= due || end > cost) {
            return false;
        }
        s->now += title_service(t, s->now + end);
    }
    s->now += cost + 107757;
    return true;
}

/* A static pass contains a five-cycle screen copy and a nine-cycle
 * Count wait. The initial two video waits count toward the flip. */
static inline bool title_idle(KiTitleClock *t) {
    KiCastleSelection *s = &t->state;
    uint64_t epoch = ki_cold_count_epoch();
    unsigned passes = 2;
    for (; t->age < 4; passes++) {
        if (passes >= 100 || !title_video(t)) {
            return false;
        }
        uint64_t sample = s->now + 129 + (passes % 51 == 50);
        title_report(t, "SAMPLE", sample);
        uint64_t goal = epoch + 2 * ((sample - epoch) / 2 + 0x1a3ec0);
        uint64_t copy = sample + 801;
        s->now = copy + 8 + 5 * (320 * 240 * 2 / 8);
        if (castle_start_due(s) < s->now) {
            s->now += title_poll(t, copy, 5, 1, 2);
        }
        title_report(t, "POLL", s->now);
        while (castle_start_due(s) < goal) {
            unsigned cost = title_poll(t, s->now, 9, 2, 7);
            if (!cost) {
                return false;
            }
            s->now += cost;
        }
        s->now = title_round(goal + 3, s->now + 7, 9);
        title_report(t, "EXIT", s->now);
        s->now += t->age < 4 ? 1458 : 0x894b;
    }
    /* The 2AF80 loop executes one million three-cycle iterations.
     * At the 2AF7C boundary its first group ends two cycles later. */
    title_report(t, "DELAY", s->now);
    const unsigned delay = 3 * 1000000 - 1;
    while (castle_start_due(s) < s->now + delay) {
        unsigned cost = title_poll(t, s->now, 3, 2, 2);
        if (!cost) {
            return false;
        }
        s->now += cost;
    }
    s->now += delay;
    title_report(t, "RESUME", s->now);
    s->now += 202320;
    return title_video(t) && title_credits(t, passes);
}

/* Predict the first selection video exit from private selection RAM,
 * the 50-sector title clip and the selection movie directory. */
static inline bool ki_selection_title(KiCastleSelection *out, const uint8_t *ram, size_t ram_bytes,
                                      const uint8_t *clip, size_t clip_bytes, const uint8_t *bank,
                                      size_t bank_bytes, void (*observe)(const char *, uint64_t)) {
    if (!out || !ram || ram_bytes != KI_TITLE_RAM || !clip || clip_bytes != 50 * 512 || !bank ||
        bank_bytes < KI_MOVIE_DIRECTORY_BYTES) {
        return false;
    }
    uint64_t boot = ki_fresh_boot_sample();
    /* First Compare is armed 341 cycles before the ladder sample
     * with half a million Count ticks. Represent it as a periodic due. */
    KiTitleClock t = {
        .state = {.now = boot + 20583, .timer = boot - 341 + 1000000 - 2 * 0xcb735, .tick = 59},
        .ram = ram,
        .observe = observe};
    if (!title_first_image(&t, clip, clip_bytes, bank, bank_bytes) || !title_idle(&t)) {
        return false;
    }
    *out = t.state;
    return true;
}
#endif
