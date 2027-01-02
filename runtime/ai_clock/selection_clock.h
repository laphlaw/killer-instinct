#pragma once
#include "castle_ready.h"
#include "selection_carousel.h"
#include "selection_fighters.h"
#include "selection_status.h"
#include "selection_transition.h"

typedef struct {
    KiBackdropClock backdrop;
    KiSelectionFighters actors;
    unsigned pass, confirm;
    KiSelectionPages pages;
} KiSelectionClock;

static inline bool ki_selection_work(KiCastleSelection *s, unsigned cost, unsigned end) {
    uint64_t due = castle_start_due(s);
    if (!cost || due < s->now || (due < s->now + cost) != (end != 0) ||
        (end && (end > cost || s->now + end <= due))) {
        return false;
    }
    if (end) {
        s->now += castle_start_service(s, s->now + end + 29);
    }
    s->now += cost;
    return true;
}

typedef struct {
    KiSelectionFonts fonts;
    const uint8_t *ram;
    size_t bytes;
    const int8_t (*pieces)[14];
    const KiTitleShape *retry;
} KiSelectionSource;

/* Begin at the VIDEO edge in 2B180. Leave the machine at the 2B178
 * wait before either the next selection pass or the portrait loads. */
static inline bool ki_selection_source_pass(KiSelectionClock *clock, KiCastleSelection *s,
                                            const KiSelectionSource *source, const uint8_t *ui,
                                            size_t size) {
    unsigned pass = ++clock->pass;
    unsigned age = pass > clock->confirm ? pass - clock->confirm : 0;
    unsigned end, cost;
    if (pass > 1500 || clock->confirm <= 100 || clock->confirm > 1500) {
        return false;
    }
    /* 2B180 flips the buffer and advances the 51-pass counter. */
    s->now += 93 + 8 * clock->pages.freeplay + ((pass - 1 + clock->pages.flip) % 51 == 50);
    s->now += age ? 178 + 2 * (age == 1) : 146 + 3 * (pass <= 30);
    cost = ki_backdrop_step(&clock->backdrop, pass + clock->pages.parity,
                            castle_start_due(s) - s->now, &end);
    if (!ki_selection_work(s, cost, end)) {
        return false;
    }
    cost = ki_selection_ladder(age, castle_start_due(s) - s->now, &end);
    if (!ki_selection_work(s, cost, end)) {
        return false;
    }
    cost = ki_selection_bank_fighters(&clock->actors, clock->pages.freeplay, source->fonts, ui,
                                      size, pass, age, castle_start_due(s) - s->now, &end);
    if (!ki_selection_work(s, cost, end)) {
        return false;
    }
    s->now += 9 + ((pass + clock->pages.prompt) % 79 == 0);
    cost = ki_selection_carousel(pass, pass >= clock->confirm ? age + 1 : 0,
                                 castle_start_due(s) - s->now, &end);
    if (!ki_selection_work(s, cost, end)) {
        return false;
    }
    cost = ki_selection_bank_status(source->fonts, pass, clock->confirm,
                                    castle_start_due(s) - s->now, &end);
    if (!ki_selection_work(s, cost, end)) {
        return false;
    }
    if (pass <= (source->retry ? 55u : 100u)) {
        s->now += 22;
        unsigned mode = source->retry ? KI_TRANSITION_RETRY : KI_TRANSITION_SELECT;
        cost = ki_selection_transition_work(source->ram, source->bytes, source->pieces,
                                             source->retry, mode, pass - 1,
                                             castle_start_due(s) - s->now, &end);
        if (!ki_selection_work(s, cost, end)) {
            return false;
        }
    } else {
        s->now += 20;
    }
    cost = ki_selection_tail(pass, clock->confirm, castle_start_due(s) - s->now, &end);
    return ki_selection_work(s, cost, end);
}

static inline bool ki_selection_pass(KiSelectionClock *clock, KiCastleSelection *s,
                                     const uint8_t *ram, size_t bytes, const uint8_t *ui,
                                     size_t size) {
    KiSelectionSource source = {
        .fonts = ki_selection_ram_fonts(ram, bytes), .ram = ram, .bytes = bytes};
    return ki_selection_source_pass(clock, s, &source, ui, size);
}

