#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "platform/desktop/game/combo_labels.h"
bool ki_sdl_settings_init(const char *resources, const char *preset, const char *viewport,
                          const char *stages, const char *gameplay);
bool ki_sdl_settings_load(KiComboLabels *, bool audio);
bool ki_sdl_settings_apply(bool audio);
const char *ki_sdl_preset(void);
const char *ki_sdl_choice(const char *category);
void ki_sdl_settings_log(void);
void ki_sdl_settings_cycle(unsigned row, int direction);
#ifdef __cplusplus
}
#endif
