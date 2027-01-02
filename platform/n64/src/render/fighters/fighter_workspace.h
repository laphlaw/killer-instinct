#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>

enum {
    KI_N64_BODY_SLOT_BYTES = 104 * 1024,
    KI_N64_CLOCK_SCRATCH_BYTES = 84 * 1024,
    KI_N64_BACKDROP_BYTES = 320 * 240 * 2
};

/* Scratch exists only while the fighter bank owns the battle buffers. */
typedef struct {
    void *scratch;
    bool clock;
} KiN64FighterWorkspace;

static inline bool ki_n64_workspace_can_lend(const KiN64FighterWorkspace *w) {
    return w->scratch && !w->clock;
}

static inline void *ki_n64_workspace_clock_acquire(KiN64FighterWorkspace *w, unsigned bytes) {
    if (!ki_n64_workspace_can_lend(w) || !bytes || bytes > KI_N64_CLOCK_SCRATCH_BYTES) {
        return NULL;
    }
    w->clock = true;
    return w->scratch;
}

static inline void ki_n64_workspace_clock_release(KiN64FighterWorkspace *w) {
    assert(w->clock);
    w->clock = false;
}
