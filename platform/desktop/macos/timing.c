#include "ki_platform.h"
#include <time.h>

uint64_t ki_ticks(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000;
}
