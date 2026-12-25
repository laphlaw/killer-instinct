#pragma once
#include "platform/n64/src/io/assets.h"
#include "core/stages.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/* KPF3 follows the slow-window samples with dip counts and samples, then the footer. */
enum {
    PERF_SECONDS = 128,
    PERF_EVENTS = 128,
    PERF_PEAKS = 64,
    PERF_DIPS = 128,
    PERF_BUDGET_US = 16955,
    PERF_SLOW_FRAME_US = 20000,
    PERF_DIP_RECOVERY_US = 100000,
    PERF_WINDOW_US = 1000000
};

typedef struct {
    uint32_t magic, bytes, bout, stage, p1, p2, winner, phase, start_tick, end_tick, frames,
        intervals, elapsed_us, late, peak_us, bin_width_us, bins, events, peaks, omitted_events,
        load_us;
} PerfBout;

typedef struct {
    uint32_t intervals, elapsed_us, late, peak_us;
} PerfBin;

typedef struct {
    uint32_t elapsed_us, tick, interval_us;
    uint16_t input[2], action[2], hit, distance, effects, cpu_us, draw_us, sprite_us, hud_us;
    uint8_t flags, projectiles;
} PerfSample;

_Static_assert(sizeof(PerfBout) == 84 && sizeof(PerfBin) == 16 && sizeof(PerfSample) == 36,
               "Performance log wire format");

typedef struct {
    PerfSample events[PERF_EVENTS], peaks[PERF_PEAKS], bin_peaks[PERF_SECONDS];
} PerfDetail;

typedef struct {
    PerfBout bout;
    PerfBin bins[PERF_SECONDS];
    PerfSample *dips;
    PerfDetail *detail;

    struct {
        uint32_t count, omitted;
    } dip_counts;

    PerfSample *active_dip;
    uint64_t last_submit;
    unsigned last_hit, last_action[2], last_event_tick, weakest_peak, dip_recovery_us;
    bool breaker, pending, dip_active;
} PerfCapture;

static PerfCapture *perf_capture;
#define PERF_SD_DIRECTORY KI_N64_SD_ASSETS_ROOT "/diagnostics"
static char perf_path[sizeof PERF_SD_DIRECTORY "/" KI_SESSION_LOG_PREFIX "000.BIN"];
static bool perf_storage_ready;
static unsigned perf_load_us;
/* KPF3 flags keep the existing airborne and breaker bits in the low three bits. */
static unsigned perf_canyon_render_path;

static bool perf_make_directory(const char *path) {
    if (mkdir(path, 0777) == 0) {
        return true;
    }
    if (errno != EEXIST) {
        return false;
    }
    struct stat directory;
    return stat(path, &directory) == 0 && S_ISDIR(directory.st_mode);
}

static bool perf_prepare_storage(void) {
    perf_storage_ready = ki_n64_sd_mount() && perf_make_directory(KI_N64_SD_ASSETS_ROOT) &&
                         perf_make_directory(PERF_SD_DIRECTORY);
    return perf_storage_ready;
}

static void perf_release(void) {
    free(perf_capture->detail);
    free(perf_capture->dips);
    free(perf_capture);
    perf_capture = NULL;
}

static inline bool perf_toggle(bool detailed) {
    if (perf_capture) {
        perf_release();
        return true;
    }
    perf_capture = calloc(1, sizeof *perf_capture);
    if (!perf_capture) {
        return false;
    }
    /* The playthrough needs timing windows and dip samples. Keep the larger
     * action and peak histories for the scripted full-bout diagnostic. */
    perf_capture->dips = malloc(PERF_DIPS * sizeof *perf_capture->dips);
    if (detailed) {
        perf_capture->detail = calloc(1, sizeof *perf_capture->detail);
    }
    if (!perf_capture->dips || (detailed && !perf_capture->detail)) {
        perf_release();
        return false;
    }
    perf_path[0] = 0;
    perf_load_us = 0;
    return true;
}

static void perf_pause(void) {
    if (!perf_capture) {
        return;
    }
    perf_capture->last_submit = 0;
    perf_capture->dip_active = false;
}

static uint16_t perf_u16(unsigned value) {
    return value > UINT16_MAX ? UINT16_MAX : value;
}

static PerfSample *perf_bin(PerfCapture *capture, unsigned us) {
    PerfBout *bout = &capture->bout;
    const unsigned bin = (bout->elapsed_us - us) / bout->bin_width_us;
    if (bin >= PERF_SECONDS) {
        for (unsigned i = 0; i < PERF_SECONDS / 2; ++i) {
            const PerfBin a = capture->bins[2 * i], b = capture->bins[2 * i + 1];
            capture->bins[i] =
                (PerfBin){a.intervals + b.intervals, a.elapsed_us + b.elapsed_us, a.late + b.late,
                          a.peak_us > b.peak_us ? a.peak_us : b.peak_us};
            if (capture->detail) {
                capture->detail->bin_peaks[i] =
                    capture->detail->bin_peaks[2 * i + (b.peak_us > a.peak_us)];
            }
        }
        memset(capture->bins + PERF_SECONDS / 2, 0, sizeof capture->bins / 2);
        bout->bins = (bout->bins + 1) / 2;
        bout->bin_width_us *= 2;
        return perf_bin(capture, us);
    }
    if (bin >= bout->bins) {
        bout->bins = bin + 1;
    }
    PerfBin *slot = &capture->bins[bin];
    ++slot->intervals;
    slot->elapsed_us += us;
    slot->late += us > PERF_BUDGET_US;
    if (us <= slot->peak_us) {
        return NULL;
    }
    slot->peak_us = us;
    return capture->detail && us > PERF_SLOW_FRAME_US ? &capture->detail->bin_peaks[bin] : NULL;
}

