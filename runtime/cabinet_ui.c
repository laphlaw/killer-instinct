/* Draws cabinet title screens, coin and join prompts, and continue screens. */
#include "cabinet_ui.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "core/effects/hit_effects_render.h"

static const uint8_t *prompt_data;
static uint16_t prompt_palette[128];
static unsigned prompt_offsets[3];

static unsigned prompt_u32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static uint16_t title_pixels[320 * 240];
static bool title_ready;

int ki_cabinet_title_init(const void *data, size_t bytes) {
    title_ready = false;
    const uint8_t *p = data;
    if (!p || bytes < 23 || memcmp(p, "KICT", 4) || prompt_u32(p + 4) != 1 ||
        prompt_u32(p + 8) != bytes || prompt_u32(p + 12) != 16 ||
        (p[16] | (unsigned)p[17] << 8) != 320 || (p[18] | (unsigned)p[19] << 8) != 240) {
        return 0;
    }
    unsigned count = 0;
    for (size_t at = 20; at < bytes; at += 3) {
        if (bytes - at < 3) {
            return 0;
        }
        unsigned run = p[at] + 1, color = (unsigned)p[at + 1] << 8 | p[at + 2];
        if (run > 320 * 240 - count) {
            return 0;
        }
        for (unsigned i = 0; i < run; ++i) {
            title_pixels[count++] = (uint16_t)color;
        }
    }
    title_ready = count == 320 * 240;
    return title_ready;
}

int ki_cabinet_title_draw(KiSelection *s, uint16_t *pixels, unsigned blink, unsigned credits,
                          unsigned required_credits) {
    if (!title_ready) {
        return 0;
    }
    memcpy(pixels, title_pixels, sizeof title_pixels);
    /* Original23e50: full title still, font2 prompt at160,209;23208 credits. */
    if ((blink & 31) >= 13) {
        ki_selection_text(s, pixels, credits >= required_credits ? "PRESS START" : "INSERT COIN",
                          160, 209, 2, 0);
    }
    char count[3];
    snprintf(count, sizeof count, "%u", credits < 100 ? credits : 99);
    ki_selection_text(s, pixels, "CREDITS", 148, 220, 2, 0);
    ki_selection_text_left(s, pixels, count, 186, 221, 2, 0);
    return 1;
}

int ki_cabinet_home_title_draw(uint16_t *pixels) {
    if (!title_ready) {
        return 0;
    }
    memcpy(pixels, title_pixels, sizeof title_pixels);
    return 1;
}

int ki_cabinet_prompts_init(const void *data, size_t bytes) {
    const uint8_t *p = data;
    if (!p || bytes < 288 || memcmp(p, "KICP", 4) || prompt_u32(p + 4) != 1 ||
        prompt_u32(p + 8) != bytes || prompt_u32(p + 12) != 3) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned at = prompt_u32(p + 16 + 4 * i);
        if (at < 288 || at + 8 > bytes) {
            return 0;
        }
        prompt_offsets[i] = at;
    }
    for (unsigned i = 0; i < 128; ++i) {
        prompt_palette[i] = p[32 + 2 * i] | (unsigned)p[33 + 2 * i] << 8;
    }
    prompt_data = p;
    return 1;
}

static void cabinet_prompt_draw(uint16_t *pixels, unsigned blink, unsigned entry, int x, int y) {
    if (!prompt_data || (blink & 31) < 13) {
        return;
    }
    KiHitEffectVisual v = {.screen_x_q16 = x * 65536,
                           .screen_y_q16 = y * 65536,
                           .scale_x = 4096,
                           .scale_y = 4096,
                           .facing = 1};
    ki_hit_effect_draw_raw(pixels, &v, prompt_data + prompt_offsets[entry], prompt_palette);
}

void ki_cabinet_demo_draw(uint16_t *pixels, unsigned blink, unsigned credits) {
    cabinet_prompt_draw(pixels, blink, credits ? 0 : 1, 160, 30);
}

void ki_cabinet_join_draw(uint16_t *pixels, unsigned blink, unsigned side) {
    cabinet_prompt_draw(pixels, blink, 0, side ? 271 : 62, 20);
}

static void continue_prompt_draw(KiSelection *selection, uint16_t *pixels, int counter,
                                 const char *prompt, int accumulator, int x, bool versus) {
    /* Original286bc..288b4 uses the smaller heading in the two-player layout. */
    ki_selection_text(selection, pixels, "CONTINUE", x, versus ? 35 : 25, versus ? 1 : 0, 0);
    if (counter >= 0 && counter < 10) {
        char digit[] = {(char)('0' + counter), 0};
        ki_selection_text_left(selection, pixels, digit, x - 4, 70, 1, 0);
    }
    if (((unsigned)accumulator & 31) >= 13) {
        ki_selection_text(selection, pixels, prompt, x, 115, 2, 0);
    }
}

void ki_cabinet_continue_draw(KiSelection *selection, uint16_t *pixels, int counter,
                              unsigned credits, unsigned required_credits, unsigned freeplay,
                              int accumulator) {
    continue_prompt_draw(selection, pixels, counter,
                         freeplay || credits >= required_credits ? "PRESS START" : "INSERT COIN",
                         accumulator, 160, false);
    /* Original23208 clips the displayed whole-credit count to99. Fractional
     * coin display is operator-controlled and outside this whole-credit host. */
    char count[3];
    snprintf(count, sizeof count, "%u", credits < 100 ? credits : 99);
    ki_selection_text(selection, pixels, "CREDITS", 148, 95, 2, 0);
    ki_selection_text_left(selection, pixels, count, 186, 96, 2, 0);
}

int ki_cabinet_continue_counter(unsigned ticks) {
    unsigned elapsed = ticks <= 154 ? 0 : 1 + (ticks - 155) / 90;
    return 9 - (int)(elapsed < 10 ? elapsed : 9);
}

void ki_cabinet_home_continue_draw(KiSelection *selection, uint16_t *pixels, unsigned ticks) {
    continue_prompt_draw(selection, pixels, ki_cabinet_continue_counter(ticks), "PRESS START",
                         (int)ticks - 1, 160, false);
}

void ki_cabinet_versus_continue_draw(KiSelection *selection, uint16_t *pixels, unsigned ticks,
                                     unsigned loser) {
    int x = loser ? 240 : 80;
    continue_prompt_draw(selection, pixels, ki_cabinet_continue_counter(ticks), "PRESS START",
                         (int)ticks - 1, x, true);
    ki_selection_text(selection, pixels, loser ? "2P" : "1P", x, 95, 2, 0);
}

void ki_cabinet_game_over_draw(KiSelection *selection, uint16_t *pixels) {
    /* Original288c8..28964 with single-human mode/f510=1. */
    ki_selection_text(selection, pixels, "GAME OVER", 160, 25, 0, 0);
}
