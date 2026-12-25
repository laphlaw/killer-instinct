/* Save, load and hash of KiGame. The fields and their order are listed in
 * state_fields.inc; this file walks them and checks that a loaded state is
 * consistent before accepting it. */

#include "core/game/game.h"
#include "core/generated/fighter_stream_data.h"
#include "core/stages.h"
#include <string.h>
#include <limits.h>
#include <float.h>
#include <math.h>
_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24,
               "State requires binary32");
_Static_assert(sizeof(unsigned) == 4 && sizeof(int) == 4, "State requires 32-bit integers");

/* All scalars occupy four little-endian bytes. Narrow integers and booleans
 * are range-checked on load; padding and native endian order never enter it. */
enum { STATE_VERSION = 72, TIMEOUT_STATE_VERSION = 73, DEFEAT_RETRY_STATE_VERSION = 74 };

typedef struct {
    uint8_t *out;
    const uint8_t *in;
    size_t at, size;
    bool ok;
    unsigned version;
} Codec;

static uint32_t scalar(Codec *c, uint32_t value) {
    if (c->at + 4 > c->size) {
        c->ok = false;
        return value;
    }
    if (c->in) {
        const uint8_t *p = c->in + c->at;
        value = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    } else if (c->out) {
        for (unsigned i = 0; i < 4; ++i) {
            c->out[c->at + i] = value >> (i * 8);
        }
    }
    c->at += 4;
    return value;
}

static int32_t signed_value(uint32_t u) {
    int32_t s;
    memcpy(&s, &u, 4);
    return s;
}

#define U(x)                                                                                       \
    do {                                                                                           \
        uint32_t n = scalar(c, (uint32_t)(x));                                                     \
        if (c->in)                                                                                 \
            (x) = n;                                                                               \
    } while (0)
#define I(x)                                                                                       \
    do {                                                                                           \
        uint32_t n = scalar(c, (uint32_t)(x));                                                     \
        if (c->in)                                                                                 \
            (x) = signed_value(n);                                                                 \
    } while (0)
#define NARROW(x, lo, hi)                                                                          \
    do {                                                                                           \
        int32_t n = signed_value(scalar(c, (uint32_t)(x)));                                        \
        if (c->in) {                                                                               \
            if (n < (lo) || n > (hi))                                                              \
                c->ok = false;                                                                     \
            else                                                                                   \
                (x) = n;                                                                           \
        }                                                                                          \
    } while (0)
#define U16(x) NARROW(x, 0, UINT16_MAX)
#define U8(x) NARROW(x, 0, UINT8_MAX)
#define I16(x) NARROW(x, INT16_MIN, INT16_MAX)
#define I8(x) NARROW(x, INT8_MIN, INT8_MAX)
#define B(x) NARROW(x, 0, 1)
#define E(x) NARROW(x, KI_ANIM_IDLE, KI_ANIM_LANDING)
#define F(x)                                                                                       \
    do {                                                                                           \
        uint32_t n;                                                                                \
        memcpy(&n, &(x), 4);                                                                       \
        n = scalar(c, n);                                                                          \
        if (c->in) {                                                                               \
            memcpy(&(x), &n, 4);                                                                   \
            if (!isfinite(x))                                                                      \
                c->ok = false;                                                                     \
        }                                                                                          \
    } while (0)
#include "core/game/state_fields.inc"

