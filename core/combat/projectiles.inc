/* Projectile scripts, shared-pool lifetime and Sabrewulf orbiting bats.
 * Private implementation included by ../combat.c; do not compile separately. */

/* 05430 clears every live attack belonging to this actor slot. */
static void projectile_clear_attacks(KiCombatRuntime *runtime, unsigned actor) {
    for (unsigned i = 0; i < 32; ++i) {
        if (runtime->attacks[i].owner == actor) {
            runtime->attacks[i].life = 0;
        }
    }
}

/* Original 053f4/06d90/045bc: projectiles use the same first-free actor
 * pool as blood and flashes. Their script clock is 256, not fighter 208. */
static void projectile_delete(KiCombatRuntime *runtime, KiEffectsState *effects, unsigned actor) {
    projectile_clear_attacks(runtime, actor);
    for (unsigned player = 0; player < 2; ++player) {
        KiGuardState *g = &runtime->guards[player];
        if (g->source == actor + 1 || g->held_source == actor + 1) {
            g->source = 0;
            g->selection = 0;
            g->ticks = 10;
        }
    }
    memset(&effects->actors[actor], 0, sizeof(KiEffect));
}

static void projectile_spawn(const KiCombatHooks *hooks, const KiSimulation *simulation,
                             unsigned player, uint32_t pc) {
    KiEffectsState *effects = hooks ? hooks->effects : NULL;
    if (!effects) {
        return;
    }
    unsigned actor = ki_effects_allocate(effects);
    KiEffect *effect = &effects->actors[actor];
    effect->type = 19;
    effect->owner = player;
    effect->character = simulation->fighters[player].character;
    effect->impulse = script_byte(player, pc + 2) * 256;
    effect->offset_y = script_byte(player, pc + 3);
    effect->script = script_byte(player, pc + 4);
    effect->speed = (int8_t)script_byte(player, pc + 5) * 16;
    effect->vy = script_byte(player, pc + 6) * 256;
    effect->variant = script_byte(player, pc + 7);
}

/* 02b38/05044: the character creates these on its own, without input. */
static void orbit_spawn(KiCombatRuntime *runtime, KiEffectsState *effects,
                        const KiSimulation *simulation, unsigned player) {
    unsigned ordinal = runtime->commands[player].orbit_count++;
    unsigned actor = ki_effects_allocate(effects);
    KiEffect *effect = &effects->actors[actor];
    effect->type = 18;
    effect->character = KI_CHARACTER_SABREWULF;
    effect->owner = player;
    effect->facing = 1;
    effect->kind = 20;
    effect->pc = 0x8806d53c;
    effect->orbit_radius = (uint16_t)orbit_geometry[ordinal][0];
    effect->orbit_delta = orbit_geometry[ordinal][1];
    effect->orbit_height = (uint16_t)orbit_geometry[ordinal][2];
    (void)simulation;
}

static int follow_orbit_target(int target, int current) {
    int d = (target - current) >> 4;
    return current + (d < -2048 ? -2048 : d > 2048 ? 2048 : d);
}

static void projectile_pair_axis(const KiSimulation *simulation, unsigned owner, bool retained,
                                 int16_t *x, int16_t *z) {
    const KiFighter *fighter = &simulation->fighters[owner];
    /* 04620–04644 copies actor74/78 at launch. Older flat-stage saves can
     * have an uninitialized axis until the fighter turns or walks. */
    if (ki_simulation_world_axes(simulation) ||
        (retained && (fighter->motion_axis_x || fighter->motion_axis_z))) {
        *x = retained ? fighter->motion_axis_x : simulation->axis_x;
        *z = retained ? fighter->motion_axis_z : simulation->axis_z;
    } else {
        *x = simulation->fighters[1].x_q8 >= simulation->fighters[0].x_q8 ? 256 : -256;
        *z = 0;
    }
    if (owner) {
        *x = -*x;
        *z = -*z;
    }
}