static inline bool ki_selection_wait(KiCastleSelection *s) {
    const unsigned period = 1695456;
    uint64_t edge = s->now + period - s->now % period;
    uint64_t due = castle_start_due(s);
    if (due < s->now) {
        return false;
    }
    if (due < edge) {
        uint64_t end = due + 6 - (due - s->now) % 6;
        s->now += castle_start_service(s, end + 29);
        if (end + 302 >= edge) {
            return false;
        }
    }
    s->now = edge + 6 - (edge - s->now) % 6;
    return castle_start_due(s) > s->now;
}

/* Direct stationary selection from the first video after Start. Input
 * callbacks and the incoming machine state are independent of the trace. */
static inline bool ki_selection_source_until_load(KiCastleSelection *s, unsigned start,
                                                  unsigned confirm, const KiSelectionSource *source,
                                                  KiSelectionPages pages, const uint8_t *ui,
                                                  size_t size, unsigned *passes,
                                                  void (*observe)(const char *, uint64_t)) {
    if (!s || !passes || !start || confirm <= start || confirm - start >= 1500 ||
        s->timer >= s->now || s->now > UINT64_MAX - UINT64_C(5000000000)) {
        return false;
    }
    KiSelectionClock c = {.confirm = confirm - start + 1, .pages = pages};
    c.actors.retry = source->retry != NULL;
    c.actors.prompt = pages.prompt;
    if (pages.prior_backdrop > 1500 || c.actors.retry != (pages.prior_backdrop != 0) ||
        !ki_cold_backdrop(&c.backdrop, ui, size, pages.prior_backdrop, pages.freeplay)) {
        return false;
    }
    KiCastleSelection next = *s;
    do {
        uint64_t previous = next.timer;
        if (c.pass && !ki_selection_wait(&next)) {
            return false;
        }
        if (observe) {
            if (previous != next.timer) {
                observe("TIMER", next.timer);
            }
            observe("VIDEO", next.now);
        }
        previous = next.timer;
        if (!ki_selection_source_pass(&c, &next, source, ui, size)) {
            return false;
        }
        if (observe) {
            if (previous != next.timer) {
                observe("TIMER", next.timer);
            }
            observe("TAIL", next.now);
        }
    } while (c.actors.hold < 31);
    *passes = c.pass;
    *s = next;
    return true;
}

static inline bool ki_selection_until_load(KiCastleSelection *s, unsigned start, unsigned confirm,
                                           const uint8_t *ram, size_t bytes, const uint8_t *ui,
                                           size_t size, unsigned *passes,
                                           void (*observe)(const char *, uint64_t)) {
    KiSelectionSource source = {
        .fonts = ki_selection_ram_fonts(ram, bytes), .ram = ram, .bytes = bytes};
    return ki_selection_source_until_load(
        s, start, confirm, &source, (KiSelectionPages){.flip = 10}, ui, size, passes, observe);
}

/* Borrow the KISU font and sprite bank. Only the eight pieces need
 * geometry outside this bank. No selection RAM image is required. */
static inline bool ki_selection_load_pages(KiSelectionPages pages, KiCastleSelection *s,
                                           unsigned start, unsigned confirm, const uint8_t *ui,
                                           size_t size, unsigned *passes,
                                           void (*observe)(const char *, uint64_t)) {
    if (!ui || size < 18720 + 0xec) {
        return false;
    }
    KiSelectionSource source = {.fonts = {ui + 18720, size - 18720}, .pieces = ki_selection_pieces};
    return ki_selection_source_until_load(s, start, confirm, &source, pages, ui, size, passes,
                                          observe);
}

/* Detached selection controls use the original Start-700 screen state. */
static inline bool ki_selection_until_load_ui(KiCastleSelection *s, unsigned start,
                                              unsigned confirm, const uint8_t *ui, size_t size,
                                              unsigned *passes,
                                              void (*observe)(const char *, uint64_t)) {
    return ki_selection_load_pages((KiSelectionPages){.flip = 10}, s, start, confirm, ui, size,
                                   passes, observe);
}
