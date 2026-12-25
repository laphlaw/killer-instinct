#pragma once

#ifdef N64
#include <libdragon.h>
#endif
#include "core/simulation/simulation.h"
#include "controller_input_alias.h"

static KiN64PadLatch pad_latch[2];
static KiN64PadFrame pad_frame[2];
static uint8_t menu_attacks[2];

/* LP, MP, FP, LK, MK, HK in the arcade input word. */
static uint8_t attack_buttons(joypad_buttons_t buttons) {
    return (buttons.b ? 1 : 0) | (buttons.c_left ? 2 : 0) | (buttons.c_up || buttons.l ? 4 : 0) |
           (buttons.a ? 8 : 0) | (buttons.c_down ? 16 : 0) |
           (buttons.c_right || buttons.r ? 32 : 0);
}

#ifndef KI_N64_CONTROLLER_ATTACKS
#define KI_N64_CONTROLLER_ATTACKS attack_buttons
#endif

static unsigned controller_directions(joypad_buttons_t buttons) {
    return (buttons.d_left ? 1 : 0) | (buttons.d_right ? 2 : 0) | (buttons.d_up ? 4 : 0) |
           (buttons.d_down ? 8 : 0);
}

static void controller_poll_aliases(unsigned port, joypad_inputs_t raw, joypad_buttons_t *held,
                                    joypad_buttons_t *edge) {
    KiN64PadFrame sample =
        ki_n64_pad_sample(&pad_latch[port], controller_directions(*held),
                          KI_N64_CONTROLLER_ATTACKS(*held), raw.stick_x, raw.stick_y, held->z);
    pad_frame[port] = sample;
    menu_attacks[port] = attack_buttons(*edge);
    /* Diagnostic chords inspect the physical D-pad and shoulder edges. */
    if (held->z) {
        return;
    }
    held->d_left = !!(sample.dirs & KI_N64_PAD_LEFT);
    held->d_right = !!(sample.dirs & KI_N64_PAD_RIGHT);
    held->d_up = !!(sample.dirs & KI_N64_PAD_UP);
    held->d_down = !!(sample.dirs & KI_N64_PAD_DOWN);
    edge->d_left = !!(sample.pressed_dirs & KI_N64_PAD_LEFT);
    edge->d_right = !!(sample.pressed_dirs & KI_N64_PAD_RIGHT);
    edge->d_up = !!(sample.pressed_dirs & KI_N64_PAD_UP);
    edge->d_down = !!(sample.pressed_dirs & KI_N64_PAD_DOWN);
}

static KiInput controller_input(unsigned port, joypad_buttons_t held) {
    if (held.z) {
        return (KiInput){0};
    }
    return (KiInput){
        .direction = (int)held.d_right - (int)held.d_left,
        .up = held.d_up,
        .down = held.d_down,
        .attacks = KI_N64_CONTROLLER_ATTACKS(held),
        .pressed_attacks = pad_frame[port].pressed_attacks & KI_N64_CONTROLLER_ATTACKS(held),
        .pressed_up = held.d_up && (pad_frame[port].pressed_dirs & KI_N64_PAD_UP),
    };
}

static unsigned controller_word(unsigned port, joypad_buttons_t held) {
    if (held.z) {
        return 0;
    }
    unsigned pressed = menu_attacks[port] & attack_buttons(held);
    return (pad_frame[port].pressed_dirs & controller_directions(held)) | (pressed << 4);
}