static PerfSample *perf_dip(PerfCapture *capture, unsigned us) {
    if (us <= PERF_SLOW_FRAME_US) {
        if (capture->dip_active) {
            capture->dip_recovery_us += us;
            if (capture->dip_recovery_us >= PERF_DIP_RECOVERY_US) {
                capture->dip_active = false;
            }
        }
        return NULL;
    }
    capture->dip_recovery_us = 0;
    if (!capture->dip_active) {
        capture->dip_active = true;
        if (capture->dip_counts.count == PERF_DIPS) {
            ++capture->dip_counts.omitted;
            capture->active_dip = NULL;
            return NULL;
        }
        return capture->active_dip = &capture->dips[capture->dip_counts.count++];
    }
    PerfSample *sample = capture->active_dip;
    return sample && us > sample->interval_us ? sample : NULL;
}

static __attribute__((noinline)) void perf_submit(const KiGame *state, const KiSession *session,
                                                  const unsigned input[2], unsigned cpu_us,
                                                  unsigned draw_us, unsigned sprite_us,
                                                  unsigned hud_us) {
    PerfCapture *capture = perf_capture;
    PerfBout *bout = &capture->bout;
    const uint64_t now = get_ticks();
    const unsigned tick = state->simulation.tick;
    if (!bout->frames) {
        bout->magic = 0x4b504633; /* KPF3 */
        bout->bout = session->bout;
        bout->stage = state->simulation.stage;
        bout->p1 = state->simulation.fighters[0].character;
        bout->p2 = state->simulation.fighters[1].character;
        bout->start_tick = tick;
        bout->load_us = perf_load_us;
        bout->bin_width_us = PERF_WINDOW_US;
    }
    const unsigned us = capture->last_submit ? TIMER_MICROS(now - capture->last_submit) : 0;
    capture->last_submit = now;
    bout->end_tick = tick;
    ++bout->frames;
    PerfSample *window_peak = NULL;
    if (us) {
        ++bout->intervals;
        bout->elapsed_us += us;
        bout->late += us > PERF_BUDGET_US;
        if (us > bout->peak_us) {
            bout->peak_us = us;
        }
        window_peak = perf_bin(capture, us);
    }
    const unsigned a = state->combat.players[0].action, b = state->combat.players[1].action;
    const unsigned hit = state->combat.hit_event.serial;
    const bool breaker = state->combat.breaker_notice;
    const bool changed = hit != capture->last_hit || a != capture->last_action[0] ||
                         b != capture->last_action[1] || (breaker && !capture->breaker);
    capture->last_hit = hit;
    capture->last_action[0] = a;
    capture->last_action[1] = b;
    capture->breaker = breaker;
    PerfDetail *detail = capture->detail;
    const bool event =
        detail && (!bout->events || tick - capture->last_event_tick >= 59 || changed);
    const bool peak =
        detail && us > PERF_BUDGET_US &&
        (bout->peaks < PERF_PEAKS || us > detail->peaks[capture->weakest_peak].interval_us);
    if (event && bout->events == PERF_EVENTS) {
        ++bout->omitted_events;
    }
    PerfSample *dip_peak = perf_dip(capture, us);
    if (!peak && !window_peak && !dip_peak && (!event || bout->events == PERF_EVENTS)) {
        return;
    }

    const KiFighter *fighters = state->simulation.fighters;
    const int distance = (fighters[0].x_q8 >> 8) - (fighters[1].x_q8 >> 8);
    PerfSample sample = {
        .elapsed_us = bout->elapsed_us,
        .tick = tick,
        .interval_us = us,
        .input = {input[0], input[1]},
        .action = {a, b},
        .hit = perf_u16(hit),
        .distance = perf_u16(distance < 0 ? -distance : distance),
        .effects = perf_u16(state->effects.active),
        .cpu_us = perf_u16(cpu_us),
        .draw_us = perf_u16(draw_us),
        .sprite_us = perf_u16(sprite_us),
        .hud_us = perf_u16(hud_us),
        .flags = (fighters[0].airborne ? 1 : 0) | (fighters[1].airborne ? 2 : 0) |
                 (breaker ? 4 : 0) |
                 (state->simulation.stage == KI1_STAGE_CANYON ? perf_canyon_render_path << 3 : 0),
    };
    for (unsigned i = 2; i < 32; ++i) {
        const unsigned type = state->effects.actors[i].type;
        sample.projectiles += type == 18 || type == 22 || type == 30 || type == 31;
    }
    if (event && bout->events < PERF_EVENTS) {
        detail->events[bout->events++] = sample;
        capture->last_event_tick = tick;
    }
    if (window_peak) {
        *window_peak = sample;
    }
    if (dip_peak) {
        *dip_peak = sample;
    }
    if (peak) {
        if (bout->peaks < PERF_PEAKS) {
            detail->peaks[bout->peaks++] = sample;
        } else {
            detail->peaks[capture->weakest_peak] = sample;
        }
        if (bout->peaks == PERF_PEAKS) {
            capture->weakest_peak = 0;
            for (unsigned i = 1; i < PERF_PEAKS; ++i) {
                if (detail->peaks[i].interval_us <
                    detail->peaks[capture->weakest_peak].interval_us) {
                    capture->weakest_peak = i;
                }
            }
        }
    }
}

