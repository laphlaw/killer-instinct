#pragma once
#include "core/audio/sound.h"
#include <stdbool.h>

void ki_n64_ultra64_event(void *context, const KiSoundEvent *event);
void ki_n64_ultra64_stop(void);
unsigned ki_n64_audio_available_overrides(void);
bool ki_n64_ultra_combo_start(unsigned tick);
bool ki_n64_combo_breaker_start(unsigned tick);
void ki_n64_combo_voices_stop(void);
void ki_n64_combo_voices_mix(int16_t *output, unsigned count);

unsigned ki_n64_ultra_combo_ticks(void);

#ifdef KI_N64_ALT_MUSIC
bool ki_n64_music_start(bool credits);
void ki_n64_music_stop(void);
void ki_n64_music_mix(int16_t *output, unsigned count);
#endif
