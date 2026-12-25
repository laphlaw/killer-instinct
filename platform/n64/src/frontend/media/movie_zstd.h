#pragma once
#include <stddef.h>

/* Opt-in decoder; callers own and bound its aligned workspace. */
size_t ki_n64_zstd_context_bytes(void);
void *ki_n64_zstd_init(void *workspace, size_t bytes);
size_t ki_n64_zstd_decode(void *context, void *output, size_t capacity, const void *input,
                          size_t bytes);
