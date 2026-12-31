#pragma once
#include <stdbool.h>

/* Only elapsed time spent playing may become game ticks. A focus change
 * can begin and end between two pumps, even below the suspension cutoff. */
static inline double ki_desktop_tick_budget(double previous, double elapsed, bool active,
                                            bool paused, bool interrupted) {
    if (!active || paused || interrupted || elapsed < 0 || elapsed > .25) {
        return 0;
    }
    return previous + elapsed;
}
