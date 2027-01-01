/* Headless check for a type 17 blood script seen in the shifted Tiger Shrine opening. */
#include "hit_effects_host.c"
#include <assert.h>
#include <stdio.h>

int main(int argc, char **argv) {
    static uint8_t bytes[KI_FX_BYTES];
    static uint16_t pixels[320 * 240];
    static KiEffectsState effects;
    KiSimulation simulation = {0};
    KiSurface surface = {.buffer = pixels};
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(bytes, 1, sizeof bytes, f) == sizeof bytes && !fclose(f));
    host_init(bytes);
    load_palettes();
    ki_effects_reset(&effects);
    KiEffect *e = &effects.actors[2];
    *e = (KiEffect){
        .type = 17, .group = 57, .sx = 160 << 16, .sy = 120 << 16, .scale = 4096, .facing = 1};
    for (unsigned frame = 1; frame <= 7; ++frame) {
        e->frame = frame;
        memset(pixels, 0, sizeof pixels);
        ki_hit_effects_draw_state(&surface, &simulation, &effects);
        assert(!ki_hit_effects_errors);
        unsigned lit = 0;
        for (unsigned i = 0; i < 320 * 240; ++i) {
            lit += pixels[i] != 0;
        }
        assert(lit);
    }
    /* 16D0 selects the first image for a freshly allocated blood
     * actor whose update slot already passed this tick. */
    static uint16_t first[320 * 240];
    e->group = 1;
    e->frame = 1;
    memset(pixels, 0, sizeof pixels);
    ki_hit_effects_draw_state(&surface, &simulation, &effects);
    memcpy(first, pixels, sizeof first);
    memset(pixels, 0, sizeof pixels);
    assert(memcmp(first, pixels, sizeof first));
    e->frame = 0;
    ki_hit_effects_draw_state(&surface, &simulation, &effects);
    assert(!e->frame && !ki_hit_effects_errors && !memcmp(first, pixels, sizeof first));
    e->group = 57;
    e->frame = 8;
    ki_hit_effects_draw_state(&surface, &simulation, &effects);
    assert(ki_hit_effects_errors == 1);
    puts("Blood group 57 drew all seven frames and rejected frame eight");
}