static void projectile_move(const KiSimulation *simulation, KiEffect *effect, unsigned amount) {
    if (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
        simulation->stage <= KI1_STAGE_SKY_PLATFORM) {
        /* 0842c/084a8: floor the original product before mirroring X/Z. */
        effect->x -= (int32_t)((-(int64_t)amount * effect->dx) >> 8);
        effect->z -= (int32_t)((-(int64_t)amount * effect->dz) >> 8);
    } else {
        effect->x += ((int)amount * effect->dx) >> 8;
        effect->z += ((int)amount * effect->dz) >> 8;
    }
}

/* 08474 advances height with the pre-clamp value, then retains capped VY. */
static void projectile_height(KiEffect *effect, int gravity, int limit) {
    int raw = effect->vy - gravity;
    effect->vy = raw < -limit ? -limit : raw > limit ? limit : raw;
    effect->y += raw;
    effect->gravity = gravity;
}

static void orbit_kinematics(KiCombatRuntime *runtime, KiEffectsState *effects,
                             KiSimulation *simulation, unsigned actor) {
    KiEffect *effect = &effects->actors[actor];
    const KiFighter *owner_fighter = &simulation->fighters[effect->owner];
    int target = effect->return_speed ? 0x400 : effect->orbit_height;
    if (effect->kind == 21) {
        /* 05104 tests the signed difference before the delay-slot byte
         * store truncates it. Zero expires even though the byte becomes 255. */
        int remaining = effect->select_ticks - 1;
        effect->select_ticks = (uint8_t)remaining;
        if (remaining > 0) {
            effect->y += (((int)effect->select_height * 256 - effect->y) >> 5);
            target = 0x1400;
            goto plane;
        }
        effect->kind = 20;
        effect->pc = 0x8806d53c;
        effect->timer = 0;
        projectile_clear_attacks(runtime, actor); /* 05144 */
    }
    effect->facing = 1;
    if (!effect->return_speed) {
        /* 05180 tests actor +2C bit 4. Ordinary jumps also leave the ground. */
        if ((runtime->players[effect->owner].flags & 0x10) &&
            owner_fighter->elevation_q8 >= 0x2000) {
            target += owner_fighter->elevation_q8;
        }
        if (effect->return_ticks) {
            target += 0x3000;
        }
        if (runtime->vitals[effect->owner].danger) {
            target -= 0x4000;
        }
    }
    projectile_height(effect, effect->y > target ? 96 : -96, 768);
    target = 0x800;
plane:
    if (effect->stretch_x != target) {
        int v = effect->stretch_x + 64;
        if (v > target) {
            v -= 128;
        }
        effect->stretch_x = effect->stretch_y = v;
    }
    /* 05230 signed SLT. A closer bat moves to position one. */
    ki_effects_order(effects, actor,
                     effect->scale > (int32_t)owner_fighter->projection_scale ? 1 : 30);
    if (effect->return_ticks) {
        --effect->return_ticks;
        if (effect->return_ticks >= 25) {
            if (effect->return_speed) {
                /* Return speed may be negative. Keep the original signed
                 * multiply before the projected world's mirror. */
                if (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                    simulation->stage <= KI1_STAGE_SKY_PLATFORM) {
                    effect->x -= (int32_t)((-(int64_t)effect->return_speed * effect->dx) >> 8);
                    effect->z -= (int32_t)((-(int64_t)effect->return_speed * effect->dz) >> 8);
                } else {
                    effect->x += (effect->return_speed * effect->dx) >> 8;
                    effect->z += (effect->return_speed * effect->dz) >> 8;
                }
                effect->saved_x = effect->x;
                effect->saved_z = effect->z;
            }
            goto height;
        }
        if (!effect->return_ticks) {
            effect->return_speed = 0;
        }
    }
    if (!effect->return_speed) {
        int16_t dx, dz;
        projectile_pair_axis(simulation, effect->owner, false, &dx, &dz);
        effect->saved_x = follow_orbit_target(
            owner_fighter->x_q8 + (effect->kind == 21 ? dx * 64 : 0), effect->saved_x);
        effect->saved_z = follow_orbit_target(
            68608 + owner_fighter->depth_q8 + (effect->kind == 21 ? dz * 64 : 0), effect->saved_z);
        effect->orbit_phase += effect->orbit_delta;
        int radius = effect->orbit_radius;
        if (effect->y >= 0xf100 ||
            (owner_fighter->airborne && owner_fighter->elevation_q8 >= 0x7000)) {
            radius += 0x5000;
        }
        if (effect->kind == 21) {
            radius = 0x400;
        }
        effect->orbit_radius_now += (radius - effect->orbit_radius_now) >> 3;
        unsigned phase = effect->orbit_phase >> 8;
        int a = orbit_cosine[phase & 63], b = orbit_cosine[(phase & 63) ^ 63];
        if (phase >= 192) {
            int old = a;
            a = b;
            b = -old;
        } else if (phase >= 128) {
            a = -a;
            b = -b;
        } else if (phase >= 64) {
            int old = a;
            a = -b;
            b = old;
        }
        effect->x = effect->saved_x + ((effect->orbit_radius_now * a) >> 8);
        effect->z = effect->saved_z + ((-effect->orbit_radius_now * b) >> 8);
    }
height:;
    /* 053ac/0877c: orbiting/selected bats sample the floor at their own
     * world position. The owner may stand on a different Castle Interior step. */
    int32_t ground = ki_simulation_ground_at(simulation, effect->x, effect->z, 0);
    if (effect->y < ground) {
        effect->y = ground;
    }
    effect->shadow_height = effect->y - ground;
}

