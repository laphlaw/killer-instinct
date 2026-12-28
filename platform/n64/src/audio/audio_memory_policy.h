#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Root must fence RSP/RDP, keep the current stage resident, stop audio,
 * then apply policies and reset the same fight/cold audio before rendering.
 * reserve is additional free heap required AFTER allocating new buffers.
 * Full cache + 3 groups is rejected. Getters report ACTUAL allocations. */
void ki_n64_audio_policy_stop(void);
bool ki_n64_audio_cache_pages_set(unsigned pages, unsigned reserve);
unsigned ki_n64_audio_cache_pages_get(void);
unsigned ki_n64_audio_cache_required(unsigned pages);
unsigned ki_n64_audio_policy_error(void);
bool ki_n64_fighter_group_slots_set(unsigned slots, unsigned reserve);
unsigned ki_n64_fighter_group_slots_get(void);
unsigned ki_n64_fighter_policy_error(void);
bool ki_n64_audio_catalogue_set(unsigned keys);
unsigned ki_n64_audio_catalogue_get(void);
/* Error0=none,1=invalid,2=unsafe full cache + 3 groups,3=not-stopped/not-initialized,
 * 4=reserve/allocation. Failure retains old ownership/allocation. */
#ifdef __cplusplus
}
#endif

void ki_n64_fighter_movie_workspace(bool borrow);
/* True while the fighter cache is lent out as movie workspace. */
bool ki_n64_fighter_movie_workspace_lent(void);
