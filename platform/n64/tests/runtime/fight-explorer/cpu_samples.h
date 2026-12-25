#include <cop0.h>
#include <timer.h>

typedef struct {
    uint32_t pc[EXPLORE_CPU_CAPACITY];
    uint32_t start_clock;
    volatile unsigned count, lost, gaps;
    bool started, complete;
} ExploreCpuSamples;

static ExploreCpuSamples explore_cpu_samples[EXPLORE_CPU_SLOTS];
static unsigned explore_cpu_first, explore_cpu_next, explore_cpu_end;
static bool explore_cpu_active;

/* Keep both ends of the timer node off cache lines owned by other objects. */
static _Alignas(16) union {
    timer_link_t link;
    uint8_t lines[(sizeof(timer_link_t) + 15) & ~15u];
} explore_cpu_timer;

static void explore_cpu_interrupt(int overflow) {
    const unsigned *range = explore_cpu_ranges[explore_cpu_next];
    const unsigned tick = game.simulation.tick;
    if (frontend.session.phase != KI_SESSION_FIGHT || tick < range[1] || tick > range[2]) {
        return;
    }
    ExploreCpuSamples *samples = &explore_cpu_samples[explore_cpu_next - explore_cpu_first];
    if (overflow >= TIMER_TICKS(EXPLORE_CPU_PERIOD_US)) {
        ++samples->gaps;
    }
    const unsigned count = samples->count;
    if (count < EXPLORE_CPU_CAPACITY) {
        samples->pc[count] = C0_EPC();
        samples->count = count + 1;
    } else {
        ++samples->lost;
    }
}

static void explore_cpu_stop(void) {
    if (explore_cpu_active) {
        stop_timer(&explore_cpu_timer.link);
        explore_cpu_active = false;
    }
}

static void explore_cpu_reset(void) {
    memset(explore_cpu_samples, 0, sizeof explore_cpu_samples);
    const unsigned ranges = sizeof explore_cpu_ranges / sizeof *explore_cpu_ranges;
    explore_cpu_first = 0;
    while (explore_cpu_first < ranges &&
           explore_cpu_ranges[explore_cpu_first][0] < explore_case_index) {
        ++explore_cpu_first;
    }
    explore_cpu_next = explore_cpu_end = explore_cpu_first;
    while (explore_cpu_end < ranges &&
           explore_cpu_ranges[explore_cpu_end][0] == explore_case_index) {
        ++explore_cpu_end;
    }
}

static void explore_cpu_update(void) {
    const unsigned tick = game.simulation.tick;
    while (explore_cpu_next < explore_cpu_end && tick > explore_cpu_ranges[explore_cpu_next][2]) {
        ExploreCpuSamples *samples = &explore_cpu_samples[explore_cpu_next - explore_cpu_first];
        samples->complete =
            explore_cpu_active && tick == explore_cpu_ranges[explore_cpu_next][2] + 1;
        const uint32_t elapsed = TICKS_READ() - samples->start_clock;
        explore_cpu_stop();
        if (samples->complete &&
            elapsed / TIMER_TICKS(EXPLORE_CPU_PERIOD_US) > samples->count + 1) {
            ++samples->gaps;
        }
        ++explore_cpu_next;
    }
    if (frontend.session.phase != KI_SESSION_FIGHT) {
        if (explore_cpu_active) {
            explore_cpu_stop();
            ++explore_cpu_next;
        }
        return;
    }
    if (!explore_cpu_active && explore_cpu_next < explore_cpu_end &&
        tick >= explore_cpu_ranges[explore_cpu_next][1]) {
        ExploreCpuSamples *samples = &explore_cpu_samples[explore_cpu_next - explore_cpu_first];
        samples->started = tick == explore_cpu_ranges[explore_cpu_next][1];
        samples->start_clock = TICKS_READ();
        start_timer(&explore_cpu_timer.link, TIMER_TICKS(EXPLORE_CPU_PERIOD_US), TF_CONTINUOUS,
                    explore_cpu_interrupt);
        explore_cpu_active = true;
    }
}

static void explore_cpu_report(void) {
    explore_cpu_stop();
    for (unsigned i = explore_cpu_first; i < explore_cpu_end; ++i) {
        const unsigned *range = explore_cpu_ranges[i];
        const ExploreCpuSamples *samples = &explore_cpu_samples[i - explore_cpu_first];
        debugf("EXPLORE_CPU_WINDOW case=%u first=%u last=%u count=%u lost=%u gaps=%u complete=%u\n",
               range[0], range[1], range[2], samples->count, samples->lost, samples->gaps,
               samples->started && samples->complete);
        for (unsigned offset = 0; offset < samples->count;) {
            const unsigned start = offset;
            char pcs[16 * 9 + 1];
            unsigned used = 0;
            for (; offset < samples->count && offset - start < 16; ++offset) {
                used += snprintf(pcs + used, sizeof pcs - used, "%s%08" PRIx32,
                                 offset == start ? "" : ",", samples->pc[offset]);
            }
            debugf("EXPLORE_CPU_PCS offset=%u pcs=%s\n", start, pcs);
        }
    }
}
