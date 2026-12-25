#include "ki_platform.h"
#include <time.h>

uint64_t ki_ticks(void) {
    struct timespec t;
    assert(!clock_gettime(CLOCK_MONOTONIC, &t));
    return (uint64_t)t.tv_sec * 1000000u + (unsigned)t.tv_nsec / 1000u;
}
