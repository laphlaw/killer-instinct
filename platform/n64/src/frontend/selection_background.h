#pragma once
#include <stdint.h>
/* Exact 320x240 LE16 -> native16 copy, including bit15. Source8-byte aligned,
 * output16-byte aligned and physically disjoint. Returns0 without writes outside
 * this domain, so the shared renderer retains its exact CPU fallback. Caller
 * finishes previous GPU use; no buffer access until synchronous return. */
int ki_n64_selection_background(const uint8_t *, uint16_t *);
void ki_n64_selection_background_release(void);
