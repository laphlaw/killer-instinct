#pragma once
#include <stdint.h>
/* Complete aligned/disjoint320x240 planes. Returns0 no prior input,1 row239,
 * or2 exact full callback fallback. Source retained except callback in-place. */
unsigned ki_n64_projected_history(uint16_t *, const uint16_t *, unsigned, int, unsigned,
                                  void (*)(const uint16_t *, uint16_t *));