/* Op 1: the actor field writes a projectile supports. False for others. */
KI_ALWAYS_INLINE bool projectile_field_store(KiEffect *effect, unsigned x, unsigned y) {
    if (x == 0x60) {
        effect->steering = y;
        effect->kind = 0;
    } else if (x == 0x8e) {
        effect->color = y;
    } else if (x == 0x34) {
        effect->group = y;
    } else if (x == 0x84) {
        /* 0682c stores a halfword. Glacius's missed shots stop
         * moving before switching to the dissipation group. */
        effect->speed = y;
    } else if (x == 0x94) {
        effect->glow = y;
    } else if (x == 0x8a) {
        effect->attack_class = y;
    } else if (x == 0xb8) {
        effect->combo_class = y;
    } else {
        return false;
    }
    return true;
}

/* Op 18: the original projectile byte stores. False for unsupported bytes. */
KI_ALWAYS_INLINE bool projectile_byte_store(KiEffect *effect, unsigned x, unsigned y) {
    switch (x) {
    case 0x59:
        /* Riptor ender shots58–60/104–106 store actor59=24:
         * the high byte of the horizontal scale at actor58. */
        effect->stretch_x = (effect->stretch_x & 255u) | (y << 8);
        break;
    case 0x5b:
        /* 06d30 SB: Riptor juggle87/97 enlarge the projectile's
         * vertical scale before allocating its attack polygon. */
        effect->stretch_y = (effect->stretch_y & 255u) | (y << 8);
        break;
    case 0x60:
        effect->steering = y;
        break;
    case 0x61:
        effect->kind = y;
        break;
    case 0x62:
        effect->style = y;
        break;
    case 0x63:
        effect->variant = y;
        break;
    case 0x10:
        effect->vy = (effect->vy & ~255) | y;
        break;
    case 0x11:
        effect->vy = (effect->vy & ~0xff00) | (y << 8);
        break; /* Riptor air flame69 writes the high velocity byte. */
    case 0x8c:
        if (y >= 67) {
            return false;
        }
        effect->palette = y + 1;
        break; /* Body palette; zero keeps the owner's default. */
    case 0x8e:
        effect->color = y;
        break;
    case 0x8a:
        effect->attack_class = y;
        break;
    case 0xb8:
        effect->combo_class = y;
        break;
    case 0xb4:
        effect->eligibility = y;
        break;
    case 0x2c:
        effect->flags = y;
        break;
    case 0x94:
        effect->glow = y;
        break;
    case 0x95:
        effect->render_flags = y;
        break;
    default:
        return false;
    }
    return true;
}

