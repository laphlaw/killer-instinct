#pragma once

/* A failed runtime operation is fatal even when debug assertions are disabled. */
#ifdef N64
#include <debug.h>
#define ki_n64_fatal(...)                                                                          \
    debug_assert_func_f(__FILE__, __LINE__, __func__, "N64 runtime error", __VA_ARGS__)
#else
/* Host builds of the N64 frontend use a stub for libdragon. */
#include <stdio.h>
#include <stdlib.h>
#define ki_n64_fatal(...)                                                                          \
    do {                                                                                           \
        fprintf(stderr, __VA_ARGS__);                                                              \
        fputc('\n', stderr);                                                                       \
        abort();                                                                                   \
    } while (0)
#endif