static void perf_transition(KiSessionPhase old, const KiSession *session) {
    if (old == KI_SESSION_SELECT && session->phase == KI_SESSION_CONFIRM && !session->continuing) {
        perf_path[0] = 0;
    }
    if (old == KI_SESSION_FIGHT && session->phase != KI_SESSION_FIGHT &&
        perf_capture->bout.frames && !perf_capture->pending) {
        perf_capture->bout.winner = session->phase == KI_SESSION_RESULT ? session->winner : 2;
        perf_capture->bout.phase = session->phase;
        perf_capture->pending = true;
    }
}

static bool perf_save_due(const KiSession *session) {
    return perf_capture && perf_capture->pending && session->phase != KI_SESSION_RESULT;
}

static FILE *perf_open(void) {
    if (!perf_storage_ready && !perf_prepare_storage()) {
        return NULL;
    }
    if (*perf_path) {
        return fopen(perf_path, "ab");
    }
    for (unsigned i = 0; i < 1000; ++i) {
        snprintf(perf_path, sizeof perf_path,
                 PERF_SD_DIRECTORY "/" KI_SESSION_LOG_PREFIX "%03u.BIN", i);
        const int fd = open(perf_path, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd >= 0) {
            FILE *file = fdopen(fd, "wb");
            if (!file) {
                close(fd);
            }
            return file;
        }
        if (errno != EEXIST) {
            break;
        }
    }
    return NULL;
}

static __attribute__((noinline)) bool perf_save(bool keep_capture) {
    PerfCapture *capture = perf_capture;
    PerfBout *bout = &capture->bout;
    PerfDetail *detail = capture->detail;
    const uint32_t footer = 0x4b504645; /* KPFE */
    uint32_t coverage = 0;
    // Keep near-complete timing windows and leave partial tails in the summary.
    const unsigned min_elapsed = bout->bin_width_us - bout->bin_width_us / 10;
    for (unsigned i = 0; detail && i < bout->bins; ++i) {
        const PerfBin *bin = &capture->bins[i];
        if (bin->elapsed_us >= min_elapsed &&
            (uint64_t)bin->intervals * PERF_SLOW_FRAME_US < bin->elapsed_us) {
            detail->bin_peaks[coverage++] = detail->bin_peaks[i];
        }
    }
    bout->bytes =
        sizeof *bout + bout->bins * sizeof(PerfBin) +
        (bout->events + bout->peaks + coverage + capture->dip_counts.count) * sizeof(PerfSample) +
        sizeof coverage + sizeof capture->dip_counts + sizeof footer;
    FILE *file = perf_open();
    bool ok = false;
    if (file) {
        ok = fwrite(bout, sizeof *bout, 1, file) == 1 &&
             fwrite(capture->bins, sizeof(PerfBin), bout->bins, file) == bout->bins &&
             (!bout->events ||
              fwrite(detail->events, sizeof(PerfSample), bout->events, file) == bout->events) &&
             (!bout->peaks ||
              fwrite(detail->peaks, sizeof(PerfSample), bout->peaks, file) == bout->peaks) &&
             fwrite(&coverage, sizeof coverage, 1, file) == 1 &&
             (!coverage ||
              fwrite(detail->bin_peaks, sizeof(PerfSample), coverage, file) == coverage) &&
             fwrite(&capture->dip_counts, sizeof capture->dip_counts, 1, file) == 1 &&
             fwrite(capture->dips, sizeof(PerfSample), capture->dip_counts.count, file) ==
                 capture->dip_counts.count &&
             fwrite(&footer, sizeof footer, 1, file) == 1 && fflush(file) == 0;
        if (fclose(file) != 0) {
            ok = false;
        }
    }
    if (ok || keep_capture) {
        PerfSample *dips = capture->dips;
        memset(capture, 0, sizeof *capture);
        capture->dips = dips;
        capture->detail = detail;
    }
    if (!ok) {
        perf_storage_ready = false;
        if (keep_capture) {
            perf_path[0] = 0;
        } else {
            perf_release();
        }
    }
    return ok;
}
