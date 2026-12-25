/* HUD drawing: life bars, timer, combo counter and ratings, READY and time-out
 * text. */

#ifndef KI_HUD_H
#define KI_HUD_H
#include <ki_platform.h>
#include <stdint.h>
#include "hud_state.h"
#include "core/audio/sound.h"
extern unsigned ki_hud_bytes;
void ki_hud_init(void);
void ki_hud_combo_init(void);
void ki_hud_combo_draw(KiSurface *frame, const KiAnnouncerState *state, unsigned tick);
/* Optional host-only rating artwork. Returning false retains the arcade image. */
typedef int (*KiComboRatingDraw)(KiSurface *, const KiAnnouncerState *, unsigned side, int x,
                                 int y_q8, int scale, void *);
void ki_hud_combo_draw_labels(KiSurface *, const KiAnnouncerState *, unsigned tick,
                              KiComboRatingDraw, void *);
void ki_hud_combo_rating_draw(KiSurface *, unsigned rating, int x, int y_q8, int scale);
/* Original c33c READY countdown112..0; presentation only, no state mutation. */
void ki_hud_ready_draw(KiSurface *frame, unsigned remaining);
/* Original c2f8..c328 TIME OUT artwork. */
void ki_hud_timeout_draw(KiSurface *frame);
void ki_hud_draw(KiSurface *frame, const KiHudState *state);
void ki_hud_draw_arcade_clock(KiSurface *frame, const KiHudState *state, uint32_t clock,
                              unsigned hidden_scores);
void ki_hud_draw_shifted(KiSurface *frame, const KiHudState *state, unsigned rows);
#endif