/* Op 8: threat radius, guard kind and notification lifetime for the target. */
KI_ALWAYS_INLINE void projectile_threat(KiCombatRuntime *runtime, const KiSimulation *simulation,
                                        const KiEffect *effect, unsigned actor, unsigned x,
                                        unsigned y) {
    int distance = (simulation->fighters[1 - effect->owner].x_q8 - effect->x) >> 8;
    unsigned radius = x == 255 ? 300 : x;
    if ((unsigned)(distance * distance) <= radius * radius) {
        KiGuardState *g = &runtime->guards[1 - effect->owner];
        g->source_air = effect->shadow_height != 0; /* 06abc..06acc snapshot. */
        g->source = g->held_source = actor + 1;
        g->kind = y & 15;
        g->ticks = ((y & 240) >> 1) + 10;
    }
}

/* Op 4: allocate an attack slot with the script's eight points. */
KI_ALWAYS_INLINE void projectile_attack(KiCombatRuntime *runtime, KiEffect *effect, unsigned actor,
                                        unsigned character, uint32_t a, unsigned x, unsigned y) {
    unsigned slot = 0;
    while (slot < 32 && runtime->attacks[slot].life) {
        ++slot;
    }
    if (slot < 32) {
        KiAttack *hit = &runtime->attacks[slot];
        *hit = (KiAttack){.owner = actor, .credit = effect->owner, .life = x, .type = y};
        for (unsigned j = 0; j < 8; ++j) {
            hit->points[j] = script_byte(character, a + 4 + j) + ((j & 1) ? 63 : 0);
        }
        effect->attack_slot = slot + 1;
        effect->attack_class = effect->combo_class;
    }
}

static void advance_projectile_script(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                      KiEffectsState *effects, KiSimulation *simulation,
                                      unsigned actor) {
    KiEffect *effect = &effects->actors[actor];
    unsigned character = effect->character;
    if (effect->timer >= 256) {
        effect->timer -= 256;
        return;
    }
    for (unsigned steps = 0; steps < 128; ++steps) {
        uint32_t a = effect->pc;
        if (a < script_base[character] || a >= script_base[character] + script_size[character]) {
            break;
        }
        unsigned owner_fighter = script_byte(character, a), op = script_byte(character, a + 1),
                 x = script_byte(character, a + 2), y = script_byte(character, a + 3);
        if (owner_fighter) {
            effect->frame = owner_fighter;
            effect->pc += 2;
            effect->timer = (effect->timer & 255) + op * 256 - 256;
            if (effect->timer >= 0) {
                return;
            }
            continue;
        }
        switch (op) {
        case 1:
            if (!projectile_field_store(effect, x, y)) {
                goto error;
            }
            effect->pc += 4;
            break;
        case 18: /* Original projectile byte stores. */
            if (!projectile_byte_store(effect, x, y)) {
                goto error;
            }
            effect->pc += 4;
            break;
        case 33:
            effect->glow = x;
            effect->pc += 4;
            break;
        case 34:
            effect->glow = 0;
            effect->pc += 2;
            break;
        case 7:
            effect->pc = script_word(character, ((a + 8) & ~3u) - 4);
            break;
        case 24:
        case 59: { /* Original shared actor branch: hit/block flags C0, not just hit80. */
            uint32_t next = (a + 8) & ~3u;
            unsigned mask = op == 24 ? 128 : 192;
            effect->pc = (effect->flags & mask) ? script_word(character, next - 4) : next;
            break;
        }
        case 8: {
            projectile_threat(runtime, simulation, effect, actor, x, y);
            effect->pc += 4;
            break;
        }
        case 4: {
            projectile_attack(runtime, effect, actor, character, a, x, y);
            effect->pc += 12;
            break;
        }
        case 45:
            emit_sound(runtime, hooks, simulation->tick, effect->character, effect->owner,
                       x | (y << 8), true, a);
            effect->pc += 4;
            break;
        case 37:
            /* A projectile can start a shake after fighter motion, before
             * projection. The rooftop camera samples it after collision. */
            if (hooks && hooks->raw_actors && hooks->raw_actors->stamp_actions &&
                !hooks->raw_actors->opening.pass && !hooks->raw_actors->opening.extra) {
                ki_simulation_shake_clocked(simulation, x, hooks->raw_actors->frame_clock);
            } else {
                ki_simulation_shake(simulation, x);
            }
            effect->pc += 4;
            break;
        case 20:
            projectile_delete(runtime, effects, actor);
            return;
        default:
            goto error;
        }
    }
error:
    ++effects->errors;
    projectile_delete(runtime, effects, actor);
}

