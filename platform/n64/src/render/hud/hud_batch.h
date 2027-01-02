#pragma once
#include "core/render/hud.h"

enum { KI_N64_HUD_CPU_SCORE, KI_N64_HUD_CPU_BLANK, KI_N64_HUD_CPU_PRESS_START };

void ki_n64_hud_init(void *workspace, unsigned capacity);
void ki_n64_hud_combo_init(void *workspace, unsigned capacity);
const uint8_t *ki_n64_hud_combo_bank(void);
void ki_n64_hud_set_cpu_score(unsigned display, unsigned side);
/* All earlier GPU/CPU framebuffer owners must be complete and published.
 * Uses shared paint functions in their original order; no simulation updates. */
void ki_n64_hud_compose(KiSurface *, const KiAnnouncerState *, const KiHudState *, unsigned);
/* Reuse the decoded flying-glyph spans with the standard cache barriers. */
void ki_n64_hud_compose_with_spans(KiSurface *, const KiAnnouncerState *, const KiHudState *,
                                   unsigned);
/* The caller owns a coherent framebuffer and publishes all HUD writes afterwards. */
void ki_n64_hud_compose_owned(KiSurface *, const KiAnnouncerState *, const KiHudState *, unsigned);
void ki_n64_hud_release_overlay(void);

/* Visual-only option; shared announcer state and sound commands keep advancing. */
void ki_n64_hud_set_combo_announcements(bool enabled);
void ki_n64_hud_set_offset(unsigned rows);

bool ki_n64_hud_set_flat(bool enabled);
