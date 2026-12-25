#include <assert.h>
#include <stdio.h>

#include "platform/n64/src/render/effects/impact_spark_runs.h"

static void check_admission(void) {
    _Static_assert(KI_N64_SPARK_RUN_MIN == 16, "Spark batches start at 16 compatible stamps");
    for (unsigned count = 0; count < 16; ++count) {
        assert(!ki_n64_spark_run_ready(KI_SPARK_RUN_DEFERRED, count));
    }
    assert(ki_n64_spark_run_ready(KI_SPARK_RUN_DEFERRED, 16));
    assert(!ki_n64_spark_run_ready(KI_SPARK_RUN_DEFERRED, 17));
    assert(!ki_n64_spark_run_ready(KI_SPARK_RUN_NONE, 16));
    assert(!ki_n64_spark_run_ready(KI_SPARK_RUN_BLUE, 16));
    assert(!ki_n64_spark_run_ready(KI_SPARK_RUN_PALETTE, 16));
}

static void check_mixed_runs(void) {
    assert(!ki_n64_spark_run_breaks(KI_SPARK_RUN_NONE, 7, 0, false));
    assert(!ki_n64_spark_run_breaks(KI_SPARK_RUN_NONE, 0, 7, true));

    assert(!ki_n64_spark_run_breaks(KI_SPARK_RUN_DEFERRED, 0, 0, false));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_DEFERRED, 0, 6, false));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_DEFERRED, 6, 0, false));
    assert(!ki_n64_spark_run_breaks(KI_SPARK_RUN_PALETTE, 6, 6, false));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_PALETTE, 6, 0, false));

    /* The normalized palette can remain 7 as the blue route changes. */
    assert(!ki_n64_spark_run_breaks(KI_SPARK_RUN_BLUE, 7, 7, true));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_BLUE, 7, 7, false));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_DEFERRED, 7, 7, true));
    assert(ki_n64_spark_run_breaks(KI_SPARK_RUN_PALETTE, 7, 7, true));
}

int main(void) {
    check_admission();
    check_mixed_runs();
    puts("PASS spark run admission, palette splits, and blue route transitions");
    return 0;
}