void ki_combat_projectile_prepare(KiCombatRuntime *runtime, KiEffectsState *effects,
                                  const KiSimulation *simulation, unsigned actor) {
    KiEffect *effect = &effects->actors[actor];
    if (effect->type == 19) {
        if (effect->script >= action_counts[effect->character]) {
            ++effects->errors;
            projectile_delete(runtime, effects, actor);
            return;
        }
        const KiActionDef *d = &action_defs[effect->character][effect->script];
        const KiFighter *owner_fighter = &simulation->fighters[effect->owner];
        effect->type = 18;
        effect->pc = d->script;
        effect->group = d->group;
        effect->flags = d->flags;
        effect->attack_class = d->combo;
        effect->x = owner_fighter->x_q8;
        effect->z = 68608 + owner_fighter->depth_q8;
        effect->y = owner_fighter->elevation_q8 + effect->offset_y * 256;
        effect->facing = owner_fighter->facing;
        projectile_pair_axis(simulation, effect->owner, true, &effect->dx, &effect->dz);
        effect->glow = 0x60;
        effect->shadow_height = 0x4000;
    }
    /* 0464c..04688: resting/selected bats bypass the round byte. Every other
     * shot receives the ordinary hit continuation once6228 is at least32.
     * This precedes impact presentation as well as flight/contact processing. */
    if (effect->type == 18 && effect->kind != 20 && effect->kind != 21 &&
        (uint8_t)runtime->round_ticks >= 32) {
        effect->flags |= 192;
        effect->count = 1;
    }
}

/* 046dc–04704 and 0482c–04860: the flame stops running its script, releases
 * the owner's flame pose and fades in place. */
KI_ALWAYS_INLINE void projectile_flame_fade(KiCombatRuntime *runtime, KiEffectsState *effects,
                                            unsigned actor, KiEffect *effect) {
    if (!effect->count) {
        effect->count = 2;
    } else if (effect->count != 2) {
        runtime->players[effect->owner].script = 0x8806766c;
        effect->count = 2;
    }
    effect->flame_fade += 2;
    if (effect->flame_fade >= 31) {
        projectile_delete(runtime, effects, actor);
    }
}

/* Kind 22, a flying bat: accelerate and steer, or turn back to the orbit when
 * hit, after 45 ticks or off screen. False when it turns back this tick. */
