#include <stdio.h>
int ki_asset_open(const char *path);
int ki_asset_seek(int handle, int offset, int origin);
int ki_asset_read(void *data, int size, int count, int handle);
#ifdef KI_TEST_BGR_SURFACE
#define KI_SURFACE_BGR(s) 1
#endif
#include "core/render/fighters.c"
static unsigned host_character[2] = {0, 1};

void ki_host_compositor_characters(unsigned p1, unsigned p2) {
    assert(p1 < KI_FIGHTER_ASSET_CHARACTERS && p2 < KI_FIGHTER_ASSET_CHARACTERS);
    host_character[0] = p1;
    host_character[1] = p2;
}

void ki_host_compositor_cinematic(unsigned player, unsigned index) {
    assert(player < 2 && index <= 25);
    visual_cinematic[player] = index;
}

void ki_host_compositor_tint(uint16_t *pixels, unsigned level, unsigned mask) {
    KiSurface f = {pixels};
    KiFinishingState s = {.tint = level, .tint_target = 32, .tint_mask = mask};
    ki_fighters_tint(&f, &s, 0);
}

void ki_host_compositor_flash(uint16_t *pixels, unsigned level) {
    KiSurface f = {pixels};
    ki_fighters_flash(&f, level);
}

static const uint8_t *host_body, *host_effects;
static unsigned host_body_size, host_effect_size, host_position;

int ki_asset_open(const char *path) {
    (void)path;
    host_position = 0;
    return 1;
}

int ki_asset_seek(int handle, int offset, int origin) {
    (void)handle;
    assert(origin == SEEK_SET);
    host_position = offset;
    return offset;
}

int ki_asset_read(void *data, int size, int count, int handle) {
    (void)handle;
    unsigned n = size * count;
    assert(host_position + n <= host_body_size);
    memcpy(data, host_body + host_position, n);
    host_position += n;
    return count;
}

void *ki_asset_load(const char *path, int *size) {
    (void)path;
    uint8_t *p = malloc(host_effect_size);
    memcpy(p, host_effects, host_effect_size);
    *size = host_effect_size;
    return p;
}

void ki_host_compositor_init(const uint8_t *data, unsigned bytes, const uint8_t *fx,
                             unsigned fxbytes) {
    host_body = data;
    host_body_size = bytes;
    host_effects = fx;
    host_effect_size = fxbytes;
    ki_fighters_init();
}

void ki_host_compositor_draw(uint16_t *pixels, const int32_t *parameters) {
    KiSimulation sim = {0};
    for (unsigned p = 0; p < 2; ++p) {
        const int32_t *a = parameters + p * 8;
        sim.fighters[p] = (KiFighter){.character = host_character[p],
                                      .x_q8 = a[0],
                                      .screen_x = a[1] / 65536.0f,
                                      .screen_y = a[2] / 65536.0f,
                                      .screen_x_q16 = a[1],
                                      .screen_y_q16 = a[2],
                                      .facing = a[3],
                                      .shadow_height_q8 = a[7]};
        visual_group[p] = a[4];
        visual_frame[p] = a[5];
        visual_glow[p] = a[6];
    }
    KiSurface frame = {.buffer = pixels};
    ki_fighters_draw(&frame, &sim);
}

#include "core/render/projection.h"

int ki_host_project_y(int x, int elevation, int camera_x, int camera_y) {
    int32_t sx, sy;
    ki_projection_q16(x, elevation, camera_x, camera_y, &sx, &sy);
    return sy;
}

static KiSimulation layer_sim;

void ki_host_compositor_begin(uint16_t *pixels, const int32_t *parameters) {
    for (unsigned p = 0; p < 2; ++p) {
        const int32_t *a = parameters + p * 8;
        layer_sim.fighters[p] = (KiFighter){.character = host_character[p],
                                            .x_q8 = a[0],
                                            .screen_x = a[1] / 65536.0f,
                                            .screen_y = a[2] / 65536.0f,
                                            .screen_x_q16 = a[1],
                                            .screen_y_q16 = a[2],
                                            .facing = a[3],
                                            .shadow_height_q8 = a[7]};
        visual_group[p] = a[4];
        visual_frame[p] = a[5];
        visual_glow[p] = a[6];
    }
    KiSurface frame = {.buffer = pixels};
    ki_fighters_draw_begin(&frame, &layer_sim);
}

