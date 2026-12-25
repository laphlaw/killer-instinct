#pragma once

#include <stdint.h>

/* Zero leaves the copy to the caller. N64 builds use
 * platform/n64/src/policy/common/runtime/selection_background.h instead. */
static inline int ki_selection_background(const uint8_t *source, uint16_t *pixels) {
    (void)source;
    (void)pixels;
    return 0;
}
