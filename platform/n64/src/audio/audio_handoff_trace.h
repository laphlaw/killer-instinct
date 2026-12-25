#pragma once
#include <stdbool.h>
#include <stdint.h>

/* KI_AUDIO_TRACE(submit(buffer, frames)) calls ki_n64_audio_trace_submit in a
 * build with N64_AUDIO_HANDOFF_TRACE=1. Other builds compile the call and its
 * arguments out. */
#ifndef KI_N64_AUDIO_HANDOFF_TRACE
#define KI_N64_AUDIO_HANDOFF_TRACE 0
#endif
#if KI_N64_AUDIO_HANDOFF_TRACE
#define KI_AUDIO_TRACE(call) ki_n64_audio_trace_##call
#else
#define KI_AUDIO_TRACE(call) ((void)0)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* After the cartridge's 64 movie motion counters and before USB scratch. */
enum { KI_AUDIO_TRACE_OFFSET = 0xc40, KI_AUDIO_TRACE_BYTES = 0x3c0 };

void ki_n64_audio_trace_device_open(void);
void ki_n64_audio_trace_device_close(void);
void ki_n64_audio_trace_reset(void);
void ki_n64_audio_trace_cue(unsigned command, unsigned tick);
void ki_n64_audio_trace_submit(const int16_t *stereo, unsigned frames);
void ki_n64_audio_trace_finish(unsigned tick);
void ki_n64_audio_trace_init(uint32_t status_page, bool cart_ready);
void ki_n64_audio_trace_publish(void);

#ifdef __cplusplus
}
#endif
