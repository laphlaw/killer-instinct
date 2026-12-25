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
