/* KI1 recovered CPU bridge shared with the desktop host. Only trace delivery
 * is platform-specific: unsupported reads still latch and reach the host error. */
#include <stdio.h>
#include <stdarg.h>
#ifndef KI_N64_AI_TRACE
#define KI_N64_AI_TRACE 0
#endif
static int ki_n64_ai_trace(FILE *stream, const char *format, ...) {
#if KI_N64_AI_TRACE
    va_list args;
    va_start(args, format);
    int result = vfprintf(stream, format, args);
    va_end(args);
    return result;
#else
    (void)stream;
    (void)format;
    return 0;
#endif
}

#define fprintf ki_n64_ai_trace
#if !KI_N64_AI_TRACE
static int ki_n64_ai_flush(FILE *stream) {
    (void)stream;
    return 0;
}

#define fflush ki_n64_ai_flush
#endif
#include "runtime/arcade_ai.c"

#include "platform/n64/src/audio/character_sounds.h"

KiCharacterSoundDataView ki_n64_character_sounds(void) {
    return (KiCharacterSoundDataView){
        .entries = ki_audio_entries,
        .entry_count = sizeof ki_audio_entries / sizeof *ki_audio_entries,
        .commands = ki_audio_commands,
        .command_count = sizeof ki_audio_commands / sizeof *ki_audio_commands,
        .ranges = ki_audio_ranges,
        .range_count = sizeof ki_audio_ranges / sizeof *ki_audio_ranges,
    };
}
