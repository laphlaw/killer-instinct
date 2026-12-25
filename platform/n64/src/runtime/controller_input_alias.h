#pragma once
#include <stdint.h>

/* N64 presentation input only; arcade input bits/gameplay remain unchanged. */
enum { KI_N64_PAD_LEFT = 1, KI_N64_PAD_RIGHT = 2, KI_N64_PAD_UP = 4, KI_N64_PAD_DOWN = 8 };

typedef struct {
    int8_t x, y;
    uint8_t previous_dirs, previous_attacks;
} KiN64PadLatch;

typedef struct {
    uint8_t dirs, pressed_dirs, attacks, pressed_attacks;
} KiN64PadFrame;

static inline int8_t ki_n64_pad_axis(int8_t old, int value) {
    if (value >= 32) {
        return 1;
    }
    if (value <= -32) {
        return -1;
    }
    if (old > 0 && value > 20) {
        return 1;
    }
    if (old < 0 && value < -20) {
        return -1;
    }
    return 0;
}

static inline KiN64PadFrame ki_n64_pad_sample(KiN64PadLatch *s, unsigned digital, unsigned attacks,
                                              int x, int y, unsigned diagnostic) {
    s->x = ki_n64_pad_axis(s->x, x);
    s->y = ki_n64_pad_axis(s->y, y);
    unsigned dirs = digital & 15;
    /* A physical D-pad pair owns its axis; the stick can supply the other axis. */
    if (!(dirs & 3)) {
        dirs |= s->x < 0 ? KI_N64_PAD_LEFT : s->x > 0 ? KI_N64_PAD_RIGHT : 0;
    }
    if (!(dirs & 12)) {
        dirs |= s->y < 0 ? KI_N64_PAD_DOWN : s->y > 0 ? KI_N64_PAD_UP : 0;
    }
    if (diagnostic) {
        dirs = 0;
        attacks = 0;
    }
    attacks &= 63;
    KiN64PadFrame out = {(uint8_t)dirs, (uint8_t)(dirs & ~s->previous_dirs), (uint8_t)attacks,
                         (uint8_t)(attacks & ~s->previous_attacks)};
    s->previous_dirs = dirs;
    s->previous_attacks = attacks;
    return out;
}
