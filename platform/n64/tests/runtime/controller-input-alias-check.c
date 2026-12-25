/* Exercise the playable controller mapping with host-supplied pad samples. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    unsigned a, b, z, start, d_left, d_right, d_up, d_down, c_left, c_right, c_up, c_down, l, r;
} joypad_buttons_t;

typedef struct {
    joypad_buttons_t btn;
    int8_t stick_x, stick_y;
} joypad_inputs_t;

#include "platform/n64/src/runtime/controller_input.h"

static void reset(void) {
    memset(pad_latch, 0, sizeof pad_latch);
    memset(pad_frame, 0, sizeof pad_frame);
}

static KiInput poll(unsigned port, joypad_buttons_t h, joypad_buttons_t e, int x, int y) {
    controller_poll_aliases(port, (joypad_inputs_t){h, x, y}, &h, &e);
    return controller_input(port, h);
}

int main(void) {
    reset();
    KiInput p = poll(0, (joypad_buttons_t){.l = 1}, (joypad_buttons_t){.l = 1}, 0, 0);
    assert(p.attacks == 4 && p.pressed_attacks == 4);
    p = poll(0, (joypad_buttons_t){.l = 1, .c_up = 1}, (joypad_buttons_t){.c_up = 1}, 0, 0);
    assert(p.attacks == 4 && !p.pressed_attacks);
    p = poll(0, (joypad_buttons_t){.c_up = 1}, (joypad_buttons_t){0}, 0, 0);
    assert(p.attacks == 4 && !p.pressed_attacks);
    (void)poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 0, 0);
    p = poll(0, (joypad_buttons_t){.c_up = 1}, (joypad_buttons_t){.c_up = 1}, 0, 0);
    assert(p.pressed_attacks == 4);
    reset();
    p = poll(1, (joypad_buttons_t){.r = 1}, (joypad_buttons_t){.r = 1}, 0, 0);
    assert(p.attacks == 32 && p.pressed_attacks == 32);
    p = poll(1, (joypad_buttons_t){.r = 1, .c_right = 1}, (joypad_buttons_t){.c_right = 1}, 0, 0);
    assert(p.attacks == 32 && !p.pressed_attacks);
    reset();
    p = poll(0, (joypad_buttons_t){.a = 1, .b = 1, .c_left = 1, .c_down = 1, .l = 1, .r = 1},
             (joypad_buttons_t){0}, 0, 0);
    assert(p.attacks == 63 && p.pressed_attacks == 63);
    reset();
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 31, 31);
    assert(!p.direction && !p.up);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 32, 32);
    assert(p.direction == 1 && p.up && p.pressed_up);
    assert(pad_frame[0].pressed_dirs == 6);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 21, 21);
    assert(p.direction == 1 && p.up && !p.pressed_up && !pad_frame[0].pressed_dirs);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 20, 20);
    assert(!p.direction && !p.up);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 21, 21);
    assert(!p.direction && !p.up);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, -32, -32);
    assert(p.direction == -1 && p.down && pad_frame[0].pressed_dirs == 9);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, -21, -21);
    assert(p.direction == -1 && p.down && !pad_frame[0].pressed_dirs);
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, -20, -20);
    assert(!p.direction && !p.down);
    reset();
    p = poll(0, (joypad_buttons_t){.d_right = 1}, (joypad_buttons_t){.d_right = 1}, -80, 80);
    assert(p.direction == 1 && p.up && p.pressed_up);
    p = poll(0, (joypad_buttons_t){.d_right = 1, .d_up = 1}, (joypad_buttons_t){.d_up = 1}, -80,
             80);
    assert(p.direction == 1 && p.up && !p.pressed_up); /* Same logical up: one edge. */
    reset();
    joypad_buttons_t h = {.z = 1, .l = 1, .r = 1, .d_left = 1}, e = {.l = 1, .r = 1, .d_left = 1};
    controller_poll_aliases(0, (joypad_inputs_t){h, 80, 80}, &h, &e);
    p = controller_input(0, h);
    assert(!p.direction && !p.attacks && !p.up && !p.pressed_up);
    assert(h.d_left && !h.d_right && !h.d_up && e.l && e.r);
    assert(controller_word(0, h) == 0);
    reset();
    h = (joypad_buttons_t){0};
    e = (joypad_buttons_t){0};
    controller_poll_aliases(0, (joypad_inputs_t){h, 0, 80}, &h, &e);
    assert(h.d_up && e.d_up && controller_word(0, h) == 4);
    controller_poll_aliases(0, (joypad_inputs_t){{0}, 0, 80}, &h, &e);
    assert(!e.d_up && controller_word(0, h) == 0);
    reset();
    p = poll(0, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 80, 80);
    assert(p.direction == 1 && p.up);
    p = poll(1, (joypad_buttons_t){0}, (joypad_buttons_t){0}, 0, 0);
    assert(!p.direction && !p.up);
    /* Root clears held input while options consume it: no alias or analog leak. */
    assert(controller_word(0, (joypad_buttons_t){0}) == 0);
    p = controller_input(0, (joypad_buttons_t){0});
    assert(!p.attacks && !p.pressed_attacks && !p.pressed_up);
    return 0;
}
