#include "audio.h"
#include "audio_handoff_trace.h"
#include <libdragon.h>
#include <string.h>

static bool load_clock_active;
static uint64_t load_clock_time, load_clock_debt;

static struct {
    uint64_t movie_cue, last_movie, portraits, fight_on, load_start, load_end;
    uint64_t ready_submit, ready_scan, music, fight_cue, fight_submit;
    unsigned music_tick, fight_cue_tick, fight_tick;
    unsigned music_queue, fight_cue_queue, rate, buffer_samples;
    bool pending_report;
} handoff;

/* Synchronous loading pauses session ticks. Keep audio running in real time
 * at cooperative checkpoints. */
void ki_n64_audio_load_begin(void) {
    assertf(!load_clock_active, "Nested loading audio clock");
    load_clock_active = true;
    load_clock_time = get_ticks();
    load_clock_debt = 0;
}

void ki_n64_audio_handoff_load_begin(void) {
    ki_n64_audio_load_begin();
    handoff.load_start = load_clock_time;
    /* Fight On is already queued and the next cue belongs to Ready.
     * Decode ahead here so the DAC can keep playing through a loader slice.
     * The Ready handoff drains the excess before issuing the arena music. */
    for (unsigned tick = 0; tick < 8 && ki_n64_audio_pending_us() < 130000; ++tick) {
        ki_n64_audio_tick();
    }
}

bool ki_n64_audio_load_active(void) {
    return load_clock_active;
}

void (*ki_n64_audio_load_idle)(void);

bool ki_n64_audio_load_yields(void) {
    return load_clock_active || ki_n64_audio_load_idle;
}

void ki_n64_audio_load_service(void) {
    if (load_clock_active) {
        const uint64_t denominator = (uint64_t)TICKS_PER_SECOND * 1000000;
        const uint64_t now = get_ticks();
        load_clock_debt += (now - load_clock_time) * 58981183ULL;
        load_clock_time = now;
        while (load_clock_debt >= denominator) {
            ki_n64_audio_tick();
            load_clock_debt -= denominator;
        }
    }
    ki_n64_audio_pump();
    if (ki_n64_audio_load_idle) {
        ki_n64_audio_load_idle();
    }
}

void ki_n64_audio_load_end(void) {
    ki_n64_audio_load_service();
    load_clock_active = false;
}

void ki_n64_audio_handoff_cue(unsigned command, unsigned tick) {
    uint64_t now = get_ticks();
    if (command == 231 || command == 1416) {
        KI_AUDIO_TRACE(cue(command, tick));
    }
    switch (command) {
    case 231:
        memset(&handoff, 0, sizeof handoff);
        handoff.movie_cue = now;
        break;
    case 1416:
        handoff.fight_on = now;
        break;
    case 1388:
        if (handoff.music && !handoff.fight_cue) {
            handoff.fight_cue = now;
            handoff.fight_cue_tick = tick;
            handoff.fight_cue_queue = audio_get_queued_buffers();
        }
        break;
    }
}

void ki_n64_audio_handoff_portraits(bool moving) {
    if (moving) {
        handoff.last_movie = get_ticks();
    } else if (!handoff.portraits) {
        handoff.portraits = get_ticks();
    }
}

void ki_n64_audio_handoff_before_present(void) {
    handoff.load_end = get_ticks();
    ki_n64_audio_load_end();
    /* A late loading checkpoint can leave decoded PCM behind a full device
     * queue. Move those samples to the DAC before starting arena time. */
    for (;;) {
        ki_n64_audio_pump();
        int queued = audio_get_queued_buffers();
        if (queued <= 4) {
            break;
        }
        uint64_t deadline = get_ticks() + TICKS_FROM_MS(180);
        while (audio_get_queued_buffers() >= queued) {
            if (get_ticks() >= deadline) {
                return;
            }
        }
    }
}

void ki_n64_audio_handoff_present(const void *buffer, const uint8_t music[4], unsigned tick) {
    handoff.ready_submit = get_ticks();
    uint64_t deadline = handoff.ready_submit + TICKS_FROM_MS(100);
    do {
        surface_t shown = display_get_current_framebuffer();
        if (PhysicalAddr(shown.buffer) == PhysicalAddr(buffer)) {
            handoff.ready_scan = get_ticks();
            break;
        }
    } while (get_ticks() < deadline);
    handoff.music = get_ticks();
    handoff.music_tick = tick;
    handoff.music_queue = audio_get_queued_buffers();
    handoff.rate = audio_get_frequency();
    handoff.buffer_samples = audio_get_buffer_length();
    KI_AUDIO_TRACE(finish(tick));
    ki_n64_audio_stage_music(music, tick);
    ki_n64_audio_tick();
}

void ki_n64_audio_handoff_fight(unsigned tick) {
    if (handoff.music && !handoff.fight_submit) {
        handoff.fight_submit = get_ticks();
        handoff.fight_tick = tick;
        handoff.pending_report = true;
    }
}

static int elapsed_us(uint64_t time) {
    if (!time) {
        return 0;
    }
    uint64_t edge = handoff.fight_on ? handoff.fight_on : handoff.load_start;
    return time >= edge ? (int)TIMER_MICROS(time - edge) : -(int)TIMER_MICROS(edge - time);
}

KiN64AudioHandoff ki_n64_audio_handoff_snapshot(void) {
    return (KiN64AudioHandoff){
        .scan_confirmed = handoff.ready_scan != 0,
        .scan_to_music_us = handoff.ready_scan && handoff.music >= handoff.ready_scan
                                ? TIMER_MICROS(handoff.music - handoff.ready_scan)
                                : 0,
        .load_us = handoff.load_start && handoff.load_end >= handoff.load_start
                       ? TIMER_MICROS(handoff.load_end - handoff.load_start)
                       : 0,
        .queued_pcm_us = handoff.rate ? (uint64_t)handoff.music_queue * handoff.buffer_samples *
                                            1000000u / handoff.rate
                                      : 0,
        .music_tick = handoff.music_tick,
        .fight_cue_tick = handoff.fight_cue_tick,
        .fight_tick = handoff.fight_tick,
    };
}

void ki_n64_audio_handoff_report(void) {
    if (!handoff.pending_report) {
        return;
    }
    handoff.pending_report = false;
    debugf("VS_HANDOFF_US vs_cue=%d vs_submit=%d portraits_submit=%d load_start=%d load_end=%d "
           "ready_submit=%d ready_scan=%d scan_confirmed=%u music=%d music_queue=%u fight_cue=%d "
           "fight_cue_queue=%u fight_submit=%d music_tick=%u fight_cue_tick=%u fight_tick=%u "
           "rate=%u buffer_samples=%u\n",
           elapsed_us(handoff.movie_cue), elapsed_us(handoff.last_movie),
           elapsed_us(handoff.portraits), elapsed_us(handoff.load_start),
           elapsed_us(handoff.load_end), elapsed_us(handoff.ready_submit),
           elapsed_us(handoff.ready_scan), handoff.ready_scan != 0, elapsed_us(handoff.music),
           handoff.music_queue, elapsed_us(handoff.fight_cue), handoff.fight_cue_queue,
           elapsed_us(handoff.fight_submit), handoff.music_tick, handoff.fight_cue_tick,
           handoff.fight_tick, handoff.rate, handoff.buffer_samples);
}
