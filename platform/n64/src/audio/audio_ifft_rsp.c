#include <libdragon.h>
#include <stdint.h>
#include <string.h>
DEFINE_RSP_UCODE(rsp_audio_ifft);
static uint32_t overlay;
static _Alignas(16) uint16_t staging[256];
static unsigned calls, rdft_calls;

bool ki_n64_dcs_ifft(uint16_t *frame) {
    if (!overlay) {
        rspq_init();
        overlay = rspq_overlay_register(&rsp_audio_ifft);
    }
    memcpy(staging, frame, sizeof staging);
    data_cache_hit_writeback_invalidate(staging, sizeof staging);
    rspq_write(overlay, 0, PhysicalAddr(staging));
    rspq_syncpoint_t done = rspq_syncpoint_new();
    rspq_syncpoint_wait(done);
    memcpy(frame, staging, sizeof staging);
    ++calls;
    if (calls == 1) {
        debugf("AUDIO_RSP_ACTIVE calls=1 frame_bytes=512 exact_rounding=1 syncpoint=1\n");
    }
    return true;
}

unsigned ki_n64_dcs_ifft_calls(void) {
    return calls + rdft_calls;
}

enum { RDFT_WORDS = 258, RDFT_CACHE_BYTES = 528 };

static _Alignas(16) uint16_t rdft_staging[RDFT_CACHE_BYTES / sizeof(uint16_t)];

static void rdft_ifft(uint16_t *storage, void (*work)(void *), void *context) {
    if (!overlay) {
        rspq_init();
        overlay = rspq_overlay_register(&rsp_audio_ifft);
    }
    data_cache_hit_writeback_invalidate(storage, RDFT_CACHE_BYTES);
    rspq_write(overlay, 1, PhysicalAddr(storage));
    rspq_syncpoint_t done = rspq_syncpoint_new();
    if (work) {
        rspq_flush();
        work(context);
    }
    rspq_syncpoint_wait(done);
    ++rdft_calls;
    if (rdft_calls == 1) {
        debugf("AUDIO_RSP_RDFT_ACTIVE calls=1 frame_bytes=520 exact_rounding=1 syncpoint=1\n");
    }
}

/* The native decoder owns 528 bytes on whole cache lines. Its overlap
 * callback works on voice and gain state while the RSP owns these lines. */
void ki_n64_dcs_rdft_ifft_in_place(uint16_t *frame, void (*work)(void *), void *context) {
    assertf(!((uintptr_t)frame & 15u), "Unaligned native RDFT buffer");
    rdft_ifft(frame, work, context);
}

void ki_n64_dcs_rdft_ifft(uint16_t *frame) {
    memcpy(rdft_staging, frame, RDFT_WORDS * sizeof(*frame));
    rdft_ifft(rdft_staging, NULL, NULL);
    memcpy(frame, rdft_staging, RDFT_WORDS * sizeof(*frame));
}
