#pragma once
#include "core/audio/sound.h"
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
bool ki_n64_audio_init(void);
#ifdef KI_N64_ALT_MUSIC
void ki_n64_audio_select_music(bool enable);
#endif
void ki_n64_audio_reset(const uint8_t stage_music[4]);
void ki_n64_audio_leave_fight(void);
void ki_n64_audio_switch_movie(void);
void ki_n64_audio_discard_pending_pcm(void);
void ki_n64_audio_restart_practice(const uint8_t stage_music[4]);
unsigned ki_n64_audio_name_ticks(unsigned command, unsigned side);
/* Track the final selection cue from command submission through the DAC. */
void ki_n64_audio_mark_practice_name(unsigned command, unsigned tick);
bool ki_n64_audio_practice_name_played(unsigned tick);
void ki_n64_audio_stage_music(const uint8_t stage_music[4], unsigned tick);
void ki_n64_audio_event(void *, const KiSoundEvent *);
bool ki_n64_audio_2013_announcer(void);

enum { KI_AUDIO_ANNOUNCER = 1, KI_AUDIO_SELECT_MUSIC = 2, KI_AUDIO_CREDITS_MUSIC = 4 };

void ki_n64_audio_set_overrides(unsigned flags);
bool ki_audio_exact_set(unsigned flags);
bool ki_audio_mixer_direct_set(unsigned enabled);
unsigned ki_n64_audio_quality_get(void);
bool ki_n64_audio_quality_request(unsigned quality);
/* One-based shake phase for buffered Warehouse audio. Zero ends the effect. */
extern unsigned warehouse_shake_phase;
void ki_n64_audio_tick_flat(void);
void ki_n64_audio_tick_coliseum(void);
void ki_n64_audio_tick(void);
void ki_n64_audio_pump(void);
void ki_n64_audio_begin_pause_cue(void);
void ki_n64_audio_end_pause_cue(void);
void ki_n64_audio_service_pause_cue(void);
unsigned ki_n64_audio_pending_us(void);
void ki_n64_audio_load_begin(void);
bool ki_n64_audio_load_active(void);
void ki_n64_audio_load_service(void);
/* Called after each load service while set, to draw during long loads. */
extern void (*ki_n64_audio_load_idle)(void);
/* True while long loads should call the load service: audio keeps time
 * across the load, or something draws during it. */
bool ki_n64_audio_load_yields(void);
void ki_n64_audio_load_end(void);
void ki_n64_audio_handoff_cue(unsigned command, unsigned tick);
void ki_n64_audio_handoff_load_begin(void);
void ki_n64_audio_handoff_portraits(bool moving);
void ki_n64_audio_handoff_before_present(void);
void ki_n64_audio_handoff_present(const void *buffer, const uint8_t music[4], unsigned tick);
void ki_n64_audio_handoff_fight(unsigned tick);
void ki_n64_audio_handoff_report(void);

typedef struct {
    unsigned scan_confirmed, scan_to_music_us, load_us, queued_pcm_us;
    unsigned music_tick, fight_cue_tick, fight_tick;
} KiN64AudioHandoff;

KiN64AudioHandoff ki_n64_audio_handoff_snapshot(void);
unsigned ki_n64_audio_gap_count(void);
void ki_n64_audio_report(unsigned frame, unsigned tick);
#ifdef __cplusplus
}
#endif
