#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t location, bytes;
} KiBoxingGymAudioPage;

void ki_n64_boxing_gym_audio_set_active(bool active);
void ki_n64_boxing_gym_audio_leave(void);
void ki_n64_boxing_gym_audio_prefetch(void);
bool ki_n64_boxing_gym_audio_active(void);
const uint8_t *ki_n64_boxing_gym_audio_page(const KiBoxingGymAudioPage *page);
void ki_n64_boxing_gym_audio_hint(const KiBoxingGymAudioPage *current,
                                  const KiBoxingGymAudioPage *next);
void ki_n64_boxing_gym_audio_admitted(void);

#ifdef __cplusplus
}
#endif
