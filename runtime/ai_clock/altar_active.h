#pragma once
#include "castle.h"
#include "altar_sprites.h"

/* Boundaries before charging any interrupt in the update. */
typedef struct {
    uint64_t scene, render, end;
} KiAltarDisplay;

static inline uint64_t altar_poll(uint64_t gate, uint64_t due) {
    uint64_t phase = gate + 18;
    return phase + 6 * ((due + 30 - phase + 5) / 6);
}

/* Between the opening voice and the end of the tested Altar bouts,
 * refine both endpoints inside the decoder and unclipped sprites.
 * The other latency caps are empirical for these two routes. Every
 * work interval must contain the actual service, even on a frame
 * with another service during the wait. */
static inline bool altar_refine(KiCpuAiTimerWindow *timer, KiCpuAiTimerWindow *work,
                                const KiGame *g, const KiCastleBanks *banks,
                                const KiArcadeAiFrame *phase, uint64_t gate,
                                KiAltarDisplay display) {
    const unsigned period = 2 * 0xcb735u;
    uint64_t lo = phase->timer.earliest + period, hi = phase->timer.latest + period;
    *work = (KiCpuAiTimerWindow){0};
    if (hi + 320 >= gate) {
        return true;
    }
    unsigned divisor = ki_planar_motion[KI1_STAGE_ALTAR]->divisor;
    if (!divisor || g->simulation.camera_x_q8 < 0 || display.scene > display.render ||
        display.render > display.end || display.end > gate) {
        return false;
    }
    unsigned view = (unsigned)g->simulation.camera_x_q8 / divisor;
    if (view > 792) {
        view = 792;
        ++display.scene; /* Account for the extra move at 30B10. */
    }
    unsigned lower = 0, upper = 0;
    if (lo >= display.scene && hi < display.render) {
        lower = altar_decode_delay(view, lo - display.scene, banks->motion);
        upper = altar_decode_delay(view, hi - display.scene, banks->motion);
    } else if (lo >= display.render && hi < display.end) {
        lower = altar_body_delay(g, banks, display.end, lo);
        upper = altar_body_delay(g, banks, display.end, hi);
    } else if (lo > display.end + 261 && hi < display.end + 22000 && g->combat.round_ticks >= 18 &&
               g->combat.round_ticks <= 85) {
        const KiComboGlyph *label = &ki_combo_ready[0];
        if (!banks->combo.data || label->offset + label->bytes > banks->combo.size) {
            return false;
        }
        upper = altar_sprite_delay(banks->combo.data + label->offset, label->bytes, false,
                                   hi - display.end - 261);
    }
    if (!upper) {
        upper = (hi >= display.render && lo < display.end) ? 37 : 36;
    }
    lo += lower ? lower : 30;
    hi += upper;
    if (hi < lo || hi >= gate) {
        return false;
    }
    unsigned tick = (phase->timer.tick + 1) % 60;
    *work = (KiCpuAiTimerWindow){lo, hi, tick};
    if (timer->tick == (tick + 1) % 60) {
        if (lo + period <= gate + 320) {
            return false;
        }
        lo = altar_poll(gate, lo + period);
        hi = altar_poll(gate, hi + period);
    } else if (timer->tick != tick) {
        return false;
    }
    if (lo < timer->earliest || hi > timer->latest) {
        return false;
    }
    timer->earliest = lo;
    timer->latest = hi;
    return true;
}

/* Compare can become due during the first draw-free CPU call after
 * the edge. Entry and all command inputs must precede the deadline.
 * Advance the return and the gate together and check the next wait. */
static inline bool altar_cpu_service(KiArcadeAiTrial *trial, KiCpuAiTimerWindow *work,
                                     const KiArcadeAiFrame *phase, uint64_t lo, uint64_t hi) {
    if (lo <= trial->engine.entry_cycles || hi + 50 >= trial->engine.return_cycles ||
        trial->engine.draws || trial->samples.count) {
        return false;
    }
    unsigned tick = (phase->timer.tick + 1) % 60;
    *work = (KiCpuAiTimerWindow){lo + 30, hi + 40, tick};
    KiCpuAiFrame x, y;
    unsigned cost = 291 + 11 * (tick == 59);
    uint64_t gate = trial->gate + cost;
    uint32_t stamp = (phase->frame - phase->epoch) >> 1;
    if (!ki_cpu_ai_frame_predict(&x, phase->epoch, gate, stamp, phase->flip, work->earliest,
                                 tick) ||
        !ki_cpu_ai_frame_predict(&y, phase->epoch, gate, stamp, phase->flip, work->latest, tick) ||
        x.frame_cycles != y.frame_cycles || x.timer_in_wait != y.timer_in_wait ||
        x.timer_sample > y.timer_sample) {
        return false;
    }
    trial->engine.return_cycles += cost;
    trial->next = (KiCpuAiFrameAdvance){
        gate, gate, x.frame_cycles, {x.timer_sample, y.timer_sample, x.timer_tick}, x.flip};
    return true;
}