static uint32_t digest(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static size_t payload_size(void) {
    KiGame zero = {0};
    Codec c = {.size = SIZE_MAX, .ok = true};
    visit_KiGame(&c, &zero);
    return c.at;
}

size_t ki_game_save(const KiGame *g, void *out, size_t capacity) {
    size_t size = payload_size() + 16;
    if (!out) {
        return size;
    }
    if (capacity < size) {
        return 0;
    }
    unsigned version = g->combat.result_mode ? TIMEOUT_STATE_VERSION : STATE_VERSION;
    if (g->combat.defeat_retries) {
        version = DEFEAT_RETRY_STATE_VERSION;
    }
    Codec c = {.out = out, .size = size, .ok = true, .version = version};
    scalar(&c, 0x5347494b);
    scalar(&c, version);
    scalar(&c, (uint32_t)size);
    scalar(&c, 0);
    /* The encoder never writes through g; only the decoder's c.in branch does. */
    visit_KiGame(&c, (KiGame *)g);
    uint32_t hash = digest((uint8_t *)out + 16, size - 16);
    c.at = 12;
    scalar(&c, hash);
    return c.ok ? size : 0;
}

/* The stage, its fall scene and the shared axes. */
static bool stage_valid(const KiGame *g) {
    if (g->simulation.stage > KI1_STAGE_INDUSTRIAL_WAREHOUSE &&
        g->simulation.stage != KI1_STAGE_COLISEUM) {
        return false;
    }
    if (g->simulation.stage_fall_player > 1 || g->simulation.stage_fall_eligible > 2) {
        return false;
    }
    const KiProjectedFallScene *fall = &g->simulation.stage_fall_scene;
    if (fall->initialized > 1 || fall->disabled > 1 || fall->sounded > 1 || fall->shake > 40 ||
        fall->phase < 0 || fall->phase > 5 || fall->scroll < -1200 || fall->scroll > 240 ||
        fall->actor_y < 0 || fall->actor_y > 660 || fall->overlay_clock < 0 ||
        fall->overlay_clock > 120 || fall->draw_scroll < 0 || fall->draw_scroll > 240 ||
        fall->draw_shake < -3200 || fall->draw_shake > 3840 || fall->draw_y < -240 ||
        fall->draw_y > 360 || fall->draw_overlay_frame < 0 || fall->draw_overlay_frame > 30 ||
        fall->draw_background > 1 || fall->draw_body > 1 || fall->draw_overlay > 1) {
        return false;
    }
    if ((g->simulation.stage_fall_ticks || g->simulation.stage_fall_eligible || fall->disabled) &&
        !ki_projected_fall_parameters(g->simulation.stage)) {
        return false;
    }
    if (fall->initialized && (!fall->disabled || !g->simulation.stage_fall_ticks)) {
        return false;
    }
    if ((fall->draw_background && fall->draw_scroll) ||
        (!fall->draw_background && fall->draw_shake)) {
        return false;
    }
    if (g->simulation.axis_x < -256 || g->simulation.axis_x > 256 || g->simulation.axis_z < -256 ||
        g->simulation.axis_z > 256) {
        return false;
    }
    if (g->simulation.stage_shake < -128 || g->simulation.stage_shake > 127) {
        return false;
    }
    return true;
}

/* The projected rooftop and sky scenes. */
static bool projected_scenes_valid(const KiGame *g) {
    if (g->projected_scene.initialized > 1 ||
        (g->simulation.stage == KI1_STAGE_SKY_PLATFORM && !g->projected_scene.initialized)) {
        return false;
    }
    if (g->projected_scene.initialized) {
        for (unsigned i = 0; i < KI_SKY_PLATFORM_POINTS; ++i) {
            for (unsigned j = 0; j < 3; ++j) {
                if (fabsf(g->projected_scene.world[i][j]) > 1024.0f) {
                    return false;
                }
            }
            if (g->projected_scene.projected[i][2] < 0 ||
                g->projected_scene.projected[i][2] > 144500000) {
                return false;
            }
        }
    }
    if (g->projected_scene8.initialized > 1 ||
        (g->simulation.stage == KI1_STAGE_DESERT_ROOFTOP && !g->projected_scene8.initialized)) {
        return false;
    }
    if (g->projected_scene8.initialized && !ki_projected_scene8_valid(&g->projected_scene8, 1)) {
        return false;
    }
    if (g->projected_scene7.initialized > 1 ||
        (g->simulation.stage == KI1_STAGE_CHICAGO_ROOFTOP && !g->projected_scene7.initialized)) {
        return false;
    }
    if (g->projected_scene7.initialized && !ki_projected_scene7_valid(&g->projected_scene7, 1)) {
        return false;
    }
    if (g->projected_scene7.feedback_tick > g->simulation.tick) {
        return false;
    }
    if (g->projected_scene6.initialized > 1 ||
        (g->simulation.stage == KI1_STAGE_CASTLE_ROOFTOP && !g->projected_scene6.initialized)) {
        return false;
    }
    if (g->projected_scene6.initialized && !ki_projected_scene6_valid(&g->projected_scene6, 1)) {
        return false;
    }
    if (!ki_projected_flash_valid(&g->projected_flash)) {
        return false;
    }
    return true;
}

/* Projected and stage cameras. */
static bool cameras_valid(const KiGame *g) {
    if (g->simulation.stage == KI1_STAGE_CASTLE_ROOFTOP) {
        const KiProjectedMotion *m = &g->simulation.projected_motion;
        const int32_t angles[] = {m->yaw_base, m->yaw_delta, m->pitch_base, m->pitch_delta};
        for (unsigned i = 0; i < 4; ++i) {
            if (angles[i] < -411774 || angles[i] > 411774) {
                return false;
            }
        }
    }
    {
        const KiProjectedMotion *m = &g->simulation.projected_motion;
        if (m->sky_phase < 0 || m->sky_phase >= 50 || m->wobble_phase < 0 ||
            m->wobble_phase >= 128) {
            return false;
        }
        if (g->simulation.stage == KI1_STAGE_CASTLE_ROOFTOP ||
            g->simulation.stage == KI1_STAGE_CHICAGO_ROOFTOP ||
            g->simulation.stage == KI1_STAGE_DESERT_ROOFTOP ||
            g->simulation.stage == KI1_STAGE_SKY_PLATFORM) {
            const int32_t *q = m->camera.value;
            if (q[12] != 31 || m->saved_count != 31 || q[3] <= 0 || q[7] <= 0 || q[8] <= 0 ||
                q[4] < 0 || q[4] > 411774 || q[5] < 0 || q[5] > 411774 ||
                (m->heading_bias != 0 && m->heading_bias != 180) || m->heading < 0 ||
                m->heading >= 360) {
                return false;
            }
            const int32_t *a = g->simulation.projected_actor_camera.value;
            if (a[12] != 31 || a[3] <= 0 || a[7] <= 0 || a[8] <= 0) {
                return false;
            }
        }
    }
    if (g->simulation.stage == KI1_STAGE_CANYON || g->simulation.stage == KI1_STAGE_COLISEUM) {
        const int32_t *q = g->simulation.stage_camera.camera.value;
        if ((uint16_t)q[12] != 45 || q[3] <= 0 || q[7] <= 0 || q[8] <= 0) {
            return false;
        }
        if (g->simulation.stage == KI1_STAGE_COLISEUM) {
            for (unsigned p = 0; p < 2; ++p) {
                if (g->simulation.fighters[p].ground_q8 != 1) {
                    return false;
                }
            }
        }
    }
    return true;
}

/* The canyon and layered backgrounds. */
static bool backgrounds_valid(const KiGame *g) {
    if (g->canyon_scene.initialized > 1) {
        return false;
    }
    if (g->canyon_scene.initialized) {
        const KiCanyonGeometry *z = &g->canyon_scene.geometry;
        if (z->flat_height > 1) {
            return false;
        }
        for (unsigned i = 0; i < 4; ++i) {
            const int32_t *q = z->actor[i].value;
            if (q[KI_CG_POINT] != (int32_t)i * 2 || q[KI_CG_ORBIT] < 0 || q[KI_CG_ORBIT] >= 256 ||
                q[KI_CG_BOB] < 0 || q[KI_CG_BOB] >= 256 || q[KI_CG_FLIGHT] < 0 ||
                q[KI_CG_FLIGHT] > 1 || q[KI_CG_FLAP] < 0 || q[KI_CG_FLAP] >= 20 ||
                q[KI_CG_SCALE_SHIFT] < 0 || q[KI_CG_SCALE_SHIFT] > 31) {
                return false;
            }
        }
    }
    if (g->layered_scene.initialized > 1) {
        return false;
    }
    if (g->layered_scene.initialized) {
        const KiLayeredScene *z = &g->layered_scene;
        if (!z->sky_count || z->sky_count > 140 || !z->sky_cadence || z->sky_cadence > 255 ||
            z->view.sky_frame < 0 || (unsigned)z->view.sky_frame >= z->sky_count ||
            z->view.sky_phase < 0 || (unsigned)z->view.sky_phase >= z->sky_cadence) {
            return false;
        }
        for (unsigned i = 0; i < 6; ++i) {
            if (z->clouds[i].phase < 0 || z->clouds[i].phase >= 48 || z->draw_clouds[i].phase < 0 ||
                z->draw_clouds[i].phase >= 48) {
                return false;
            }
        }
    }
    return true;
}

/* Match-wide combat state. */
static bool combat_valid(const KiGame *g) {
    if (g->combat.last_attack_slot > 32) {
        return false;
    }
    if (g->combat.cpu_mask > 3 || g->combat.boss_death_player > 1 ||
        g->combat.boss_death_kind > 1) {
        return false;
    }
    if (g->combat.finishing.scene.player > 1 || g->combat.finishing.scene.phase > 250) {
        return false;
    }
    if (g->combat.finishing.flash > 31 || g->combat.finishing.flash_draw > 31) {
        return false;
    }
    for (unsigned ch = 0; ch < KI_CHARACTER_COUNT; ++ch) {
        for (unsigned i = 0; i < 200; ++i) {
            unsigned index = g->combat.finishing.groups[ch][i];
            if (index > 25 || (index && (!ki_cinematics[ch][index - 1].body.body_rle ||
                                         ki_cinematics[ch][index - 1].group != i))) {
                return false;
            }
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        if (g->combat.finishing.cinematic[p].index >= 25 ||
            g->combat.finishing.cinematic[p].first > 1) {
            return false;
        }
    }
    for (unsigned i = 0; i < 32; ++i) {
        if (g->combat.attacks[i].owner > 31 || g->combat.attacks[i].credit > 1) {
            return false;
        }
    }
    if (g->combat.input.cursor >= 256 || g->combat.input.count > 256) {
        return false;
    }
    return true;
}

/* Each player's commands, guards and fighter. */
static bool fighters_valid(const KiGame *g) {
    for (unsigned p = 0; p < 2; ++p) {
        const KiActorCommands *q = &g->combat.commands[p];
        unsigned character = g->simulation.fighters[p].character;
        if (character >= KI_CHARACTER_COUNT ||
            g->simulation.prior_fighters[p].character >= KI_CHARACTER_COUNT ||
            g->hud.players[p].character >= KI_CHARACTER_COUNT) {
            return false;
        }
        if (!q->body_palette || !(q->body_palette & 127) || (q->body_palette & 127) >= 67) {
            return false;
        }
        /* 03554 starts the +BF action for the AI as well as for morphs. Check
         * the action against the current character's table, without needing
         * a saved Spinal morph. */
        if (q->queued_action >= ki_combat_action_count(character)) {
            return false;
        }
        if (q->morph_character) {
            if (q->morph_character != 3 || g->hud.players[p].character != KI_CHARACTER_SPINAL ||
                !q->morph_palette || q->morph_palette >= 67 || !(q->body_palette & 128)) {
                return false;
            }
        } else if (q->morph_palette || (q->body_palette & 128) ||
                   g->hud.players[p].character != character) {
            return false;
        }
        if (g->animation[p].idle_variant >=
            (g->simulation.fighters[p].character == KI_CHARACTER_CINDER      ? 3u
             : g->simulation.fighters[p].character == KI_CHARACTER_SABREWULF ? 2u
                                                                             : 4u)) {
            return false;
        }
        if (g->combat.commands[p].attack_slot > 32) {
            return false;
        }
        if (g->combat.commands[p].combo_score_base > 0xffffff || g->combat.commands[p].stun > 250) {
            return false;
        }
        if (g->combat.finish_committed > 255) {
            return false;
        }
        if (g->combat.guards[p].source > 32 || g->combat.guards[p].held_source > 32 ||
            g->combat.guards[p].guard_class > 7) {
            return false;
        }
        if (g->previous_held[p] > 1023 || g->animation[p].idle_variant >= 4) {
            return false;
        }
        if (g->simulation.fighters[p].facing != 1 && g->simulation.fighters[p].facing != -1) {
            return false;
        }
    }
    return true;
}

/* The announcer, particles and effect actors. */
static bool effects_valid(const KiGame *g) {
    if (g->combat.announcer.ultra_mode > 2 || g->combat.announcer.music_flags > 15) {
        return false;
    }
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *p = &g->effects.particles[i];
        if (p->type > 3) {
            return false;
        }
        if (p->type == 2 && (p->color != 2 || p->life > 19 || p->phase > 19)) {
            return false;
        }
        if (p->type == 3 && (p->resource_owner >= 2 || (p->resource_index & 127) > 5 ||
                             !(p->resource_index & 127) || p->phase >= 64)) {
            return false;
        }
    }
    uint32_t seen = 0;
    for (unsigned i = 0; i < 32; ++i) {
        unsigned slot = g->effects.order[i];
        if (slot >= 32 || (seen & (1u << slot))) {
            return false;
        }
        seen |= 1u << slot;
        const KiEffect *e = &g->effects.actors[i];
        if (e->type == 18 || e->type == 19 || e->type == 30) {
            if (e->owner >= 2 || e->character >= KI_CHARACTER_COUNT ||
                e->script >= ki_combat_action_count(e->character) || e->attack_slot > 32 ||
                ((e->type == 18 || e->type == 19) && e->palette > 67)) {
                return false;
            }
        } else if (e->type == 31) {
            if (e->owner >= 2 || e->character >= KI_CHARACTER_COUNT || e->group >= 200 ||
                e->timer < 21 || e->timer > 31 || e->palette > 67 || e->script || e->glow ||
                e->stretch_x || e->stretch_y || (e->facing != 1 && e->facing != -1)) {
                return false;
            }
        } else if (e->type == 32) {
            if (e->owner >= 2 || e->character >= KI_CHARACTER_COUNT || e->group >= 200 ||
                e->kind > 25 || e->frame > 255 || e->palette > 255 || (e->palette & 127) > 67 ||
                e->script || e->glow || e->stretch_x || e->stretch_y || e->gravity ||
                e->rate != 0x01000100u || (e->facing != 1 && e->facing != -1)) {
                return false;
            }
            if (e->kind && ki_cinematics[e->character][e->kind - 1].group != e->group) {
                return false;
            }
        } else if (e->type == 22) {
            if (e->owner || e->character != KI_CHARACTER_GLACIUS || e->color != 10 ||
                e->glow != 96 || (e->script != 0 && e->script != 10 && e->script != 11)) {
                return false;
            }
        } else if (e->type == 16) {
            if (e->victim >= 2 || e->script > 255) {
                return false;
            }
        } /* Source pending20 is a raw byte, before checked birth. */
        else if (e->type && (e->victim >= (e->type == 17 ? 32u : 2u) ||
                             (e->script >= 32 && !((e->type == 20 || e->type == 21) &&
                                                   e->script == KI_EFFECT_LARGE_FLASH_SCRIPT)))) {
            return false;
        }
    }
    return true;
}

bool ki_game_load(KiGame *g, const void *data, size_t size) {
    if (!data || size != payload_size() + 16) {
        return false;
    }
    Codec c = {.in = data, .size = size, .ok = true};
    if (scalar(&c, 0) != 0x5347494b) {
        return false;
    }
    c.version = scalar(&c, 0);
    if ((c.version < STATE_VERSION || c.version > DEFEAT_RETRY_STATE_VERSION) ||
        scalar(&c, 0) != size) {
        return false;
    }
    if (scalar(&c, 0) != digest((const uint8_t *)data + 16, size - 16)) {
        return false;
    }
    KiGame next = {0};
    visit_KiGame(&c, &next);
    if (!c.ok || c.at != size) {
        return false;
    }
    if (!stage_valid(&next) || !projected_scenes_valid(&next) || !cameras_valid(&next) ||
        !backgrounds_valid(&next) || !combat_valid(&next) || !fighters_valid(&next) ||
        !effects_valid(&next)) {
        return false;
    }
    *g = next;
    return true;
}

uint32_t ki_game_hash(const KiGame *g) {
    uint8_t data[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(g, data, sizeof(data));
    return n ? digest(data, n) : 0;
}

uint32_t ki_game_hash_without_chicago_rooftop_feedback(const KiGame *game) {
    if (game->simulation.stage != KI1_STAGE_CHICAGO_ROOFTOP) {
        return ki_game_hash(game);
    }
    KiGame copy = *game;
    KiProjectedScene7 *scene = &copy.projected_scene7;
    memset(scene->feedback, 0, sizeof scene->feedback);
    memset(scene->draw_feedback, 0, sizeof scene->draw_feedback);
    scene->feedback_installed = scene->draw_feedback_installed = scene->feedback_tick = 0;
    return ki_game_hash(&copy);
}
