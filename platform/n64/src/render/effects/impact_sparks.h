#pragma once

#include <stddef.h>

enum {
    KI_N64_SPARK_ALIGNMENT = 16,
    KI_N64_SPARK_TEXTURE_BYTES = 4096,
    KI_N64_SPARK_TEXTURE_AXES_BYTES = 6672,
    KI_N64_SPARK_SCRATCH_BYTES = 7495,
    KI_N64_SPARK_ADAPTIVE_SCRATCH_BYTES = 7888,
};

/* The arena owns both ranges and retires any queued users before the actor
 * pass uses the scratch. Clear this binding before repurposing either range. */
void ki_n64_prepare_spark_texture(void *texture_storage, size_t texture_bytes, void *scratch,
                                  size_t scratch_bytes);
