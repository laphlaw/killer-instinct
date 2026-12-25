#include "audio_handoff_trace.h"
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>

enum { SLOTS = 11, WINDOWS = 2, MAGIC = 0x4b494132 };

#define AI_STATUS (*(volatile uint32_t *)0xa450000c)
#define AI_BUSY (UINT32_C(1) << 30)

typedef struct {
    uint32_t irqs, idle_irqs, max_irq_ticks, max_submit_ticks;
    uint32_t min_peak, max_boundary_step, max_inside_step, clipped;
} Window;

typedef struct {
    uint32_t sequence, versus_tick, fight_on_tick, music_tick, buffer_frames;
    Window windows[WINDOWS];
} Record;

_Static_assert(sizeof(Record) == 84 && 16 + SLOTS * sizeof(Record) <= KI_AUDIO_TRACE_BYTES,
               "Handoff trace exceeds its cartridge region");

static Record record;
static volatile unsigned window = WINDOWS;
static uint32_t cart, sequence;
static uint32_t last_irq, last_submit;
static bool have_irq, have_submit, have_pcm, publish_pending;
static int previous[2];

static unsigned maximum(unsigned a, unsigned b) {
    return a > b ? a : b;
}

static void trace_ai_irq(void) {
    const unsigned index = window;
    if (index >= WINDOWS) {
        return;
    }
    const uint32_t now = TICKS_READ();
    const uint32_t status = AI_STATUS;
    Window *stats = &record.windows[index];
    ++stats->irqs;
    if (!(status & AI_BUSY)) {
        ++stats->idle_irqs;
    }
    if (have_irq) {
        stats->max_irq_ticks = maximum(stats->max_irq_ticks, now - last_irq);
    }
    last_irq = now;
    have_irq = true;
}

void ki_n64_audio_trace_device_open(void) {
    /* libdragon prepends handlers. Register after audio_init to read the
     * hardware status before the SDK can refill the DMA FIFO. */
    disable_interrupts();
    register_AI_handler(trace_ai_irq);
    enable_interrupts();
}

void ki_n64_audio_trace_device_close(void) {
    disable_interrupts();
    window = WINDOWS;
    unregister_AI_handler(trace_ai_irq);
    enable_interrupts();
}

void ki_n64_audio_trace_reset(void) {
    window = WINDOWS;
    publish_pending = false;
}

void ki_n64_audio_trace_cue(unsigned command, unsigned tick) {
    disable_interrupts();
    if (command == 231) {
        memset(&record, 0, sizeof record);
        record.versus_tick = tick;
        for (unsigned index = 0; index < WINDOWS; ++index) {
            record.windows[index].min_peak = UINT32_MAX;
        }
        have_irq = have_submit = have_pcm = false;
        window = 0;
    } else if (window == 0) {
        /* Attribute intervals that cross the cue to the Fight On window. */
        record.fight_on_tick = tick;
        window = 1;
    }
    enable_interrupts();
}

void ki_n64_audio_trace_submit(const int16_t *stereo, unsigned frames) {
    const unsigned index = window;
    if (index >= WINDOWS || !frames) {
        return;
    }
    const uint32_t now = TICKS_READ();
    Window *stats = &record.windows[index];
    record.buffer_frames = frames;
    if (have_submit) {
        stats->max_submit_ticks = maximum(stats->max_submit_ticks, now - last_submit);
    }
    last_submit = now;
    have_submit = true;
    unsigned peak = 0;
    for (unsigned side = 0; side < 2; ++side) {
        int prior = stereo[side];
        if (have_pcm) {
            stats->max_boundary_step =
                maximum(stats->max_boundary_step, abs(prior - previous[side]));
        }
        for (unsigned i = side; i < frames * 2; i += 2) {
            const int sample = stereo[i];
            stats->max_inside_step = maximum(stats->max_inside_step, abs(sample - prior));
            peak = maximum(peak, abs(sample));
            if (sample == INT16_MIN || sample == INT16_MAX) {
                ++stats->clipped;
            }
            prior = sample;
        }
        previous[side] = prior;
    }
    have_pcm = true;
    if (peak < stats->min_peak) {
        stats->min_peak = peak;
    }
}

void ki_n64_audio_trace_finish(unsigned tick) {
    disable_interrupts();
    publish_pending = window == 1;
    window = WINDOWS;
    record.music_tick = tick;
    enable_interrupts();
}

void ki_n64_audio_trace_init(uint32_t status_page, bool cart_ready) {
    if (!cart_ready) {
        return;
    }
    cart = status_page + KI_AUDIO_TRACE_OFFSET;
    io_write(cart, 0);
    io_write(cart + 4, TICKS_PER_SECOND);
    io_write(cart + 8, 0);
    io_write(cart + 12, SLOTS);
    io_write(cart, MAGIC);
}

void ki_n64_audio_trace_publish(void) {
    if (!publish_pending) {
        return;
    }
    publish_pending = false;
    record.sequence = ++sequence;
    for (unsigned index = 0; index < WINDOWS; ++index) {
        const Window *stats = &record.windows[index];
        debugf("AUDIO_AI_TRACE sequence=%lu window=%u irqs=%lu idle=%lu irq_max_ticks=%lu "
               "submit_max_ticks=%lu min_peak=%lu boundary_step=%lu inside_step=%lu clipped=%lu\n",
               (unsigned long)sequence, index, (unsigned long)stats->irqs,
               (unsigned long)stats->idle_irqs, (unsigned long)stats->max_irq_ticks,
               (unsigned long)stats->max_submit_ticks, (unsigned long)stats->min_peak,
               (unsigned long)stats->max_boundary_step, (unsigned long)stats->max_inside_step,
               (unsigned long)stats->clipped);
    }
    if (!cart) {
        return;
    }
    const uint32_t slot = cart + 16 + ((sequence - 1) % SLOTS) * sizeof record;
    uint32_t words[sizeof record / sizeof(uint32_t)];
    memcpy(words, &record, sizeof words);
    io_write(slot, 0);
    for (unsigned i = 1; i < sizeof words / sizeof *words; ++i) {
        io_write(slot + 4 * i, words[i]);
    }
    io_write(slot, sequence);
    io_write(cart + 8, sequence);
}
