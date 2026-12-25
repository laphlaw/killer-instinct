/* Exercise the production handoff with a full DAC queue and a late load
 * checkpoint. Each mock DMA completion plays exactly one queued buffer. */
#include <libdragon.h>
#include "platform/n64/src/audio/audio.h"

static uint64_t now, next_dma;
static unsigned queued, pending, played;
static bool stalled;

uint64_t get_ticks(void) {
    now += 100;
    if (!stalled && now >= next_dma) {
        next_dma += 16000;
        if (queued) {
            --queued;
            ++played;
        }
    }
    return now;
}

int audio_get_queued_buffers(void) {
    return (int)queued;
}

int audio_get_buffer_length(void) {
    return 256;
}

int audio_get_frequency(void) {
    return 15625;
}

surface_t display_get_current_framebuffer(void) {
    return (surface_t){0};
}

void debugf(const char *format, ...) {
    (void)format;
}

void ki_n64_audio_stage_music(const uint8_t music[4], unsigned tick) {
    (void)music;
    (void)tick;
}

void ki_n64_audio_tick(void) {
    assert(0 && "Unexpected simulation tick while draining");
}

void ki_n64_audio_pump(void) {
    while (pending >= 256 && queued < 10) {
        pending -= 256;
        ++queued;
    }
}

static void check_drain(unsigned initial_queue, unsigned ring_samples) {
    next_dma = now + 16000;
    queued = initial_queue;
    pending = ring_samples;
    played = 0;
    ki_n64_audio_load_begin();
    ki_n64_audio_handoff_before_present();
    assert(!ki_n64_audio_load_active());
    assert(pending == ring_samples % 256 && queued <= 4);
    assert(256 * (played + queued) + pending == 256 * initial_queue + ring_samples);
}

int main(void) {
    check_drain(2, 19);
    check_drain(10, 0);
    check_drain(9, 3752);
    check_drain(10, 16384);
    queued = 10;
    stalled = true;
    uint64_t start = now;
    ki_n64_audio_load_begin();
    ki_n64_audio_handoff_before_present();
    assert(now - start <= TICKS_FROM_MS(181));
    assert(queued == 10 && !ki_n64_audio_load_active());
}
