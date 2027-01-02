#pragma once

#include "fighter_bank.h"
#include <stddef.h>

/* The mounted body and glow banks are immutable. Reset the window when
 * either changes. Each returned span is borrowed until the next request. */
enum { KI_N64_CLOCK_WINDOW_BYTES = 12 * 1024, KI_N64_CLOCK_SPANS = 16 };

typedef struct {
    const KiN64FighterBank *bank;
    uint32_t offset;
    uint16_t start, bytes;
} KiN64ClockSpan;

typedef struct {
    uint8_t *data;
    KiN64ClockSpan spans[KI_N64_CLOCK_SPANS];
    unsigned cursor, next;
} KiN64ClockWindow;

/* Between frame reads, the end of the window may be lent to an actor
 * observation. The lease ends at the next span request. */
static inline void *ki_n64_clock_temporary(KiN64ClockWindow *window, size_t bytes) {
    if (!window->data || !bytes || bytes > KI_N64_CLOCK_WINDOW_BYTES) {
        return NULL;
    }
    unsigned start = (KI_N64_CLOCK_WINDOW_BYTES - bytes) & ~15u;
    for (unsigned i = 0; i < KI_N64_CLOCK_SPANS; ++i) {
        KiN64ClockSpan *s = &window->spans[i];
        if ((unsigned)s->start + s->bytes > start) {
            s->bank = NULL;
        }
    }
    return window->data + start;
}

static inline const uint8_t *ki_n64_clock_span(KiN64ClockWindow *window,
                                               const KiN64FighterBank *bank, size_t offset,
                                               size_t bytes) {
    if (!window->data || !bank || !bytes || bytes > KI_N64_CLOCK_WINDOW_BYTES ||
        offset > bank->raw_bytes || bytes > bank->raw_bytes - offset) {
        return NULL;
    }
    unsigned start = window->cursor;
    if (start + bytes > KI_N64_CLOCK_WINDOW_BYTES) {
        start = 0;
    }
    for (unsigned i = 0; i < KI_N64_CLOCK_SPANS; ++i) {
        KiN64ClockSpan *s = &window->spans[i];
        if (s->bank == bank && s->offset == offset && s->bytes == bytes) {
            return window->data + s->start;
        }
    }
    /* Invalidate before calling the reader. Even a failed read may have
     * replaced part of a previous directory or frame. */
    for (unsigned i = 0; i < KI_N64_CLOCK_SPANS; ++i) {
        KiN64ClockSpan *s = &window->spans[i];
        if (s->start < start + bytes && s->start + s->bytes > start) {
            s->bank = NULL;
        }
    }
    if (!ki_n64_fighter_bank_read(bank, offset, window->data + start, bytes)) {
        return NULL;
    }
    window->spans[window->next] = (KiN64ClockSpan){bank, offset, start, bytes};
    window->next = (window->next + 1) % KI_N64_CLOCK_SPANS;
    window->cursor = (start + bytes + 15) & ~15u;
    return window->data + start;
}
