#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Drop PCM waiting for submission while keeping the pool and active DMA buffers. */
unsigned ki_n64_audio_discard_unsubmitted(void);
bool ki_n64_audio_dma_busy(void);

#ifdef __cplusplus
}
#endif
