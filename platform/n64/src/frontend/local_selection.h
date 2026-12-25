#pragma once
#include "runtime/selection.h"
#include "runtime/session.h"
/* Called ONLY for frontend SELECT/CONFIRM. Fight and CPU art are untouched. */
void ki_n64_local_selection_draw(KiSelection *, uint16_t *, unsigned mode, unsigned human_side);
void ki_n64_local_selection_overlay(KiSelection *, uint16_t *, unsigned mode, unsigned human_side);
