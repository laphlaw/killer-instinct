#pragma once

#include <stdbool.h>

enum { KI_N64_SPARK_RUN_MIN = 16 };

typedef enum {
    KI_SPARK_RUN_NONE,
    KI_SPARK_RUN_BLUE,
    KI_SPARK_RUN_DEFERRED,
    KI_SPARK_RUN_PALETTE,
} KiSparkRun;

static inline bool ki_n64_spark_run_breaks(KiSparkRun run, unsigned palette, unsigned next_palette,
                                           bool next_blue) {
    return run != KI_SPARK_RUN_NONE &&
           ((run == KI_SPARK_RUN_BLUE) != next_blue || palette != next_palette);
}

static inline bool ki_n64_spark_run_ready(KiSparkRun run, unsigned visible_stamps) {
    return run == KI_SPARK_RUN_DEFERRED && visible_stamps == KI_N64_SPARK_RUN_MIN;
}
