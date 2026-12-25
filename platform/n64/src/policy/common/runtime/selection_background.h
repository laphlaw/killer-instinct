#pragma once

/* Replaces runtime/selection_background.h with a coarse RSP copy. */
#include <stdint.h>

int ki_n64_selection_background(const uint8_t *, uint16_t *);
#define ki_selection_background ki_n64_selection_background
