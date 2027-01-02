#pragma once
#include "core/generated/fighter_stream_data.h"

/* Callers validate both indices. Equal records may share storage. */
static inline const KiFighterGroup *ki_fighter_body_group(unsigned character, unsigned group) {
    return &ki_fighter_groups[character][group];
}

static inline const KiFighterGroup *ki_fighter_glow_group(unsigned character, unsigned group) {
    return &ki_fighter_character_effect_groups[character][group];
}
