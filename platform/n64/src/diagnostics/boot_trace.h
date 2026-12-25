#pragma once
#include <stdint.h>
#ifndef KI_N64_BOOT_DIAGNOSTICS
#define KI_N64_BOOT_DIAGNOSTICS 0
#endif
#if KI_N64_BOOT_DIAGNOSTICS
#ifdef __cplusplus
extern "C" {
#endif
void ki_n64_boot_trace(const char *label, uint32_t value);
void ki_n64_boot_audio_trace(const char *label, uint32_t value);
#ifdef __cplusplus
}
#endif
#define KI_BOOT_TRACE(label, value) ki_n64_boot_trace(label, (uint32_t)(value))
#define KI_BOOT_AUDIO_TRACE(label, value) ki_n64_boot_audio_trace(label, (uint32_t)(value))
#include <errno.h>
#define KI_BOOT_CLEAR_ERROR() (errno = 0)
#define KI_BOOT_ERROR() ((unsigned)errno)
#else
#define KI_BOOT_TRACE(label, value) ((void)0)
#define KI_BOOT_AUDIO_TRACE(label, value) ((void)0)
#define KI_BOOT_CLEAR_ERROR() ((void)0)
#define KI_BOOT_ERROR() 0u
#endif
