#pragma once

/* Colors of the N64 player menu, in RGB. */
#define KI_MENU_PANEL 0x0d121c
#define KI_MENU_EDGE 0x464d5a
#define KI_MENU_ACCENT 0xd29d4a
#define KI_MENU_TITLE 0xefc574
#define KI_MENU_HIGHLIGHT 0x2b384a
#define KI_MENU_TEXT 0xf8f8f0
#define KI_MENU_MUTED 0xb9c1cd

#include <stdint.h>

static inline uint16_t ki_desktop_menu_ink(unsigned rgb) {
    return ((rgb >> 19) & 31) | (((rgb >> 11) & 31) << 5) | (((rgb >> 3) & 31) << 10);
}
