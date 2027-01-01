/* Timing of the normal single-pass frame boundary in the v1.5d reference.
 * The caller must independently account for work through 01370, supply the
 * Count epoch, and track the most recent timer service. No host clock. */
#ifndef KI_CPU_AI_FRAME_H
#define KI_CPU_AI_FRAME_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t ready_cycles, frame_cycles; /* 0142C and the next 007E8 sample */
    uint64_t timer_sample;               /* latest 26754 sample, with its sub-Count phase */
    uint32_t polls, stamp;
    uint8_t flip, timer_tick;
    bool timer_in_wait;
    bool timer_rollover; /* Update the two elapsed-second words once. */
} KiCpuAiFrame;

static inline bool ki_cpu_ai_extra_pass(uint32_t count, uint32_t stamp) {
    uint32_t elapsed = count - stamp; /* 01388 SUBU then signed 013A0 SLT */
    return elapsed >= 0xcf000u && elapsed < 0x80000000u;
}

/* Only the ordinary wait with no result countdown and at most one
 * ordinary timer service. The reference video edge is aligned to cycle
 * zero. Do not extrapolate the poll phase across a late gate, overlapping
 * interrupts or other timer handler branches. timer_tick is sampled
 * before 26778 increments it at the previous timer service. */
static inline bool ki_cpu_ai_frame_predict(KiCpuAiFrame *out, uint64_t epoch, uint64_t gate,
                                           uint32_t stamp, uint8_t flip, uint64_t timer_sample,
                                           uint8_t timer_tick) {
    const unsigned video = 1695456;
    if (!out || timer_sample < epoch || timer_sample > gate || timer_tick >= 60 ||
        gate > UINT64_MAX - 2 * video ||
        ki_cpu_ai_extra_pass((uint32_t)((gate - epoch) >> 1), stamp)) {
        return false;
    }
    /* 26754..26768 schedules Compare from the sampled Count. */
    uint64_t compare = timer_sample + 2 * 0xcb735u;
    uint64_t edge = gate + video - gate % video;
    /* Leave the interrupt entry/exit neighborhoods unqualified. */
    if (compare <= gate + 320 || edge <= gate + 320 ||
        (compare <= edge + 320 && compare + 320 >= edge)) {
        return false;
    }
    bool interrupt = compare < edge;
    if (interrupt && compare + 2 * 0xcb735u <= edge + 320) {
        return false;
    }
    if (interrupt) {
        /* Compare is scheduled relative to the sample, not the rounded
         * Count. Service resumes on a six-cycle poll boundary. The next
         * 26754 sample is 30..35 cycles after the deadline, always at
         * phase three relative to 1408 in this reference. */
        uint64_t phase = gate + 15 + 3;
        timer_sample = phase + ((compare + 30 - phase + 5) / 6) * 6;
        timer_tick = (uint8_t)((timer_tick + 1u) % 60u);
    }
    /* Gate to 1408 costs 15. Each Cause poll costs six cycles, including
     * the final delay slot. 142C lands 1..6 cycles beyond the video edge.
     * The normal timer handler consumes 291 cycles during the wait. */
    /* When the sampled byte is 59, 26788 clears it and 26798..267BC
     * increments both words. These eleven cycles follow the Count read. */
    bool rollover = interrupt && timer_tick == 59;
    uint64_t base = gate + 15 - 2 + (interrupt ? 291 : 0) + (rollover ? 11 : 0);
    uint32_t polls = (uint32_t)((edge - base) / 6 + 1);
    uint64_t ready = base + polls * 6;
    uint64_t frame = ready + 10;
    *out = (KiCpuAiFrame){.ready_cycles = ready,
                          .frame_cycles = frame,
                          .polls = polls,
                          .stamp = (uint32_t)((frame - epoch) >> 1),
                          .flip = (uint8_t)(flip ^ 1u),
                          .timer_sample = timer_sample,
                          .timer_tick = timer_tick,
                          .timer_in_wait = interrupt,
                          .timer_rollover = rollover};
    return true;
}

