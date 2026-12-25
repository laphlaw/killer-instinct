#pragma once

#include "chicago_rooftop_adapter.h"

void ki_chicago_rooftop_painter_prepare(KiChicagoRooftopAdapter *);
void ki_chicago_rooftop_painter_draw(KiChicagoRooftopAdapter *, uint16_t *, const KiGame *);
void ki_chicago_rooftop_painter_release(void);
