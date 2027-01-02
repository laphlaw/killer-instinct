#pragma once
#include "runtime/selection.h"
#include "boot.h"

/* Index complete groups of runs during validation. All 320x240 images
 * fit even when every pixel has a separate color record. The index
 * borrows the immutable image for one title or selection replay. */
enum { KI_BACKDROP_STRIDE = 1024 };
typedef struct {
    const uint8_t *runs;
    unsigned count;
    unsigned pixels[320 * 240 / KI_BACKDROP_STRIDE];
} KiBackdropRuns;

static inline bool ki_backdrop_index(KiBackdropRuns *index, const uint8_t *data, size_t bytes) {
    if (bytes < 4 || castle_word(data) != (240u << 16 | 320)) {
        return false;
    }
    unsigned pixels = 0, runs = 0;
    size_t pos = 4;
    while (pixels < 320 * 240) {
        if (bytes - pos < 3) {
            return false;
        }
        pixels += 1 + data[pos];
        pos += 3;
        ++runs;
        if (runs % KI_BACKDROP_STRIDE == 0) {
            index->pixels[runs / KI_BACKDROP_STRIDE - 1] = pixels;
        }
    }
    if (pixels != 320 * 240 || bytes - pos > 3) {
        return false;
    }
    index->runs = data + 4;
    index->count = runs;
    return true;
}

typedef struct {
    KiBackdropRuns image[5];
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
        if (end > bytes || pos >= end || !ki_backdrop_index(&clock->image[i], ui + pos, end - pos)) {
            return false;
        }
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
static inline unsigned ki_backdrop_boundary(const KiBackdropRuns *image, unsigned due, unsigned start) {
    if (due < start) {
        return 0;
    }
    /* The last pixel omits the repeat branch, leaving seven cycles
     * per run beyond the five per pixel and five per completed row.
     * A deadline exactly at a block end belongs to the next group. */
    unsigned lo = 0, hi = image->count / KI_BACKDROP_STRIDE;
    while (lo < hi) {
        unsigned mid = (lo + hi + 1) / 2;
        unsigned pixels = image->pixels[mid - 1];
        unsigned end = start + 7 * KI_BACKDROP_STRIDE * mid + 5 * (pixels + pixels / 320);
        if (end <= due) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    unsigned pixels = lo ? image->pixels[lo - 1] : 0;
    unsigned at = start + 7 * KI_BACKDROP_STRIDE * lo + 5 * (pixels + pixels / 320);
    const uint8_t *run = image->runs + 3 * KI_BACKDROP_STRIDE * lo;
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
    const KiBackdropRuns *image = &clock->image[b->frame];
    unsigned total = setup + 5 * 320 * 240 + 7 * image->count + 5 * 240 + 6;
    *boundary = due < total ? ki_backdrop_boundary(image, due, setup) : 0;
    return total;
}