void ki_host_compositor_player(uint16_t *pixels, unsigned p) {
    KiSurface frame = {.buffer = pixels};
    ki_fighters_draw_player(&frame, &layer_sim, p);
}

void ki_host_compositor_scaled(uint16_t *pixels, const int32_t *a, unsigned shadow) {
    KiFighter f = {.character = host_character[1],
                   .x_q8 = a[0],
                   .screen_x = a[1] / 65536.0f,
                   .screen_y = a[2] / 65536.0f,
                   .screen_x_q16 = a[1],
                   .screen_y_q16 = a[2],
                   .facing = a[3],
                   .shadow_height_q8 = a[7],
                   .projection_scale = a[8],
                   .sprite_scale_x = a[9],
                   .sprite_scale_y = a[10],
                   .shadow_hidden = a[11]};
    visual_character[1] = f.character;
    visual_group[1] = a[4];
    visual_frame[1] = a[5];
    visual_glow[1] = a[6];
    prepare_frame(1);
    if (shadow) {
        if (!f.shadow_hidden) {
            KiSpriteFrame metadata = {.raw_bytes = frames[1].shadow_bytes, .reserved = 1};
            ki_shadow_draw(pixels, &f, &metadata, frames[1].raw);
        }
    } else {
        draw_fighter(pixels, &f, 1);
    }
}

void ki_host_compositor_clip(uint32_t clip) {
    visual_clip[1] = clip;
}

void ki_host_compositor_morph_palette(unsigned palette) {
    visual_palette[1] = palette;
}

void ki_host_compositor_morph(uint16_t *pixels, const int32_t *a, unsigned palette) {
    KiFighter f = {.character = host_character[1],
                   .x_q8 = a[0],
                   .screen_x_q16 = a[1],
                   .screen_y_q16 = a[2],
                   .facing = a[3],
                   .projection_scale = a[8],
                   .sprite_scale_x = a[9],
                   .sprite_scale_y = a[10]};
    layer_sim.fighters[1] = f;
    visual_character[1] = f.character;
    visual_group[1] = a[4];
    visual_frame[1] = a[5];
    visual_glow[1] = a[6];
    visual_palette[1] = palette;
    prepare_frame(1);
    KiSurface surface = {pixels};
    ki_fighters_draw_player(&surface, &layer_sim, 1);
}

void ki_host_compositor_body_copy(uint16_t *pixels, const int32_t *a, uint32_t clip) {
    visual_group[1] = a[4];
    KiEffect e = {.type = 30,
                  .owner = 1,
                  .character = host_character[1],
                  .sx = a[1],
                  .sy = a[2],
                  .facing = a[3],
                  .group = a[4],
                  .frame = a[5],
                  .glow = a[6],
                  .color = a[7],
                  .scale = a[8],
                  .stretch_x = a[9],
                  .stretch_y = a[10],
                  .body_clip = clip};
    KiSurface f = {pixels};
    ki_fighters_draw_projectile(&f, &e);
}

void ki_host_compositor_lava_pool(uint16_t *pixels, unsigned frame, int facing,
                                  unsigned render_flags, unsigned glow) {
    KiGame game = {0};
    game.simulation.fighters[0].character = KI_CHARACTER_CINDER;
    game.simulation.fighters[1].character = KI_CHARACTER_FULGORE;
    game.combat.finishing.groups[KI_CHARACTER_CINDER][151] = 9; /* Stream 8. */
    ki_fighters_present(&game);

    KiEffect pool = {.type = 30,
                     .owner = 1,
                     .character = KI_CHARACTER_CINDER,
                     .sx = 160 * 65536,
                     .sy = 215 * 65536,
                     .scale = 4096,
                     .facing = facing,
                     .group = 151,
                     .frame = frame,
                     .glow = glow,
                     .render_flags = render_flags};
    KiSurface surface = {pixels};
    ki_fighters_draw_projectile(&surface, &pool);
    ki_fighters_reset();
}

