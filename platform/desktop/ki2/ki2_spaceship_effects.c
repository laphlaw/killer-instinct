#include "ki2_spaceship_effects.h"
#include "ki2_screen_flash.h"
#include <string.h>
#include <assert.h>
static const int8_t pattern[] = {6, -6, 5, -5, 4, -4, 3, -3, 2, -2, 1, -1, 0, 0};

void ki2_spaceship_effects_camera_tick(Ki2SpaceshipEffects *f, uint32_t frame) {
    f->draw_active = f->impact.shake != 0;
    f->draw_shake = 0;
    if (!f->draw_active) {
        return;
    }
    unsigned index = f->impact.shake >> 8;
    assert((f->impact.shake & 255) == 4 && index < 13);
    f->draw_shake = pattern[index];
    if (!pattern[index] && !pattern[index + 1]) {
        f->impact.shake = 0;
    } else if (!(frame & 3)) {
        f->impact.shake = (uint16_t)(4 | ((index + 1) << 8));
    }
}

void ki2_spaceship_effects_flash_tick(Ki2SpaceshipEffects *f) {
    f->draw_level = (uint8_t)f->impact.trigger;
    f->impact.trigger = ki2_screen_flash_advance(f->impact.trigger);
}

int ki2_spaceship_effects_codec(Ki2SpaceshipEffects *f, uint8_t *out, const uint8_t *in) {
    if (!f || (!out && !in)) {
        return 0;
    }
    if (in) {
        f->impact.trigger = (uint16_t)(in[0] | in[1] << 8);
        f->impact.shake = (uint16_t)(in[2] | in[3] << 8);
        f->impact.broken = in[4];
        f->draw_level = in[5];
        f->draw_shake = (int8_t)in[6];
        f->draw_active = in[7];
        for (unsigned i = 8; i < 16; ++i) {
            if (in[i]) {
                return 0;
            }
        }
    }
    if (f->impact.broken > 1 || f->draw_level > 28 ||
        f->impact.trigger != (unsigned)(f->draw_level ? f->draw_level - 1 : 0) ||
        f->draw_active > 1 || f->draw_shake < -6 || f->draw_shake > 6) {
        return 0;
    }
    if (f->impact.shake && ((f->impact.shake & 255) != 4 || (f->impact.shake >> 8) > 12)) {
        return 0;
    }
    if (!f->draw_active && f->draw_shake) {
        return 0;
    }
    if (f->impact.shake) {
        unsigned index = f->impact.shake >> 8;
        if (f->draw_active) {
            if (f->draw_shake != pattern[index] &&
                (!index || f->draw_shake != pattern[index - 1])) {
                return 0;
            }
        } else if (f->impact.shake != 4 || f->draw_level != 28) {
            return 0;
        }
    } else if (f->draw_shake) {
        return 0;
    }
    if (!f->impact.broken &&
        (f->impact.trigger || f->impact.shake || f->draw_level || f->draw_active)) {
        return 0;
    }
    if (out) {
        memset(out, 0, 16);
        out[0] = (uint8_t)f->impact.trigger;
        out[1] = (uint8_t)(f->impact.trigger >> 8);
        out[2] = (uint8_t)f->impact.shake;
        out[3] = (uint8_t)(f->impact.shake >> 8);
        out[4] = f->impact.broken;
        out[5] = f->draw_level;
        out[6] = (uint8_t)f->draw_shake;
        out[7] = f->draw_active;
    }
    return 1;
}