KI_ALWAYS_INLINE bool projectile_bat_flight(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                            KiEffectsState *effects, KiSimulation *simulation,
                                            unsigned actor, KiEffect *effect) {
    bool returning = false;
    int return_speed = 0;
    if (effect->flags & 64) {
        returning = true;
        /* 0471c preserves the signed speed set by a projectile clash. */
        return_speed = effect->return_speed;
        effect->return_ticks = 40;
        if (!return_speed && (effect->flags & 128) && (uint8_t)runtime->round_ticks < 33) {
            /* 04748 shares A96C with the two-bat clash. Allocate before
             * 047D0 converts the flying bat back to an orbiting actor. */
            if (hooks && hooks->effect_bank) {
                ki_effects_bat_clash(effects, hooks->effect_bank, actor);
            }
            effect->return_ticks = 32;
        } else if (!return_speed) {
            return_speed = -1024;
        }
    } else {
        if (effect->speed + 16 <= effect->launch_limit) {
            effect->speed += 16;
        }
        projectile_pair_axis(simulation, effect->owner, false, &effect->dx, &effect->dz);
        if (effect->flight_ticks ||
            ((simulation->fighters[1 - effect->owner].screen_x - effect->sx / 65536.0f) *
                 (effect->facing) <
             0)) {
            if (++effect->flight_ticks == 45) {
                returning = true;
                effect->return_ticks = 40;
            }
        }
        /* 04888–048bc checks the previous projected position after C6 advances.
         * A flying owned bat returns through 04860/047c8, rather than deletion. */
        int margin = (48 * effect->scale) >> 12, sx = (effect->sx >> 16) + margin;
        if (sx < 0 || sx > 320 + 2 * margin) {
            returning = true;
            effect->return_ticks = 40;
        }
    }
    if (returning) {
        projectile_clear_attacks(runtime, actor);
        effect->kind = 20;
        effect->flags = 0;
        effect->return_speed = return_speed;
        effect->saved_x = effect->x;
        effect->saved_z = effect->z;
        effect->pc = 0x8806d53c;
        effect->timer = 0;
    } else {
        ki_effects_order(effects, actor, 1);
        advance_projectile_script(runtime, hooks, effects, simulation, actor);
        if (!effect->type) {
            return true;
        }
        projectile_move(simulation, effect, (uint16_t)effect->speed);
        int distance = effect->shadow_height - (int)effect->select_height * 256,
            gravity = distance < -768  ? -192
                      : distance > 768 ? 192
                                       : 0;
        if (!gravity) {
            effect->vy = 0;
        }
        projectile_height(effect, gravity, 640);
        /* 04a6c–04a94: flying bats retain Y below the surface; only
         * their relative shadow height clamps. This is not0877c. */
        int32_t ground = ki_simulation_ground_at(simulation, effect->x, effect->z, 0);
        effect->shadow_height = effect->y > ground ? effect->y - ground : 0;
        return true;
    }
    return false;
}

/* 04908–04980 checks the post-movement position on projected stages.
 * The launch impulse skips this check. The next tick owns the impact
 * continuation, so this update may still perform a projectile clash. */
KI_ALWAYS_INLINE void projectile_stage_edge(const KiSimulation *simulation, KiEffect *effect) {
    if (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
        simulation->stage <= KI1_STAGE_SKY_PLATFORM) {
        static const int32_t edge[] = {0x24200, 0x21200, 0x1a200, 0x12200};
        int32_t limit = edge[simulation->stage - KI1_STAGE_CASTLE_ROOFTOP];
        /* Both X limits are inclusive. Arcade Z includes only its lower
         * limit; the game's Z is the arcade's mirrored around 68608. */
        if (effect->x < -limit || effect->x > limit || effect->z <= 68608 - limit ||
            effect->z > 68608 + limit) {
            effect->flags |= 64;
        }
    }
}

/* 0842c's 32-bit fixed-point products retain the velocity word but wrap its
 * displacement to signed16 (air flame69 stores FB into byte11). Ordinary
 * falling shots impact the floor before contact (04a6c..04b5c). */