/* Exercise the same presentation and draw entry points as the app. */
static void host_compositor_special(uint16_t *pixels, const int32_t *a, unsigned flags,
                                    unsigned phase, unsigned shadow, unsigned cinematic) {
    KiGame game = {0};
    KiFighter *f = &game.simulation.fighters[1];
    *f = (KiFighter){.character = host_character[1],
                     .x_q8 = a[0],
                     .screen_x = a[1] / 65536.0f,
                     .screen_y = a[2] / 65536.0f,
                     .screen_x_q16 = a[1],
                     .screen_y_q16 = a[2],
                     .facing = a[3],
                     .projection_scale = a[8],
                     .sprite_scale_x = a[9],
                     .sprite_scale_y = a[10],
                     .shadow_height_q8 = a[7],
                     .shadow_hidden = a[11],
                     .action_visual = true,
                     .action_group = a[4],
                     .action_frame = a[5],
                     .action_glow = a[6]};
    if (cinematic) {
        game.combat.finishing.groups[f->character][a[4]] = cinematic;
    }
    game.combat.commands[1].render_flags = flags;
    game.combat.commands[1].glow_phase = phase;
    ki_fighters_present(&game);
    visual_character[1] = f->character;
    prepare_frame(1);
    KiSurface frame = {pixels};
    surface_bgr = KI_SURFACE_BGR(&frame);
    if (shadow) {
        if (!f->shadow_hidden && !(visual_render_flags[1] & 2)) {
            KiSpriteFrame metadata = {.raw_bytes = frames[1].shadow_bytes, .reserved = 1};
            ki_shadow_draw(pixels, f, &metadata, frames[1].raw);
        }
    } else {
        ki_fighters_draw_player(&frame, &game.simulation, 1);
    }
}

/* Captured winner uses the installed cinematic stream through the actual
 * presentation owner, including its ordinary separate additive layer. */
void ki_host_compositor_victory(uint16_t *pixels, const int32_t *a, unsigned flags, unsigned phase,
                                unsigned shadow) {
    host_compositor_special(pixels, a, flags, phase, shadow, 1);
}

void ki_host_compositor_special(uint16_t *pixels, const int32_t *a, unsigned flags, unsigned phase,
                                unsigned shadow) {
    host_compositor_special(pixels, a, flags, phase, shadow, 0);
}

void ki_host_compositor_special_effect(uint16_t *pixels, const int32_t *a, unsigned flags,
                                       unsigned color, uint32_t clip) {
    KiEffect e = {.type = 18,
                  .owner = 1,
                  .character = 7,
                  .sx = a[1],
                  .sy = a[2],
                  .facing = a[3],
                  .group = a[4],
                  .frame = a[5],
                  .glow = a[6],
                  .scale = a[8],
                  .stretch_x = a[9],
                  .stretch_y = a[10],
                  .render_flags = flags,
                  .color = color,
                  .body_clip = clip};
    KiSurface frame = {pixels};
    ki_fighters_draw_projectile(&frame, &e);
}

void ki_host_compositor_spinal_projectile(uint16_t *pixels, unsigned frame, int facing) {
    KiEffect e = {.type = 18,
                  .owner = 0,
                  .character = KI_CHARACTER_SPINAL,
                  .sx = 160 * 65536,
                  .sy = 180 * 65536,
                  .facing = facing,
                  .group = 88,
                  .frame = frame,
                  .glow = 88,
                  .color = 9,
                  .scale = 4096};
    KiSurface f = {pixels};
    ki_fighters_draw_projectile(&f, &e);
}

void ki_host_compositor_spinal_resource(uint16_t *pixels, unsigned frame, unsigned palette) {
    KiParticle p = {
        .type = 3, .resource_owner = 0, .phase = (frame - 1) * 4, .color = palette | 128};
    int32_t point[3] = {160 * 65536, 180 * 65536, 4096 << 9};
    KiSurface f = {pixels};
    ki_fighters_draw_resource(&f, &p, point);
}

void ki_host_compositor_danger(uint16_t *pixels, unsigned dialog) {
    KiSurface f = {pixels};
    KiFinishingState s = {0};
    ki_fighters_tint(&f, &s, dialog);
}

void ki_host_compositor_afterimage(uint16_t *pixels, const int32_t *a, unsigned character) {
    KiEffect e = {.type = 31,
                  .owner = 0,
                  .character = character,
                  .sx = a[0],
                  .sy = a[1],
                  .scale = a[2],
                  .group = a[3],
                  .frame = a[4],
                  .facing = a[5]};
    KiSurface f = {pixels};
    ki_fighters_draw_projectile(&f, &e);
}
