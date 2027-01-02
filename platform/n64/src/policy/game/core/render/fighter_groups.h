#pragma once
#include "core/generated/fighter_stream_data.h"

/* The cartridge renderer owns both compact directories. */
const KiFighterGroup *ki_fighter_body_group(unsigned character, unsigned group);
const KiFighterGroup *ki_fighter_glow_group(unsigned character, unsigned group);
