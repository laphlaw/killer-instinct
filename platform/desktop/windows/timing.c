#include "ki_platform.h"
#include "platform/desktop/shared/system.h"
#include <SDL.h>
#include <windows.h>
#include <psapi.h>
#include <bcrypt.h>

uint64_t ki_ticks(void) {
    static uint64_t frequency;
    if (!frequency) {
        frequency = SDL_GetPerformanceFrequency();
    }
    uint64_t ticks = SDL_GetPerformanceCounter();
    return ticks / frequency * 1000000 + ticks % frequency * 1000000 / frequency;
}

uint64_t ki_desktop_peak_rss_bytes(void) {
    PROCESS_MEMORY_COUNTERS usage;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &usage, sizeof usage)) {
        return 0;
    }
    return usage.PeakWorkingSetSize;
}

uint32_t ki_desktop_random_seed(void) {
    uint32_t seed;
    if (BCryptGenRandom(NULL, (PUCHAR)&seed, sizeof seed, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) {
        return 0;
    }
    return seed;
}
