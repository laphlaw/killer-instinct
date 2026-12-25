#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Shared framebuffer conversion overlay; also applies the Castle lightning blend. */
bool ki_n64_bgr555_to_rgba5551(const uint16_t *bgr, uint16_t *rgba);
void ki_n64_frame_color_release(void);
