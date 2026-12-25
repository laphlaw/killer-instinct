#pragma once
#include "frontend.h"
/* Synchronous full scene + actors + HUD. Return CPU-readable cached RGBA5551;
 * finish queued device writes/cache ownership before returning. Never tick Game. */
typedef bool (*KiN64RecordsSceneDraw)(surface_t *, const KiGame *, void *);

static inline bool ki_n64_frontend_loss_screen(const KiSession *s, KiSessionPhase phase) {
    return s->home_attract && (phase == KI_SESSION_CONTINUE || phase == KI_SESSION_GAME_OVER);
}

static inline bool ki_n64_frontend_backdrop_screen(const KiSession *s, KiSessionPhase phase) {
    return phase == KI_SESSION_INITIALS || phase == KI_SESSION_VERSUS_CONTINUE ||
           ki_n64_frontend_loss_screen(s, phase);
}

/* Call on entry to the initials or loss screens before old media/stage release.
 * Victory retains exact old-tick clean BGR pixels; other owners use draw_scene.
 * Victory borrows records_scratch153600B (disjoint from cache pixels).
 * Other owners may borrow records_scratch plus a disjoint leased records_capture
 * source for draw_scene; main returns that display only after this call. Without
 * a leased source, retain the owned153600-byte fallback for component callers.
 * records_backdrop_owned distinguishes lifetimes; failures publish nothing. */
bool ki_n64_records_frontend_capture(KiN64Frontend *, KiSessionPhase, unsigned, const KiGame *,
                                     KiN64RecordsSceneDraw, void *);
void ki_n64_records_frontend_release(KiN64Frontend *);
/* Write original BGR composition for initials, attract records or home loss
 * screens. False for other phases or absent backing. */
bool ki_n64_records_frontend_draw(KiN64Frontend *, uint16_t *);
/* The caller supplies two disjoint full-size planes and retains the backdrop. */
void ki_n64_records_frontend_load_art(KiN64Frontend *, uint16_t *backdrop, void *scratch);