/* After a service in the background, a second deadline can fall on
 * either side of the video edge. A pending Cause read after ERET
 * sees the edge immediately. Reject any disagreement about the poll. */
static inline bool altar_edge(KiArcadeAiTrial *trial, KiCpuAiTimerWindow *work,
                              const KiCastleBanks *banks, const KiArcadeAiFrame *phase,
                              KiAltarDisplay display) {
    const unsigned period = 2 * 0xcb735u, video = 1695456;
    uint64_t edge = phase->frame + video - phase->frame % video;
    uint64_t lo = phase->timer.earliest + period, hi = phase->timer.latest + period;
    if (trial->gate + 640 >= edge) {
        return false;
    }
    if (lo < display.scene) {
        return altar_cpu_service(trial, work, phase, lo, hi);
    }
    if (hi + 320 >= display.render) {
        return false;
    }
    unsigned tick = (phase->timer.tick + 1) % 60;
    KiCpuAiTimerWindow prior = {lo + 30, hi + 64, tick};
    uint64_t gate = trial->gate + 291 + 11 * (tick == 59);
    if (!altar_refine(&prior, work, &trial->game, banks, phase, gate, display)) {
        return false;
    }
    lo = prior.earliest + period;
    hi = prior.latest + period;
    uint64_t frame;
    if (lo > edge + 50 && hi < edge + 360) {
        uint64_t base = gate + 13;
        frame = base + 6 * ((edge - base) / 6 + 1) + 10;
    } else if (hi + 50 < edge && lo + 260 > edge) {
        uint64_t first = altar_poll(gate, lo);
        if (first != altar_poll(gate, hi)) {
            return false;
        }
        tick = (tick + 1) % 60;
        prior = (KiCpuAiTimerWindow){first, first, tick};
        frame = first + 262 + 11 * (tick == 59) + 10;
    } else {
        return false;
    }
    trial->next = (KiCpuAiFrameAdvance){gate, gate, frame, prior, phase->flip ^ 1};
    return true;
}

/* Stage the Altar update in caller-owned scratch. No publication on
 * failure. The existing single-pass frame codec retains both bounds. */
static inline bool ki_altar_trial(KiArcadeAiTrial *trial, KiCpuAiTimerWindow *work,
                                  KiCastleProvider *provider, const KiArcadeAi *ai, const KiGame *g,
                                  const KiCastleBanks *banks, const KiTickInput *input,
                                  const KiArcadeAiFrame *phase) {
    KiArcadeAiModel model;
    unsigned offset;
    if (!g || !input || input->tick != g->simulation.tick || !phase || !work || !banks ||
        banks->effects.size < KI_FX_BYTES || !banks->motion || banks->motion_count != 99 ||
        banks->motion_stage != KI1_STAGE_ALTAR || g->simulation.stage != KI1_STAGE_ALTAR ||
        !ki_castle_clock_model(provider, banks, g, &model, &offset) ||
        !ki_arcade_ai_fit_update(ai, g, banks->effects.data, input, phase, phase->frame + offset,
                                 (KiProjectedOpening){0}, &model, trial)) {
        return false;
    }
    uint32_t duration;
    KiArcadeAiProjection projection = phase->projection;
    if (!model.finish(model.context, g, &trial->game, &projection, &duration) ||
        duration >= 1695456u) {
        return false;
    }
    uint64_t ret = trial->engine.return_cycles;
    trial->gate = ret + duration;
    uint64_t render = ret + provider->render;
    const KiClockWork *w = &provider->clock.work;
    KiAltarDisplay display = {render - w->background + 2, render, render + w->display};
    unsigned n = trial->samples.count;
    uint64_t last = ret + (n ? trial->samples.offsets[n - 1] : 0);
    if (last > display.scene || display.end > trial->gate) {
        return false;
    }
    if (!ki_cpu_ai_frame_advance(&trial->next, phase->epoch, phase->frame, last, trial->gate,
                                 phase->flip, phase->timer, model.max_delay)) {
        return altar_edge(trial, work, banks, phase, display);
    }
    return altar_refine(&trial->next.timer, work, &trial->game, banks, phase,
                        trial->next.gate_after, display);
}
