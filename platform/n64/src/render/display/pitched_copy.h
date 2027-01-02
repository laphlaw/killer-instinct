#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
bool ki_n64_pitched_copy_init(void);
void ki_n64_pitched_copy_release(void);
void ki_n64_pitched_copy_stats(unsigned[4]);
/* Private synchronous borrow. Reject before stores on unsupported alignment,
 * cached owner, bounds, source/output overlap or pitch. Empty rows are a no-op.
 * All prior producers must have released canvas; no CPU access until return. */
int ki_n64_pitched_copy(uint16_t *, const uint8_t *, size_t, const uint8_t *, unsigned, unsigned,
                        unsigned);

/* Same read-only bit15 predicate as layered_validate.h. Only cached16aligned
 * full frames admit; original portable predicate handles all other counts. */
int ki_n64_pitched_bgr15_valid(const uint16_t *, size_t);
void ki_n64_pitched_validation_stats(unsigned[2]);

/* Exact in-place original bit15 mask. Caller has completed prior writers.
 * Cached16aligned full frames relinquish CPU cache ownership before RSP DMA
 * and return synchronously. Other buffers/counts keep the CPU alias contract.
 * No allocation and no lower15bit/color changes. */
void ki_n64_pitched_bgr15_normalize(uint16_t *, size_t);

/* Synchronous copy of [0,first) and [after,bytes) between disjoint cached game buffers. Returns
 * false before any stores when the caller should use memcpy instead. */
bool ki_n64_copy_state(void *dst, const void *src, size_t first, size_t after, size_t bytes);
