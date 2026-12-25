/* The synthetic profile matches exactly two different poses, front to back. */
#include "core/effects/effects.h"
#include <assert.h>

unsigned ki_n64_omitted_shadows(const KiEffectsState *);

static const KiEffectsState *ultra;

bool ki_n64_ultra_active(const KiEffectsState *state) {
    return state == ultra;
}

static void test_ultra(void) {
    KiEffectsState state = {.active = 8};
    for (unsigned i = 0; i < 32; ++i) {
        state.order[i] = i;
    }
    /* Reverse the ends to check that draw order, not slot number, selects the tail. */
    state.order[2] = 7;
    state.order[7] = 2;
    ultra = &state;
    for (unsigned fighter = 0; fighter < KI_CHARACTER_COUNT; ++fighter) {
        for (unsigned i = 2; i < 8; ++i) {
            state.actors[i] = (KiEffect){.type = 31, .frame = i, .character = fighter, .owner = 1};
        }
        unsigned skipped = ki_n64_omitted_shadows(&state);
        if (fighter == KI_CHARACTER_SPINAL || fighter == KI_CHARACTER_EYEDOL) {
            assert(skipped == 0);
        } else if (fighter == KI_CHARACTER_COMBO || fighter == KI_CHARACTER_JAGO ||
                   fighter == KI_CHARACTER_CINDER) {
            assert(skipped == 0x78);
        } else {
            assert(skipped == 0xf8);
        }
    }
    for (unsigned i = 2; i < 8; ++i) {
        state.actors[i].character = KI_CHARACTER_RIPTOR;
    }
    state.actors[2].render_flags = 1;
    assert(ki_n64_omitted_shadows(&state) == 0xb8);
    state.actors[4].owner = 0;
    assert(ki_n64_omitted_shadows(&state) == 0);
    state.actors[4].owner = 1;
    state.actors[4].character = KI_CHARACTER_JAGO;
    assert(ki_n64_omitted_shadows(&state) == 0);
    state.actors[4].character = KI_CHARACTER_RIPTOR;
    ultra = NULL;
    assert(ki_n64_omitted_shadows(&state) == 0);
}

int main(void) {
    test_ultra();
    KiEffectsState state = {0};
    for (unsigned i = 0; i < 32; ++i) {
        state.order[i] = i;
    }
    state.active = 4;
    state.actors[2] = (KiEffect){.type = 31, .frame = 1};
    state.actors[3] = (KiEffect){.type = 31, .frame = 2};
    assert(ki_n64_omitted_shadows(&state) == (1u << 3));
    state.actors[3].owner = 1;
    assert(ki_n64_omitted_shadows(&state) == 0);
    state.actors[3].owner = 0;
    state.actors[3].frame = 3;
    assert(ki_n64_omitted_shadows(&state) == 0);
    state.actors[3].frame = 2;
    state.actors[4] = state.actors[2];
    assert(ki_n64_omitted_shadows(&state) == 0);
    state.actors[4].render_flags = 1;
    assert(ki_n64_omitted_shadows(&state) == (1u << 3));
    state.actors[3].render_flags = 1;
    assert(ki_n64_omitted_shadows(&state) == 0);
}
