#include "ki2_museum_effects.h"
#include "ki2_screen_flash.h"
#include <string.h>

static unsigned half(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

void ki2_museum_effects_reset(Ki2MuseumEffects *f) {
    memset(f, 0, sizeof *f);
    f->destruction.rate = 0xc800c8;
    f->destruction.left_limit = 260;
    f->destruction.right_limit = 820;
}

void ki2_museum_effects_tick(Ki2MuseumEffects *f) {
    f->draw_level = (uint8_t)f->destruction.trigger;
    f->draw_mode = (uint8_t)(f->destruction.trigger >> 8);
    f->destruction.trigger = ki2_screen_flash_advance(f->destruction.trigger);
}

int ki2_museum_effects_codec(Ki2MuseumEffects *f, uint8_t *out, const uint8_t *in) {
    if (!f || (!out && !in)) {
        return 0;
    }
    if (in) {
        f->destruction.rate = (uint32_t)half(in) | (uint32_t)half(in + 2) << 16;
        f->destruction.trigger = (uint16_t)half(in + 4);
        f->destruction.left_limit = (uint16_t)half(in + 6);
        f->destruction.right_limit = (uint16_t)half(in + 8);
        f->destruction.broken = in[10];
        f->draw_level = in[11];
        f->draw_mode = in[12];
        if (in[13] || in[14] || in[15]) {
            return 0;
        }
    }
    const Ki2SceneryDestruction *d = &f->destruction;
    if (d->rate != 0xc800c8 || d->right_limit != 820 || d->broken || f->draw_level > 28) {
        return 0;
    }
    if (d->left_limit == 260) {
        if (d->trigger || f->draw_level || f->draw_mode) {
            return 0;
        }
    } else if (d->left_limit || f->draw_mode != 1 ||
               d->trigger != (unsigned)(256 + (f->draw_level ? f->draw_level - 1 : 0))) {
        return 0;
    }
    if (out) {
        memset(out, 0, 16);
        const uint32_t rate = d->rate;
        for (unsigned i = 0; i < 4; ++i) {
            out[i] = (uint8_t)(rate >> (i * 8));
        }
        const unsigned h[3] = {d->trigger, d->left_limit, d->right_limit};
        for (unsigned i = 0; i < 3; ++i) {
            out[4 + i * 2] = (uint8_t)h[i];
            out[5 + i * 2] = (uint8_t)(h[i] >> 8);
        }
        out[10] = d->broken;
        out[11] = f->draw_level;
        out[12] = f->draw_mode;
    }
    return 1;
}
