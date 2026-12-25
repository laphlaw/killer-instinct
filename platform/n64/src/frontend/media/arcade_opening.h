#pragma once
#include <stdbool.h>
#include <surface.h>
#include "media_frames.h"

/* Rare, Nintendo, Ultra 64 and Killer Instinct have real-time attract logos.
 * Each logo's code and data load only while it is on screen. */

/* Call before the game's large allocations. The module loader keeps one small
 * table for good; placed early, it cannot split the memory fights rely on. */
void ki_n64_opening_early(void);
/* Attract scenes drawn by a real-time logo. */
bool ki_n64_opening_scene(unsigned scene);
/* The logo's picture at a tick into its scene. */
unsigned ki_n64_opening_picture(unsigned scene, unsigned tick);
void ki_n64_opening_draw(surface_t *target, unsigned scene, unsigned tick);

/* Ticks before a logo's scene when its loading starts, under the held picture. */
enum { KI_N64_OPENING_LEAD = 9 };

/* Loads a logo and draws its first picture off screen, so it starts on time. */
void ki_n64_opening_prepare(unsigned scene, KiN64MediaFrames *media);
/* Frees the logo on screen, if any, and restores the normal video filter. */
void ki_n64_opening_release(void);

/* The Rare badge turning in the lower-left corner during a stage load. Begin
 * once the fighter cache is lent out. Once the picture on screen is copied it
 * asks spare_frame for a framebuffer outside the display ring to record the
 * turn into; NULL means none. Call unpacked before the
 * cache is restored and end once the stage is open. The service, called
 * often meanwhile, draws at most 30 pictures a second. Without the memory to
 * spare it shows nothing. */
/* The badge spins over picture, or over the screen when picture is NULL. */
void ki_n64_load_badge_begin(const void *picture, void *(*spare_frame)(void));
void ki_n64_load_badge_service(void);
void ki_n64_load_badge_unpacked(void);
void ki_n64_load_badge_end(void);
