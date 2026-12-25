#include "core/effects/effects.c"
#include "core/effects/hit_effects.c"
KiVitalState ki_vitals[2];

void *ki_asset_load(const char *p, int *n) {
    (void)p;
    (void)n;
    return 0;
}

void ki_fighters_draw_begin(KiSurface *f, const KiSimulation *s) {
    (void)f;
    (void)s;
}

void ki_fighters_draw_player(KiSurface *f, const KiSimulation *s, unsigned p) {
    (void)f;
    (void)s;
    (void)p;
}

void ki_fighters_draw_end(KiSurface *f) {
    (void)f;
}

void ki_fighters_draw_projectile(KiSurface *f, const KiEffect *e) {
    (void)f;
    (void)e;
}

void ki_fighters_draw_resource(KiSurface *f, const KiParticle *p, const int32_t point[3]) {
    (void)f;
    (void)p;
    (void)point;
}

void host_init(uint8_t *p) {
    bank = p;
    ki_hit_effects_reset();
}

static void import_effect(KiEffect *e, const uint8_t *r) {
    memset(e, 0, sizeof(*e));
    e->type = r[0];
    e->x = (int32_t)le32(r + 4);
    e->z = (int32_t)le32(r + 8);
    e->y = (int32_t)le32(r + 12);
    e->vy = (int32_t)le32(r + 16);
    e->frame = r[20];
    e->timer = (int32_t)le32(r + 24);
    e->group = r[28];
    e->pc = le32(r + 32) - 0x8805e310;
    e->script = r[32];
    e->facing = (int8_t)r[36] < 0 ? -1 : 1;
    e->gravity = (int32_t)le32(r + 60);
    e->sx = (int32_t)le32(r + 104);
    e->sy = (int32_t)le32(r + 108);
    e->scale = le32(r + 112);
    e->dx = (int16_t)ki_fx_le16(r + 124);
    e->impulse = ki_fx_le16(r + 126);
    e->dz = (int16_t)ki_fx_le16(r + 128);
    e->speed = ki_fx_le16(r + 132);
    e->palette = r[140];
    e->victim = (le32(r + 56) - 0x8808bc00) / 256;
}

void host_step(const uint8_t *r, const int32_t *params, int32_t *out) {
    ki_hit_effects_reset();
    KiEffect *e = &legacy_effects.actors[3];
    import_effect(e, r);
    KiSimulation s = {.camera_x_q8 = params[0], .camera_y_q8 = params[1]};
    s.fighters[e->victim & 1].screen_x = params[2] / 65536.0f;
    ki_hit_effects_begin_tick(&s);
    ki_hit_effects_tick(&s);
    int v[] = {e->type,       e->x,       e->z,
               e->y,          e->vy,      e->frame,
               e->timer,      e->group,   e->pc + 0x8805e310,
               e->facing * 2, e->gravity, e->sx,
               e->sy,         e->scale,   e->speed};
    memcpy(out, v, sizeof(v));
}

static unsigned spawn_characters[2] = {0, 1};

void host_characters(unsigned a, unsigned b) {
    spawn_characters[0] = a;
    spawn_characters[1] = b;
}

void host_spawn(const uint8_t *response, const int32_t *params, int32_t *out) {
    ki_hit_effects_reset();
    KiSimulation s = {0};
    for (unsigned p = 0; p < 2; ++p) {
        s.fighters[p].character = spawn_characters[p];
        s.fighters[p].x_q8 = params[p * 3];
        s.fighters[p].elevation_q8 = params[p * 3 + 1];
        s.fighters[p].facing = params[p * 3 + 2];
    }
    ki_hit_effects_spawn(&s, params[6], 1 - params[6], response, false);
    for (unsigned i = 2; i < 4; ++i) {
        KiEffect *e = &legacy_effects.actors[i];
        int32_t v[] = {e->type,     e->x,         e->z,         e->y,
                       e->vy,       e->dx,        e->dz,        e->speed,
                       e->impulse,  e->script,    e->count,     e->spread_speed,
                       e->spread_y, e->angle_min, e->angle_max, e->offset_x,
                       e->offset_y, e->palette,   e->victim,    e->facing * 2};
        memcpy(out + (i - 2) * 20, v, sizeof(v));
    }
}

void host_emit(const uint8_t *r, const int32_t *params, int32_t *out) {
    ki_hit_effects_reset();
    KiEffect *e = &legacy_effects.actors[2];
    import_effect(e, r);
    e->type = 16;
    e->victim = r[57];
    e->offset_x = (int8_t)r[4];
    e->offset_y = r[8];
    e->count = r[56];
    e->spread_speed = r[116];
    e->spread_y = r[117];
    e->angle_min = r[118];
    e->angle_max = r[119];
    KiSimulation s = {.camera_x_q8 = params[0], .camera_y_q8 = params[1]};
    for (unsigned p = 0; p < 2; ++p) {
        s.fighters[p].x_q8 = params[2 + p * 4];
        s.fighters[p].elevation_q8 = params[3 + p * 4];
        s.fighters[p].facing = params[4 + p * 4];
        s.fighters[p].screen_x = params[5 + p * 4] / 65536.0f;
    }
    emit_with_random(&legacy_effects, bank, 2, &s, params[10], params[11], params[12]);
    e = &legacy_effects.actors[3];
    int32_t v[] = {e->x,  e->z,     e->y,      e->vy,      e->dx,
                   e->dz, e->speed, e->script, e->palette, e->victim};
    memcpy(out, v, sizeof(v));
}