KI_ALWAYS_INLINE void projectile_fall(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                                      KiEffectsState *effects, KiSimulation *simulation,
                                      unsigned actor, KiEffect *effect, int32_t before_x,
                                      int32_t before_z) {
    /* 0842c's 32-bit fixed-point products retain the velocity word but wrap
     * its displacement to signed16 (air flame69 stores FB into byte11). */
    effect->vy -= effect->gravity;
    effect->y += (int16_t)effect->vy;
    int32_t ground = ki_simulation_ground_at(simulation, effect->x, effect->z,
                                             simulation->fighters[effect->owner].ground_q8);
    effect->shadow_height = effect->y - ground;
    if (effect->shadow_height < 0) {
        /* 04a6c..04b5c: ordinary falling shots impact the floor before contact. */
        if (effect->variant == 1) {
            /* 08500 reflects/halves the full stored word, with the original floor. */
            effect->y = ground;
            effect->vy = -effect->vy >> 1;
            if (effect->vy < 256) {
                effect->vy = -256;
            }
            effect->speed = (uint16_t)effect->speed >> 1;
            effect->shadow_height = 0;
        } else {
            emit_sound(runtime, hooks, simulation->tick, effect->character, effect->owner, 505,
                       true, 0x88004afc);
            if (effect->variant != 2) {
                emit_sound(runtime, hooks, simulation->tick, effect->character, effect->owner,
                           projectile_impact_commands[1], true, 0x88004b5c);
            }
            /* The default impact row at 34214 allows a particle burst on floor contact. */
            const bool ground_burst =
                (effect->character == KI_CHARACTER_RIPTOR && effect->script == 69) ||
                (effect->character == KI_CHARACTER_THUNDER && effect->script >= 38 &&
                 effect->script <= 40);
            if (effect->variant == 0 && ground_burst && hooks && hooks->projectile_ground_burst) {
                /* 04b18/04b1c give the burst one quarter of the shot's last
                 * horizontal step, rounded in arcade coordinates. */
                int dx = effect->x - before_x, dz = effect->z - before_z;
                bool mirrored = simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                                simulation->stage <= KI1_STAGE_SKY_PLATFORM;
                hooks->projectile_ground_burst(hooks->context, effect,
                                               mirrored ? -((-dx) >> 2) : dx >> 2,
                                               mirrored ? -((-dz) >> 2) : dz >> 2);
            }
            projectile_delete(runtime, effects, actor);
        }
    }
}

void ki_combat_projectile_tick(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                               KiEffectsState *effects, KiSimulation *simulation, unsigned actor) {
    ki_combat_projectile_prepare(runtime, effects, simulation, actor);
    KiEffect *effect = &effects->actors[actor];
    if (!effect->type) {
        return;
    }
    if (effect->kind == 11 &&
        (effect->count || (runtime->commands[effect->owner].previous_reaction & 0x10))) {
        projectile_flame_fade(runtime, effects, actor, effect);
        return;
    }
    if (effect->kind == 22 &&
        projectile_bat_flight(runtime, hooks, effects, simulation, actor, effect)) {
        return;
    }
    if (effect->kind == 20 || effect->kind == 21) {
        advance_projectile_script(runtime, hooks, effects, simulation, actor);
        if (effect->type) {
            orbit_kinematics(runtime, effects, simulation, actor);
        }
        return;
    }
    if ((effect->flags & 64) && effect->variant == 2) {
        /* 04c98–04cd0: the flame keeps its VM and clips at the victim's
         * previous projected X, on the side selected by its own facing. */
        unsigned boundary = (uint16_t)(int)simulation->fighters[1 - effect->owner].screen_x;
        effect->body_clip =
            effect->facing >= 0 ? (effect->body_clip & 65535u) | (boundary << 16) : boundary;
    }
    if ((effect->flags & 64) && effect->variant != 2) {
        /* 04d0c/04b24: supported projectiles use the default CD0 table34214.
         * Negative flags select its hit row, otherwise the blocked row. Variant1
         * bounces before this caller; variant2 and orbit paths also bypass it. */
        if (effect->variant != 1) {
            emit_sound(runtime, hooks, simulation->tick, effect->character, effect->owner,
                       projectile_impact_commands[(effect->flags & 128) ? 0 : 1], true, 0x88004b5c);
        }
        projectile_delete(runtime, effects, actor);
        return;
    }
    int margin = (48 * effect->scale) >> 12, sx = (effect->sx >> 16) + margin;
    if (sx < 0 || sx > 320 + 2 * margin) {
        projectile_delete(runtime, effects, actor);
        return;
    }
    ki_effects_order(effects, actor, 1);
    advance_projectile_script(runtime, hooks, effects, simulation, actor);
    if (!effect->type) {
        return;
    }
    unsigned impulse = (uint16_t)effect->impulse,
             amount = impulse ? impulse : (uint16_t)effect->speed;
    int32_t before_x = effect->x, before_z = effect->z;
    projectile_move(simulation, effect, amount);
    effect->impulse = 0;
    if (!impulse) {
        projectile_stage_edge(simulation, effect);
    }
    /* 049c8–04a0c: actor60 enables owner Up/Down gravity steering. */
    effect->gravity = effect->steering ? ((runtime->input.held[effect->owner] & 64)    ? -24
                                          : (runtime->input.held[effect->owner] & 128) ? 24
                                                                                       : 0)
                                       : 0;
    if (!impulse) {
        int dx = effect->x - before_x, dz = effect->z - before_z;
        projectile_fall(runtime, hooks, effects, simulation, actor, effect, before_x, before_z);
        /* 04bbc..04c84 runs after landing checks and before clashes. */
        if (effect->type == 18 && !effect->kind && hooks && hooks->projectile_trail) {
            hooks->projectile_trail(hooks->context, effect, dx, dz);
        }
    }
}

