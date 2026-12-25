#include "audio_device.h"

/* Build the matching SDK driver here so queue ownership stays with its DMA code. */
#include KI_LIBDRAGON_AUDIO_SOURCE

unsigned ki_n64_audio_discard_unsubmitted(void) {
    disable_interrupts();
    const int queued = audio_get_queued_buffers();
    if (queued == 0) {
        enable_interrupts();
        return 0;
    }

    /* Retain every buffer the SDK still tracks as submitted. Its interrupt
     * handler will reclaim them in order, including a completed buffer whose
     * interrupt has yet to run. */
    uint32_t submitted = 0;
    int index = now_empty;
    const int count = playing_queue;
    for (int i = 0; i < count; ++i) {
        index = (index + 1) % _num_buf;
        submitted |= UINT32_C(1) << index;
    }
    buf_full &= submitted;
    now_writing = now_playing;
    const unsigned discarded = queued - audio_get_queued_buffers();
    enable_interrupts();
    return discarded;
}

bool ki_n64_audio_dma_busy(void) {
    return (AI_regs->status & AI_STATUS_BUSY) != 0;
}
