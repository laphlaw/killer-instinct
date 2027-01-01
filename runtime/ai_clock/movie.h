#pragma once

/* Optional decoder timing. Memory operations, taken branches with
 * their delay slots and branch targets end instruction groups. A
 * deadline exactly at the end belongs to the following group. */
typedef struct {
    size_t start;
    unsigned elapsed, pending;
    unsigned due, end;
} MovieClock;

static inline void add_work(MovieClock *w, unsigned n) {
    w->pending += n;
}

static inline void commit_work(MovieClock *w, unsigned n) {
    unsigned start = w->elapsed;
    w->elapsed += n + w->pending;
    if (!w->end && w->due >= start && w->due < w->elapsed) {
        w->end = w->elapsed;
    }
    w->pending = 0;
}

static void loads(MovieClock *w, unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        commit_work(w, 1);
    }
}

/* The source consumes one bit and reloads seven bytes at a time. */
static void refill(MovieClock *w, size_t bit) {
    if ((bit - w->start) % 56 == 0) {
        add_work(w, 3);
        loads(w, 2);
        commit_work(w, 3);
    } else {
        commit_work(w, 3);
    }
}

/* 3228C selects a short or extended jump, or returns a leaf. */
static void node(MovieClock *w, size_t bit, unsigned jump, int zero) {
    commit_work(w, 1);
    if (!jump) {
        commit_work(w, 5);
        commit_work(w, 2);
        return;
    }
    if (jump & 128) {
        commit_work(w, 7);
        commit_work(w, 2);
    } else {
        commit_work(w, 3);
    }
    refill(w, bit);
    commit_work(w, 2 + zero);
}

/* 32330 visits the eight columns then the eight intermediate rows.
 * A zero coefficient skips its products. Both paths join at a target. */
static void transform_work(MovieClock *w, int16_t c[8][8], int16_t tmp[8][8]) {
    static const unsigned extra[] = {0, 0, 13, 13, 10, 11, 11, 11};
    add_work(w, 1);
    for (unsigned i = 0; i < 16; i++) {
        loads(w, 7);
        commit_work(w, 2);
        add_work(w, 17);
        for (unsigned k = 2; k < 8; k++) {
            int v = i < 8 ? c[k][i] : tmp[i - 8][k];
            if (v) {
                commit_work(w, 2 + extra[k]);
            } else {
                commit_work(w, 2);
            }
        }
        commit_work(w, 9);
        loads(w, 8);
    }
    commit_work(w, 1);
    commit_work(w, 3);
}

static void start_tile(MovieClock *w, size_t bit, unsigned present) {
    commit_work(w, 2);
    commit_work(w, 2);
    add_work(w, 3);
    refill(w, bit);
    if (present) {
        commit_work(w, 2);
    } else {
        add_work(w, 3);
        for (unsigned i = 0; i < 16; i++) {
            loads(w, 4);
            if (i == 15) {
                add_work(w, 3);
            } else {
                commit_work(w, 3);
            }
        }
        commit_work(w, 1);
        commit_work(w, 3);
    }
}

/* 317A8 and 31A8C process four pixels together in two adjacent rows.
 * Clamping changes the interval to the next branch target. */
static void paint_work(MovieClock *w, int16_t samples[6][8][8]) {
    commit_work(w, 6);
    for (unsigned y = 0; y < 16; y += 2) {
        commit_work(w, 1);
        for (unsigned x = 0; x < 16; x += 2) {
            loads(w, 6);
            add_work(w, 16);
            int u = samples[4][y / 2][x / 2], v = samples[5][y / 2][x / 2];
            for (unsigned k = 0; k < 4; k++) {
                int l = samples[(y / 8) * 2 + x / 8][y % 8 + k / 2][x % 8 + k % 2];
                add_work(w, 1);
                if ((unsigned)(l + 2 * v) > 255) {
                    commit_work(w, 4);
                } else {
                    commit_work(w, 2);
                }
                if ((unsigned)(l - v - u) > 255) {
                    commit_work(w, 4);
                } else {
                    commit_work(w, 2);
                }
                if ((unsigned)(l + 4 * u) > 255) {
                    commit_work(w, 3);
                } else {
                    commit_work(w, 2);
                }
            }
            commit_work(w, 29);
            loads(w, 3);
            if (x == 14) {
                add_work(w, 4);
            } else {
                commit_work(w, 4);
            }
        }
        if (y == 14) {
            add_work(w, 4);
        } else {
            commit_work(w, 4);
        }
    }
    commit_work(w, 2);
    commit_work(w, 3);
}

static void clear_block(MovieClock *work) {
    commit_work(work, 2);
    add_work(work, 3);
    loads(work, 16);
    commit_work(work, 2);
}

static void dc_work(MovieClock *work) {
    loads(work, 2);
    commit_work(work, 2);
    commit_work(work, 6);
    commit_work(work, 2);
}

static void ac_work(MovieClock *work) {
    commit_work(work, 5);
    commit_work(work, 6);
    commit_work(work, 5);
    commit_work(work, 2);
}

static void finish_tile(MovieClock *work, unsigned present, int16_t samples[6][8][8], unsigned bx,
                        unsigned by, unsigned cols, unsigned rows) {
    if (present) {
        paint_work(work, samples);
    }
    if (bx + 1 < cols) {
        commit_work(work, 3);
    } else if (by + 1 < rows) {
        commit_work(work, 10);
        add_work(work, 1);
    } else {
        add_work(work, 10);
    }
}