/* Keep uncertain timer samples separate from exact frame timestamps.
 * Earliest and latest are cycles at 26754. tick is its pre-increment byte.
 * Only the timer deadline may vary across the interval. */
typedef struct {
    uint64_t earliest, latest;
    uint8_t tick;
} KiCpuAiTimerWindow;

typedef struct {
    uint64_t gate, frame;
    KiCpuAiTimerWindow timer;
    uint8_t flip;
    bool service_in_work, service_in_wait, rollover;
} KiCpuAiFrameWindow;

/* Single pass. work_end is the gate time excluding interrupt overhead.
 * safe_after is the last actor/sample that cannot tolerate an interrupt.
 * Apply the caller's qualified upper bound before rounding either
 * endpoint to a wait poll. A second service can occur in that wait.
 * It cannot model overlaps with a draw or either edge. */
static inline bool ki_cpu_ai_frame_window_bounded(KiCpuAiFrameWindow *out, uint64_t epoch,
                                                  uint64_t frame, uint64_t safe_after,
                                                  uint64_t work_end, uint8_t flip,
                                                  KiCpuAiTimerWindow timer, unsigned max_delay) {
    const unsigned period = 2 * 0xcb735u;
    if (max_delay < 30 || max_delay > 128 || !out || epoch > timer.earliest ||
        timer.earliest > timer.latest || timer.latest > frame || frame > safe_after ||
        safe_after > work_end || timer.tick >= 60 || work_end > UINT64_MAX - 4 * 1695456u ||
        work_end - frame >= 1695456u) {
        return false;
    }

    bool service = timer.earliest + period < work_end;
    bool rollover = false;
    uint64_t gate = work_end;
    if (service) {
        if (timer.earliest + period <= safe_after + 320 ||
            timer.latest + period + 320 >= work_end) {
            return false;
        }
        timer.earliest += period + 30;
        timer.latest += period + max_delay;
        timer.tick = (timer.tick + 1) % 60;
        rollover = timer.tick == 59;
        gate += 291 + 11 * rollover;
    }
    /* Reject a missed video edge, including a gate pushed past the
     * edge by the work service. A new video interval starts at 007E8
     * except for the initial partial interval. */
    if (frame / 1695456u != gate / 1695456u) {
        return false;
    }
    uint32_t stamp = (uint32_t)((frame - epoch) >> 1);
    KiCpuAiFrame lo, hi;
    if (!ki_cpu_ai_frame_predict(&lo, epoch, gate, stamp, flip, timer.earliest, timer.tick) ||
        !ki_cpu_ai_frame_predict(&hi, epoch, gate, stamp, flip, timer.latest, timer.tick) ||
        lo.timer_in_wait != hi.timer_in_wait || lo.frame_cycles != hi.frame_cycles ||
        lo.timer_sample > hi.timer_sample) {
        return false;
    }
    *out = (KiCpuAiFrameWindow){.gate = gate,
                                .frame = lo.frame_cycles,
                                .timer = {lo.timer_sample, hi.timer_sample, lo.timer_tick},
                                .flip = lo.flip,
                                .service_in_work = service,
                                .service_in_wait = lo.timer_in_wait,
                                .rollover = rollover || lo.timer_rollover};
    return true;
}

/* The next frame can be exact even when the Count read at 1370 is
 * ambiguous. Preserve both discrete gate stamps for diagnostics. */
typedef struct {
    uint64_t gate_before, gate_after, frame;
    KiCpuAiTimerWindow timer;
    uint8_t flip;
} KiCpuAiFrameAdvance;

