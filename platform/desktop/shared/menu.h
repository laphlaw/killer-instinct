#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "runtime.h"

typedef enum {
    KI_MENU_UP,
    KI_MENU_DOWN,
    KI_MENU_LEFT,
    KI_MENU_RIGHT,
    KI_MENU_SELECT,
    KI_MENU_BACK,
    KI_MENU_LOOP,
    KI_MENU_DETAILS,
    /* L1 and R1: the move list's previous and next page. */
    KI_MENU_PREVIOUS_PAGE,
    KI_MENU_NEXT_PAGE
} KiMenuCommand;

bool ki_desktop_menu_active(void);
bool ki_desktop_fmv_playing(void);
bool ki_desktop_combo_watching(void);
bool ki_desktop_menu_can_pause(unsigned player);
void ki_desktop_menu_toggle(unsigned player);
void ki_desktop_menu_debug(void);
void ki_desktop_menu_options(void);
void ki_desktop_menu_preview(void);
void ki_desktop_menu_command(KiMenuCommand command);
/* Hold to scroll. held and pressed carry the bits 1 << KI_MENU_UP and
 * 1 << KI_MENU_DOWN of one pad. Returns the bit that is due again, or 0. */
unsigned ki_desktop_menu_repeat(unsigned player, unsigned held, unsigned pressed);
void ki_desktop_menu_title_action(KiDesktopTitleAction action);
void ki_desktop_menu_click(double x, double y);

/* Configure Controls waits for the next key or controller press. Hosts send it
 * here instead of to the menu, and Escape or Start cancels. Hosts keep their
 * menu, pause and coin keys and never send them. */
bool ki_desktop_menu_capturing(void);
void ki_desktop_menu_capture_key(unsigned key);
void ki_desktop_menu_capture_pad(unsigned input);
void ki_desktop_menu_capture_cancel(void);
double ki_desktop_menu_slow_delta(double delta, bool active, unsigned held);
const uint8_t *ki_desktop_display_pixels(void);
/* Draws the open menu into a premultiplied RGBA overlay of width x height
 * pixels that covers the game image. Returns false, drawing nothing, when no
 * menu uses the overlay. */
bool ki_desktop_menu_overlay(uint8_t *rgba, unsigned width, unsigned height);

/* The window host owns these OS actions. */
const char *ki_desktop_host_label(void);
void ki_desktop_host_toggle_fullscreen(void);
bool ki_desktop_host_has_logs(void);
void ki_desktop_host_open_logs(void);
