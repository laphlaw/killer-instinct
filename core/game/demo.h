/* Scripted inputs for both players by time, for running the game without a
 * player: mode 1 is a movement-only benchmark, other modes a short bout. */

#pragma once
#include "core/simulation/simulation.h"

static unsigned demo_at(double seconds) {
    return (unsigned)(seconds * KI_ARCADE_HZ + .5);
}

static void demo_input(unsigned tick, unsigned mode, KiInput out[2]) {
    out[0] = (KiInput){0};
    out[1] = (KiInput){0};
    double t = tick / KI_ARCADE_HZ;
    if (mode == 1) {
        /* Retain the original movement-only benchmark sequence. */
        if (t < 1) {
            return;
        }
        if (t < 2.5) {
            out[0].direction = -1;
        } else if (t < 4) {
            out[1].direction = 1;
        } else if (t < 5.5) {
            out[0].direction = 1;
        } else if (t < 7) {
            out[1].direction = -1;
        } else if (t < 10) {
            out[0].direction = out[1].direction = -1;
        } else if (t < 13) {
            out[0].direction = out[1].direction = 1;
        } else if (t < 14) {
            out[0].direction = 1;
            out[1].direction = -1;
        }
        return;
    }
    /* Input cues only. Physics, move duration and collision remain arcade data. */
    if (t >= 1 && t < 2) {
        out[0].down = true;
    }
    if (t >= 2 && t < 3) {
        out[1].down = true;
    }
    if (tick == demo_at(3)) {
        out[0].up = true;
        out[0].pressed_up = true;
    }
    if (tick == demo_at(4.5)) {
        out[1].up = true;
        out[1].pressed_up = true;
    }
    if (t >= 6 && t < 8) {
        out[0].direction = 1;
        out[1].direction = -1;
    }
    for (unsigned move = 0; move < 6; ++move) {
        if (tick == demo_at(9 + move)) {
            out[0].attacks = out[0].pressed_attacks = 1u << move;
        }
        if (tick == demo_at(15 + move)) {
            out[1].attacks = out[1].pressed_attacks = 1u << move;
        }
    }
    if (t >= 21 && t < 23) {
        out[0].direction = -1;
        out[1].direction = 1;
    }
    if (t >= 23.5 && t < 25) {
        out[0].down = true;
    }
    if (tick == demo_at(24)) {
        out[0].attacks = out[0].pressed_attacks = 1;
    }
    if (t >= 25.5 && t < 27) {
        out[1].down = true;
    }
    if (tick == demo_at(26)) {
        out[1].attacks = out[1].pressed_attacks = 32;
    }
    if (t >= 27 && t < 28) {
        out[0].direction = 1;
        out[1].direction = -1;
    }
    if (tick == demo_at(28)) {
        out[0].up = true;
        out[0].pressed_up = true;
    }
    if (tick == demo_at(28.2)) {
        out[0].attacks = out[0].pressed_attacks = 32;
    }
    if (tick == demo_at(30)) {
        out[1].up = true;
        out[1].pressed_up = true;
    }
    if (tick == demo_at(30.2)) {
        out[1].attacks = out[1].pressed_attacks = 2;
    }
    if (t >= 32 && t < 33) {
        out[0].direction = 1;
        out[1].direction = -1;
    }
    if (tick == demo_at(33)) {
        out[0].attacks = out[0].pressed_attacks = 1;
    }
    if (tick == demo_at(34)) {
        out[1].attacks = out[1].pressed_attacks = 1;
    }
}
