#pragma once
#include "core/render/hud.h"

typedef struct {
    unsigned width[2], height[2];
    uint8_t *data[2];
} KiComboLabels;

int ki_combo_labels_load(KiComboLabels *, const char *crazy, const char *godlike);
void ki_combo_labels_free(KiComboLabels *);
int ki_combo_labels_draw(KiSurface *, const KiAnnouncerState *, unsigned side, int x, int y_q8,
                         int scale, void *);
