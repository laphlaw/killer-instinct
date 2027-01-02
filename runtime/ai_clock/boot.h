#pragma once
#include <stdint.h>

/* Fresh v1.5d reset through the zero write to Count at BFC00538.
 * In the reference recompiler each EPROM fetch costs 128 cycles.
 * The fetch groups include both jumps, the status write, the block
 * through 5A8 and the extra branch delay slot. The TLB loop repeats
 * its instructions, but the compiled block is fetched only once. */
static inline uint64_t ki_cold_count_epoch(void) {
    unsigned executed = 4 + 5 + 48 * 11 + 16;
    unsigned fetched = 2 + 2 + 2 + (0x5a8 - 0x4c4) / 4 + 1 + 1;
    return executed + 128 * fetched;
}

/* Fixed work for the verified fresh v1.5d image. These totals include
 * the Count write. Loader data accesses and recompiler fetches are
 * separate from retired instructions. This excludes warm media, whose
 * alternate record-selection branch changes the RAM path. */
static inline uint64_t ki_fresh_boot_sample(void) {
    unsigned reset = 553 + 161610 + 32780 + 2632;
    unsigned loader = 86703650;
    unsigned eprom = 4359669 + 3228;
    unsigned ram = 6897097;
    unsigned coprocessor = 62889 + 3 + 2;
    unsigned division = 22 * 34;
    return reset + loader + eprom * 128 + ram + coprocessor + division;
}
