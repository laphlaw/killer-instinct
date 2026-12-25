#pragma once
#include <stdbool.h>
#include "core/audio/sound.h"
#ifdef __cplusplus
extern "C" {
#endif
bool ki_audio_init(const char *assets, bool device, const char *wav, const char *trace);
/* Enhanced preset only; disabling also stops an in-flight replacement. */
void ki_audio_enhanced_attract(bool enabled);
/* PCM16 mono31250 pack stream, prepared before output starts. No file I/O in ticks. */
bool ki_audio_load_selection_music(const char *path, uint32_t loop_start, uint32_t loop_end,
                                   double gain_db);
bool ki_audio_load_stage_music(const char *stage, unsigned slot, const char *path,
                               uint32_t loop_start, uint32_t loop_end, double gain_db);
/* Preload named packs, then switch without file I/O or resetting the decoder. */
bool ki_audio_load_pack_music(const char *pack, const char *stage, unsigned slot, const char *path,
                              uint32_t loop_start, uint32_t loop_end, double gain_db);
bool ki_audio_load_pack_credits_music(const char *pack, const char *path, uint32_t loop_start,
                                      uint32_t loop_end, double gain_db);
/* Replaces the humiliation music, original command4, wherever the game plays it. */
bool ki_audio_load_pack_humiliation_music(const char *pack, const char *path, uint32_t loop_start,
                                          uint32_t loop_end, double gain_db);
bool ki_audio_select_music_pack(const char *pack);
bool ki_audio_load_pack_breaker_voice(const char *pack, const char *path, double gain_db);
/* Append an equally weighted take to a semantic callout. Prepared at startup. */
bool ki_audio_load_pack_voice(const char *pack, const char *cue, const char *path, double gain_db);
/* Read-only live queue context on the main thread; never serialized or mutated. */
void ki_audio_announcer_context(const KiAnnouncerState *state);
void ki_audio_voice_seed(uint32_t seed); /* Reproducible replay diagnostics only. */
bool ki_audio_select_voice_pack(const char *pack);
void ki_audio_use_music_pack(bool enabled);
/* Sound test: play one cue of a loaded music pack ("music.selection",
 * "music.credits", "music.humiliation" or "music.stage.KEY.slotN") over the decoder. */
bool ki_audio_has_pack_cue(const char *pack, const char *cue);
bool ki_audio_preview_pack_cue(const char *pack, const char *cue);
void ki_audio_stop_preview(void);
/* Host scene identity, not command9 alone (the paid title also uses9). */
void ki_audio_selection_context(bool active, unsigned tick);
void ki_audio_credits_context(bool active, unsigned tick);
void ki_audio_stage_context(const char *stage, bool active, unsigned tick);
unsigned ki_audio_ultra_voice_ticks(void);
void ki_audio_reset(const uint8_t stage_music[4], bool selection);
/* A scene music command preserves decoder voices already playing. */
void ki_audio_stage_music(const uint8_t stage_music[4], unsigned tick);
/* Enhanced endurance policy: switch main/danger only when the desired slot
 * changes. Retains decoder voices and the current loop position otherwise. */
void ki_audio_fight_music(bool low_life, unsigned tick);
/* Source attract fade, relative to the host's existing moderate cabinet gain. */
void ki_audio_cabinet_volume(unsigned level);
void ki_audio_event(void *, const KiSoundEvent *);
void ki_audio_tick(void);
void ki_audio_pause(bool);
void ki_audio_begin_pause_cue(void);
void ki_audio_service_pause_cue(void);
void ki_audio_end_pause_cue(void);
void ki_audio_flush(void);
void ki_audio_finish(void);
#ifdef __cplusplus
}
#endif
