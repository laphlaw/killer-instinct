#pragma once
#include "castle_ready.h"
#include "selection_glyph.h"
#include "selection_transition.h"

#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
/* Cold v1.5d cabinet. Constants between modeled routines are calibrated setup,
 * sound and return costs for this path. No captured timing inputs. */
enum { KI_TITLE_VIDEO = 1695456, KI_TITLE_RAM = 0x800000 };

/* One-frame pulses on the two-credit arcade path. These describe
 * virtual cabinet callbacks only. They never change native credit policy. */
typedef struct {
    unsigned coin[2], start;
} KiTitleInputs;

typedef struct {
    KiCastleSelection state;
    KiTitleInputs inputs;
    KiSelectionPages pages;
    KiSelectionFonts fonts;
    const KiTitleShape *shape;
    const uint8_t *banner;
    size_t banner_bytes;
    unsigned banner_cost;
    unsigned pulse, age, credits;
    bool freeplay;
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
    if (frame >= t->inputs.coin[0]) {
        unsigned pulse = frame >= t->inputs.coin[1] ? 2 : 1;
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
    const uint8_t *data = t->banner;
    size_t bytes = t->banner_bytes;
    if (!data || image != 5) {
        if (!t->ram) {
            return false;
        }
        const uint8_t *table = t->ram + 0x5a00d4 + 4 * image;
        unsigned off = castle_word(table) - 0x88000000u,
                 limit = castle_word(table + 4) - 0x88000000u;
        if (off >= limit || limit > KI_TITLE_RAM) {
            return false;
        }
        data = t->ram + off;
        bytes = limit - off;
    }
    if (bytes < 4 || castle_word(data) != (240u << 16 | 320)) {
        return false;
    }
    const uint8_t *runs = data + 4;
    /* The banner is immutable throughout this replay. Validate its
     * runs once, then walk them only for services during the draw. */
    unsigned cost = image == 5 ? t->banner_cost : 0;
    if (!cost) {
        unsigned pos = 4, pixels = 0;
        while (pixels < 320 * 240) {
            if (bytes - pos < 3) {
                return false;
            }
            pixels += 1 + data[pos];
            pos += 3;
        }
        if (pixels != 320 * 240 || bytes - pos > 3) {
            return false;
        }
        cost = 5 * 320 * 240 + 7 * ((pos - 4) / 3) + 5 * 240;
        if (image == 5) {
            t->banner_cost = cost;
        }
    }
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
        unsigned cost =
            ki_selection_bank_glyph(t->fonts, 2, glyph, 0, castle_start_due(s) - s->now, &end);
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
    /* 2AFA4 initializes the paid-title timeout to 600 passes. */
    for (unsigned i = 0; i < 600; i++) {
        unsigned frame = s->now / KI_TITLE_VIDEO + 1;
        bool start = frame == t->inputs.start;
        if (frame > t->inputs.start || (start && i <= 55) ||
            (!t->freeplay &&
             (!t->credits || t->credits > 2 || (start && (t->credits != 2 || t->age < 20))))) {
            return false;
        }
        /* Screen page alternates and the flip counter wraps at 51. */
        s->now += 67 + ((i + flip) % 51 == 50) + 183 + 3 * !(i % 2) + 8 * (t->credits == 2) +
                  10338 * start + t->freeplay * (12 + 4 * start);
        if (!title_still(t, 5)) {
            return false;
        }
        s->now += 2;
        title_report(t, "RLE", s->now);
        /* Recognition can change credits during the redraw. Start
         * spends both credits before the prompt is drawn. */
        unsigned value = start ? 0 : t->credits;
        bool prompt = (i + 1) % 32 >= 13;
        if (t->freeplay) {
            /* 23E8C still compares the actual credits before 23F00
             * replaces the lower credit/price lines with FREE PLAY. */
            if ((prompt && !title_label(t, 367, "INSERT COIN")) ||
                !title_label(t, prompt ? 343 : 316, "FREE PLAY")) {
                return false;
            }
            s->now += 36;
        } else if ((prompt && !title_label(t, 367, value == 2 ? "PRESS START" : "INSERT COIN")) ||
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
            unsigned cost = ki_selection_transition_work(t->ram, KI_TITLE_RAM, NULL, t->shape,
                                                         KI_TRANSITION_TITLE, i,
                                                         castle_start_due(s) - s->now, &end);
            if (!title_work(t, cost, end)) {
                return false;
            }
            s->now += 22 + 7 * t->freeplay;
        } else if (start) {
            s->now += 202739;
            title_report(t, "TAIL", s->now - 2);
        } else {
            /* Sound 9 immediately after the last rotation. */
            s->now += 70 + 7 * t->freeplay + 10265 * (i == 55);
        }
        if (!title_video(t)) {
            return false;
        }
        if (start) {
            /* The credit loop alternates page pointers from its own
             * first draw. F60E also includes the preceding idle flips. */
            t->pages = (KiSelectionPages){.flip = (flip + i + 1) % 51,
                                          .parity = i & 1, .freeplay = t->freeplay};
            return s->now / KI_TITLE_VIDEO == t->inputs.start;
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
    s->now += 20567 - 8 * t->freeplay;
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
    s->now += 7812 - 5 * t->freeplay;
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
    s->now += cost + 107757 - 5 * t->freeplay;
    return true;
}

/* A static pass contains a five-cycle screen copy and a nine-cycle
 * Count wait. The initial two video waits count toward the flip. */
static inline bool title_idle_passes(KiTitleClock *t, unsigned *count) {
    KiCastleSelection *s = &t->state;
    uint64_t epoch = ki_cold_count_epoch();
    unsigned passes = 2;
    for (; t->age < 4; passes++) {
        if (t->freeplay && passes == 103) {
            break;
        }
        if ((!t->freeplay && passes >= 100) || !title_video(t)) {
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
        s->now += t->freeplay ? (passes == 102 ? 123079 : 1453) : t->age < 4 ? 1458 : 0x894b;
    }
    *count = passes;
    return true;
}

static inline bool title_delay(KiTitleClock *t, unsigned passes) {
    KiCastleSelection *s = &t->state;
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

/* The first Compare is armed 341 cycles before the ladder sample
 * with half a million Count ticks. Represent it as a periodic due. */
static inline bool ki_title_prepare(KiTitleClock *t, const uint8_t *ram, size_t ram_bytes,
                                    const uint8_t *clip, size_t clip_bytes, const uint8_t *bank,
                                    size_t bank_bytes, void (*observe)(const char *, uint64_t)) {
    if (!t || !ram || ram_bytes != KI_TITLE_RAM || !clip || clip_bytes != 50 * 512 || !bank ||
        bank_bytes < KI_MOVIE_DIRECTORY_BYTES) {
        return false;
    }
    uint64_t boot = ki_fresh_boot_sample();
    *t = (KiTitleClock){
        .state = {.now = boot + 20583, .timer = boot - 341 + 1000000 - 2 * 0xcb735, .tick = 59},
        .inputs = {{UINT32_MAX, UINT32_MAX}, UINT32_MAX},
        .ram = ram,
        .fonts = ki_selection_ram_fonts(ram, ram_bytes),
        .observe = observe};
    return title_first_image(t, clip, clip_bytes, bank, bank_bytes);
}

/* USA Free takes one extra instruction after Compare is armed and
 * before the shuffle Count read. With no coins the entire first still
 * elapses. Stop at the Count poll following the next clip's first
 * decode, before testing Start. No button or trace data is baked in. */
static inline bool ki_title_free_prepare(KiTitleClock *t, const uint8_t *ram, size_t ram_bytes,
                                         const uint8_t *clip, size_t clip_bytes,
                                         const uint8_t *intro, size_t intro_bytes,
                                         const uint8_t *bank, size_t bank_bytes,
                                         void (*observe)(const char *, uint64_t)) {
    if (!t || !ram || ram_bytes != KI_TITLE_RAM || !clip || clip_bytes != 50 * 512 || !intro ||
        intro_bytes != 0x2ad * 512 || !bank || bank_bytes < KI_MOVIE_DIRECTORY_BYTES) {
        return false;
    }
    uint64_t boot = ki_fresh_boot_sample();
    *t = (KiTitleClock){
        .state = {.now = boot + 1 + 20583, .timer = boot - 341 + 1000000 - 2 * 0xcb735, .tick = 59},
        .freeplay = true,
        .inputs = {{UINT32_MAX, UINT32_MAX}, UINT32_MAX},
        .ram = ram,
        .fonts = ki_selection_ram_fonts(ram, ram_bytes),
        .observe = observe};
    unsigned passes;
    if (!title_first_image(t, clip, clip_bytes, bank, bank_bytes) ||
        !title_idle_passes(t, &passes) || passes != 103 || !title_load(t, 0x3d38b, 0x2ad)) {
        return false;
    }
    KiCastleSelection *s = &t->state;
    s->now += 7717;
    if (!title_video(t)) {
        return false;
    }
    s->now += 129;
    title_report(t, "SAMPLE", s->now);
    s->now += 803;
    unsigned due = castle_start_due(s) - s->now, end;
    unsigned cost = ki_movie_title_work(intro, intro_bytes, bank, bank_bytes, due, &end);
    if (!cost || end <= due || end > cost) {
        return false;
    }
    unsigned service = title_service(t, s->now + end);
    s->now += cost + service + 12;
    title_report(t, "POLL", s->now);
    return s->now + 7 < castle_start_due(s);
}

static inline bool ki_title_free_finish(KiTitleClock *t, unsigned skip, unsigned start) {
    if (!t || !t->freeplay || skip != t->state.now / KI_TITLE_VIDEO + 1 || start <= skip) {
        return false;
    }
    t->inputs = (KiTitleInputs){{UINT32_MAX, UINT32_MAX}, start};
    t->state.now += 7;
    title_report(t, "EXIT", t->state.now);
    /* Sound and shuffle through 2AF7C after the skipped intro. */
    t->state.now += 242926;
    return title_delay(t, 2);
}

static inline bool ki_title_finish(KiCastleSelection *out, KiTitleClock *t, KiTitleInputs inputs) {
    /* The shift registers must finish the first coin before the next
     * pulse. Earlier attract inputs and overlapping pulses are separate paths. */
    if (!out || !t || inputs.coin[0] <= t->state.now / KI_TITLE_VIDEO + 1 ||
        inputs.coin[1] <= inputs.coin[0] || inputs.coin[1] - inputs.coin[0] < 20 ||
        inputs.start <= inputs.coin[1]) {
        return false;
    }
    t->inputs = inputs;
    unsigned passes;
    if (!title_idle_passes(t, &passes) || !title_delay(t, passes)) {
        return false;
    }
    *out = t->state;
    return true;
}

static inline bool ki_selection_title_inputs(KiCastleSelection *out, KiTitleInputs inputs,
                                             const uint8_t *ram, size_t ram_bytes,
                                             const uint8_t *clip, size_t clip_bytes,
                                             const uint8_t *bank, size_t bank_bytes,
                                             void (*observe)(const char *, uint64_t)) {
    KiTitleClock t;
    return out &&
           ki_title_prepare(&t, ram, ram_bytes, clip, clip_bytes, bank, bank_bytes, observe) &&
           ki_title_finish(out, &t, inputs);
}

/* Original fixed-control diagnostic. */
static inline bool ki_selection_title(KiCastleSelection *out, const uint8_t *ram, size_t ram_bytes,
                                      const uint8_t *clip, size_t clip_bytes, const uint8_t *bank,
                                      size_t bank_bytes, void (*observe)(const char *, uint64_t)) {
    return ki_selection_title_inputs(out, (KiTitleInputs){{600, 630}, 700}, ram, ram_bytes, clip,
                                     clip_bytes, bank, bank_bytes, observe);
}
#endif
