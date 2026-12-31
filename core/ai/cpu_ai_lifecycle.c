/* Global reset of the shared CPU AI state, declared in cpu_ai_lifecycle.h. */

#include "core/ai/cpu_ai_lifecycle.h"
#include <assert.h>
#include <string.h>

void ki_cpu_ai_state_reset_projection(KiCpuAiState *state) {
    assert(state);
    /* The arcade clears this range a word at a time. memset gives the same
     * bytes; it does not model the time the arcade loop takes. */
    memset(state, 0, sizeof(*state));
}

void ki_cpu_ai_reset_owners(KiCpuAiState *state, KiCpuAiNativeSharedGlobals *globals,
                            uint8_t output[14]) {
    assert(globals && output);
    ki_cpu_ai_state_reset_projection(state);
    memset(output, 0, 14);
    memset(globals->selection_latch, 0, sizeof globals->selection_latch);
    globals->opponent_size = 0;
    globals->difficulty.special_actor = 0;
}
