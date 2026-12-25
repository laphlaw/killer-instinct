#include "core/render/hud.c"
#include "core/render/projection.h"
#include <string.h>
static unsigned host_character[2] = {0, 1};

void ki_host_hud_characters(unsigned p1, unsigned p2) {
    assert(p1 < sizeof(ki_hud_character_name) / sizeof(*ki_hud_character_name) &&
           p2 < sizeof(ki_hud_character_name) / sizeof(*ki_hud_character_name));
    host_character[0] = p1;
    host_character[1] = p2;
}

static const void *host_art;
static int host_bytes;

void *ki_asset_load(const char *path, int *size) {
    (void)path;
    void *p = malloc(host_bytes);
    memcpy(p, host_art, host_bytes);
    *size = host_bytes;
    return p;
}

void ki_host_hud_init(const void *data, int bytes) {
    host_art = data;
    host_bytes = bytes;
    ki_hud_init();
}

void ki_host_hud_draw(uint16_t *p, const uint32_t *a) {
    KiHudState s = {.tick = a[14], .timer = a[15], .timer_fraction = a[16], .timer_visible = 1};
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t *b = a + i * 7;
        s.players[i] = (KiHudPlayer){.character = host_character[i],
                                     .life_q8 = b[0],
                                     .display_q8 = b[1],
                                     .second_bar = b[2],
                                     .flash_tip = b[3],
                                     .danger_tip = b[4],
                                     .score = b[5]};
    }
    KiSurface f = {.buffer = p};
    ki_hud_draw(&f, &s);
}

int ki_host_project_y(int x, int elevation, int camera_x, int camera_y) {
    int32_t sx, sy;
    ki_projection_q16(x, elevation, camera_x, camera_y, &sx, &sy);
    return sy;
}

void ki_host_hud_name(uint16_t *p, unsigned character, int x, int y) {
    assert(character < sizeof(ki_hud_character_name) / sizeof(*ki_hud_character_name));
    sprite(p, ki_hud_character_name[character], x, y, 0);
}

void ki_host_hud_bar(uint16_t *p, const uint32_t *a, unsigned player, unsigned tick) {
    KiHudPlayer h = {.life_q8 = a[0],
                     .display_q8 = a[1],
                     .second_bar = a[2],
                     .flash_tip = a[3],
                     .danger_tip = a[4]};
    bar(p, &h, player, tick);
}
