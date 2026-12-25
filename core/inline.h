#pragma once

/* Part of one routine, split out for reading. It always inlines back into
 * that routine, so the split adds no call. */
#define KI_ALWAYS_INLINE static inline __attribute__((always_inline))
