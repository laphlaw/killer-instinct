#pragma once

#include <libdragon.h>

enum { KI_N64_TITLE_BREAK_TICKS = 66, KI_N64_TITLE_PIECES = 10, KI_N64_TITLE_TILES = 16 };

typedef struct {
    uint8_t tiles[KI_N64_TITLE_PIECES][KI_N64_TITLE_TILES];
    bool ready;
} KiN64TitleBreak;

void ki_n64_title_break_prepare(KiN64TitleBreak *effect, const uint16_t *title, uint16_t *textures);
void ki_n64_title_break_draw(const KiN64TitleBreak *effect, surface_t *display, uint16_t *canvas,
                             uint16_t *textures, unsigned tick);
