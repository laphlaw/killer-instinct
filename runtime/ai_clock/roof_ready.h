#pragma once
#include "idle.h"

/* Projected openings. Through 1370 the caller supplies the display
 * cost and interrupt history. A second update retains the old stamp. */
typedef struct {
    uint64_t epoch, frame, gate, extra;
    KiCpuAiTimerWindow timer;
    uint8_t flip;
} KiRoofGate;

/* A Compare during the 90000 iterations at 13B4 returns on a
 * three-cycle boundary. The Count sample has phase one from 1370. */
static inline uint64_t roof_spin_timer(uint64_t gate, uint64_t due) {
    return gate + 1 + 3 * ((due + 30 - (gate + 1) + 2) / 3);
}

static inline bool ki_roof_gate(KiRoofGate *out, uint64_t epoch, uint64_t frame, uint64_t gate,
                                uint8_t flip, KiCpuAiTimerWindow timer) {
    const unsigned period = 2 * 0xcb735u, video = 1695456;
    if (!out || frame < epoch || gate < frame || gate > UINT64_MAX - 5 * video ||
        gate - frame >= 2 * video || flip > 1 || timer.tick >= 60 || timer.earliest < epoch ||
        timer.earliest > timer.latest || timer.latest > gate ||
        timer.earliest + period <= gate + 320) {
        return false;
    }
    uint64_t extra = 0;
    if (ki_cpu_ai_extra_pass((uint32_t)((gate - epoch) >> 1), (uint32_t)((frame - epoch) >> 1))) {
        extra = gate + 270014;
        if (timer.earliest + period <= extra + 320) {
            if (timer.latest + period + 320 >= extra) {
                return false;
            }
            timer.earliest = roof_spin_timer(gate, timer.earliest + period);
            timer.latest = roof_spin_timer(gate, timer.latest + period);
            timer.tick = (timer.tick + 1) % 60;
            extra += 291 + 11 * (timer.tick == 59);
        }
    }
    *out = (KiRoofGate){epoch, frame, gate, extra, timer, flip};
    return true;
}

/* 1408..07E8. A second update consumes a second video interval.
 * If the target edge has already passed the first Cause poll succeeds. */
static inline bool ki_roof_wait(KiArcadeAiFrame *next, uint64_t *poll_at, const KiRoofGate *g,
                                unsigned extra_cycles) {
    const unsigned video = 1695456, period = 2 * 0xcb735u;
    if (!g || !next || !poll_at || !!g->extra != !!extra_cycles || extra_cycles >= video) {
        return false;
    }
    uint64_t poll = g->extra ? g->extra + extra_cycles : g->gate + 15;
    uint64_t edge = g->frame - g->frame % video + (g->extra ? 2 : 1) * video;
    KiCpuAiTimerWindow timer = g->timer;
    uint64_t lo = timer.earliest + period, hi = timer.latest + period;
    if (lo <= poll + 320 || (lo <= edge + 320 && hi + 320 >= edge)) {
        return false;
    }
    uint64_t base = poll - 2;
    if (hi < edge) {
        if (lo + period <= edge + 320) {
            return false;
        }
        uint64_t phase = poll + 3;
        timer.earliest = phase + 6 * ((lo + 30 - phase + 5) / 6);
        timer.latest = phase + 6 * ((hi + 30 - phase + 5) / 6);
        timer.tick = (timer.tick + 1) % 60;
        base += 291 + 11 * (timer.tick == 59);
    }
    uint64_t ready = base + 6 * ((base < edge ? (edge - base) / 6 : 0) + 1);
    *poll_at = poll;
    next->epoch = g->epoch;
    next->frame = ready + 10;
    next->flip = g->flip ^ 1;
    next->timer = timer;
    return true;
}
