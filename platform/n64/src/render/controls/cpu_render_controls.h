#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Requested options; applied only by commit at an idle frame boundary. Defaults ON. */
void ki_n64_cpu_hud_fast_set(unsigned on);
unsigned ki_n64_cpu_hud_fast_get(void);
void ki_n64_cpu_cache_read_set(unsigned on);
unsigned ki_n64_cpu_cache_read_get(void);
void ki_n64_cpu_cache_write_set(unsigned on);
unsigned ki_n64_cpu_cache_write_get(void);
/* After RDP/RSP initialization, before any work for the next frame, with all
 * prior RDP work already completed by the caller's producer ownership fence.
 * Cache changes drain RSP work and publish/invalidate CPU cache lines once;
 * rspq_wait() alone is not a general RDP completion fence. */
void ki_n64_cpu_render_commit(void);
/* requested/applied HUD, requested/applied acquire, requested/applied publish */
void ki_n64_cpu_render_state(unsigned out[6]);
#ifdef __cplusplus
}
#endif
