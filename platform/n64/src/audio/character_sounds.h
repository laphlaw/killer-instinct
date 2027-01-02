#pragma once
#include "core/audio/character_sound_data.h"

/* Reuse the selector tables already owned by the arcade CPU bridge. */
KiCharacterSoundDataView ki_n64_character_sounds(void);
