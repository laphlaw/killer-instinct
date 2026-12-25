#ifndef KI_DESKTOP_TITLE_BREAK_H
#define KI_DESKTOP_TITLE_BREAK_H

#include "runtime/selection.h"
#include <stdbool.h>

enum { KI_TITLE_BREAK_FRAMES = 101 };

typedef struct {
    uint16_t texture[512 * 256];
    unsigned frame;
} KiTitleBreak;

/* The caller first draws the outgoing 320x240 title into the start of texture. */
void ki_title_break_begin(KiTitleBreak *effect);
void ki_title_break_draw(const KiTitleBreak *effect, uint16_t *pixels);

#endif
