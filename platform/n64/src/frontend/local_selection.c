#include "local_selection.h"

void ki_n64_local_selection_draw(KiSelection *s, uint16_t *p, unsigned mode, unsigned human_side) {
    ki_selection_backdrop_draw(s, p, 0);
    ki_n64_local_selection_overlay(s, p, mode, human_side);
}

void ki_n64_local_selection_overlay(KiSelection *s, uint16_t *p, unsigned mode,
                                    unsigned human_side) {
    ki_selection_side_overlay(s, p, mode == KI_SESSION_VERSUS ? 2 : 1, human_side);
}