static inline bool ki_cpu_ai_frame_advance(KiCpuAiFrameAdvance *out, uint64_t epoch, uint64_t frame,
                                           uint64_t safe_after, uint64_t work_end, uint8_t flip,
                                           KiCpuAiTimerWindow timer, unsigned max_delay) {
    if (!out) {
        return false;
    }
    KiCpuAiFrameWindow early, late;
    if (ki_cpu_ai_frame_window_bounded(&early, epoch, frame, safe_after, work_end, flip, timer,
                                       max_delay)) {
        *out = (KiCpuAiFrameAdvance){early.gate, early.gate, early.frame, early.timer, early.flip};
        return true;
    }

    /* Require a single isolated service on opposite sides of the gate
     * at the two endpoints. Both put the same 291 or 302 cycles into
     * the six-cycle polling loop's base. Reject any possible extra pass,
     * second service or overlap with the last sample or video edge. */
    if (timer.earliest > timer.latest || timer.latest > frame || frame > work_end ||
        work_end > UINT64_MAX - 4 * 1695456u) {
        return false;
    }
    /* A deadline near 1370 can leave either endpoint inside the
     * single-gate exclusion zone. Prove both orders on a superset:
     * extend to the first admissible deadline on each side. The
     * 320-cycle margins at the last draw and video edge still apply
     * to that entire superset. Do not widen a proof near either edge. */
    const uint64_t period = 2 * 0xcb735u;
    uint64_t first = timer.earliest, last = timer.latest;
    if (work_end >= period + 321 && first + period <= work_end + 320 &&
        last + period + 320 >= work_end) {
        if (first + period + 320 >= work_end) {
            first = work_end - period - 321;
        }
        if (last + period <= work_end + 320) {
            last = work_end - period + 321;
        }
    }
    if (first >= last ||
        !ki_cpu_ai_frame_window_bounded(&early, epoch, frame, safe_after, work_end, flip,
                                        (KiCpuAiTimerWindow){first, first, timer.tick},
                                        max_delay) ||
        !ki_cpu_ai_frame_window_bounded(&late, epoch, frame, safe_after, work_end, flip,
                                        (KiCpuAiTimerWindow){last, last, timer.tick}, max_delay) ||
        !early.service_in_work || early.service_in_wait || late.service_in_work ||
        !late.service_in_wait || early.frame != late.frame || early.timer.tick != late.timer.tick ||
        early.gate != late.gate + 291 + 11 * early.rollover) {
        return false;
    }
    /* A service in work has latency 30..max_delay. In the wait it has
     * latency 30..35. Keep the whole envelope across the transition. */
    uint64_t upper = timer.latest + 2 * 0xcb735u + (max_delay > 35 ? max_delay : 35);
    if (upper + 320 >= frame + 1695456 - frame % 1695456) {
        return false;
    }
    /* Retain the real input interval for the returned Compare samples. */
    early.timer.earliest = timer.earliest + period + 30;
    early.timer.latest = upper;
    *out = (KiCpuAiFrameAdvance){late.gate, early.gate, early.frame, early.timer, early.flip};
    return true;
}

static inline bool ki_cpu_ai_frame_window(KiCpuAiFrameWindow *out, uint64_t epoch, uint64_t frame,
                                          uint64_t safe_after, uint64_t work_end, uint8_t flip,
                                          KiCpuAiTimerWindow timer) {
    return ki_cpu_ai_frame_window_bounded(out, epoch, frame, safe_after, work_end, flip, timer, 128);
}

/* Original bounded API for callers without elapsed-second owners. */
static inline bool ki_cpu_ai_frame_wait(KiCpuAiFrame *out, uint64_t epoch, uint64_t gate,
                                        uint32_t stamp, uint8_t flip, uint64_t timer_sample,
                                        uint8_t timer_tick) {
    KiCpuAiFrame next;
    if (!out ||
        !ki_cpu_ai_frame_predict(&next, epoch, gate, stamp, flip, timer_sample, timer_tick) ||
        next.timer_rollover) {
        return false;
    }
    *out = next;
    return true;
}
#endif
