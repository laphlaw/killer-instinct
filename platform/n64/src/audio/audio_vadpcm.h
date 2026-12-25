#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
void ki_n64_dcs_vadpcm_init(void);
void ki_n64_dcs_vadpcm_close(void);
void ki_n64_dcs_vadpcm_reset(void);
void ki_n64_dcs_vadpcm_begin(void);
bool ki_n64_dcs_vadpcm_voice(unsigned channel, unsigned key, unsigned frame, unsigned gain);
bool ki_n64_dcs_vadpcm_cpu_required(void);
void ki_n64_dcs_vadpcm_finish(uint16_t *frame, int shift, const int *order);
void ki_n64_dcs_vadpcm_report(unsigned frame, unsigned tick);
#ifdef __cplusplus
}
#endif
