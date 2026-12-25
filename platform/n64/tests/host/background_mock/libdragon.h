#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *buffer;
} surface_t;
typedef struct rspq_block_s rspq_block_t;
#define CachedAddr(address) (address)
#define data_cache_hit_invalidate(address, bytes) ((void)0)
#define rspq_wait() ((void)0)

/* Discards the text. A function rather than an empty macro, so the compiler
 * still checks the format and sees the arguments used. */
__attribute__((format(printf, 1, 2))) static inline void debugf(const char *format, ...) {
    (void)format;
}
