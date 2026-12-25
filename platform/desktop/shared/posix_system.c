#include "system.h"

#include <stdlib.h>
#include <sys/resource.h>

uint64_t ki_desktop_peak_rss_bytes(void) {
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage)) {
        return 0;
    }
#ifdef __linux__
    return (uint64_t)usage.ru_maxrss * 1024;
#else
    return usage.ru_maxrss;
#endif
}

uint32_t ki_desktop_random_seed(void) {
    return arc4random();
}
