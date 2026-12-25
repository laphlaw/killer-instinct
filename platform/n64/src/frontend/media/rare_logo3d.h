#pragma once
#include <stdbool.h>
#include <surface.h>

/* Real-time 3D Rareware badge performing attract scene 77: the 0-based
 * picture, two ticks each. */
enum { KI_RARE_PICTURES = 126 };

void ki_n64_rare_draw(surface_t *target, unsigned picture);
/* The badge turning about its upright axis by yaw radians, drawn over the
 * target's pixels, centred in the 4:3 rectangle (x, y, w, h) and height
 * pixels tall, then shown on screen when drawn. When recording the finished
 * pictures, the caller handles reuse of repeated steps. */
void ki_n64_rare_draw_spin(surface_t *target, float yaw, int x, int y, int w, int h, float height,
                           bool recording);
void ki_n64_rare_release(void);