void ki_combat_orbit_reset_for_ready(KiCombatRuntime *runtime, KiEffectsState *effects) {
    /* The reset preview starts with mature bats. The arcade creates them
     * during the bout at 02b38, starting on clock zero. */
    for (unsigned i = 2; i < 32; ++i) {
        KiEffect *effect = &effects->actors[i];
        if (effect->type == 18 && effect->character == KI_CHARACTER_SABREWULF &&
            effect->kind == 20) {
            projectile_delete(runtime, effects, i);
            ki_effects_order(effects, i, i + 1);
        }
    }
    runtime->commands[0].orbit_count = runtime->commands[1].orbit_count = 0;
}

void ki_combat_orbit_bootstrap(KiCombatRuntime *runtime, KiEffectsState *effects,
                               KiSimulation *simulation) {
    for (unsigned tick = 0; tick < 222; ++tick) {
        for (unsigned player = 0; player < 2; ++player) {
            if (simulation->fighters[player].character == KI_CHARACTER_SABREWULF && !(tick & 31) &&
                runtime->commands[player].orbit_count < 3) {
                orbit_spawn(runtime, effects, simulation, player);
            }
        }
        for (unsigned i = 2; i < 32; ++i) {
            if (effects->actors[i].type == 18) {
                ki_combat_projectile_tick(runtime, NULL, effects, simulation, i);
                int32_t out[3];
                KiEffect *effect = &effects->actors[i];
                ki_effects_project_point(simulation, effect->x, effect->y, effect->z, out);
                effect->sx = out[0];
                effect->sy = out[1];
                effect->scale = out[2] >> 9;
            }
        }
    }
}

static KiFighter projectile_fighter(const KiEffect *effect) {
    return (KiFighter){.x_q8 = effect->x,
                       .depth_q8 = effect->z - 68608,
                       .elevation_q8 = effect->y,
                       .shadow_height_q8 = effect->shadow_height,
                       .velocity_y_q8 = effect->vy,
                       .velocity_x_q8 = ((int)(uint16_t)effect->speed * effect->dx) >> 8,
                       .facing = effect->facing,
                       .screen_x = effect->sx / 65536.0f,
                       .screen_x_q16 = effect->sx,
                       .screen_y = effect->sy / 65536.0f,
                       .gravity = effect->gravity};
}
