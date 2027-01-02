/* Original integer polygon tests, attack eligibility and hit/block/damage resolution.
 * Private implementation included by ../combat.c; do not compile separately. */

/* 17588–176a0 selects the sign of the rooftop launch turn from the preceding
 * camera sample. The source averages the projected actor coordinates and
 * compares a quantized angle with the retained camera heading. */
static unsigned roof_turn_angle(const KiSimulation *simulation) {
    int32_t x = 0, z = 0;
    for (unsigned player = 0; player < 2; ++player) {
        const KiFighter *fighter = &simulation->prior_fighters[player];
        x += (int32_t)lrintf(-(float)fighter->x_q8 * 0.0000152f * 65536.0f);
        z += (int32_t)lrintf((float)fighter->depth_q8 * 0.0000152f * 65536.0f);
    }
    x >>= 1;
    z >>= 1;
    if (!x || !z) {
        return 16;
    }

    const unsigned ratio = ((unsigned)abs(z) << 2) / (unsigned)abs(x);
    int32_t angle = ratio < 2 ? 0 : ratio < 8 ? 51472 : 102944;
    if (x < 0) {
        angle = 205887 + (z < 0 ? angle : -angle);
    } else if (z < 0) {
        angle = 411774 - angle;
    }
    int32_t difference = angle - simulation->projected_motion.heading;
    if (difference < -205886) {
        difference += 411774;
    } else if (difference >= 205888) {
        difference -= 411774;
    }
    return difference < 0 ? 240 : 16;
}

static int divide_mips(int n, int d) {
    return d ? n / d : n >= 0 ? -1 : 1;
}

static int int_min(int a, int b) {
    return a < b ? a : b;
}

static int int_max(int a, int b) {
    return a > b ? a : b;
}

static int edges_intersect(int ax, int ay, int bx, int by, int cx, int cy, int dx, int dy) {
    if (int_max(ay, by) < int_min(cy, dy) || int_max(cy, dy) < int_min(ay, by)) {
        return 0;
    }
    if (int_max(ax, bx) < int_min(cx, dx) || int_max(cx, dx) < int_min(ax, bx)) {
        return 0;
    }
    int ma = divide_mips((ay - by) * 256, ax - bx), ba = divide_mips(ax * by - ay * bx, ax - bx);
    int mb = divide_mips((cy - dy) * 256, cx - dx), bb = divide_mips(cx * dy - cy * dx, cx - dx);
    int x = divide_mips((ba - bb) * 256, mb - ma);
    return x >= int_max(int_min(ax, bx), int_min(cx, dx)) &&
           x <= int_min(int_max(ax, bx), int_max(cx, dx));
}

int ki_combat_polygons_intersect(const int16_t a[8], const int16_t b[8]) {
    /* 0x88008fd8..0x880091dc: integer line equations and inclusive edge tests. */
    for (unsigned i = 0; i < 4; i++) {
        for (unsigned j = 0; j < 4; j++) {
            unsigned k = (i + 1) % 4, l = (j + 1) % 4;
            if (edges_intersect(a[i * 2], a[i * 2 + 1], a[k * 2], a[k * 2 + 1], b[j * 2],
                                b[j * 2 + 1], b[l * 2], b[l * 2 + 1])) {
                return 1;
            }
        }
    }
    return 0;
}

static const int16_t *fighter_hurt_polygon(const KiCombatRuntime *runtime, unsigned player,
                                           const KiFighter *fighter) {
    const KiCombatState *state = &runtime->players[player];
    unsigned which = state->hurt                         ? state->hurt - 1
                     : fighter->crouching                ? 1
                     : fighter->shadow_height_q8 >= 2049 ? 2
                                                         : 0;
    return hurt_points[fighter->character][which < hurt_counts[fighter->character] ? which : 0];
}

static int attack_contacts_victim(const KiCombatRuntime *runtime, const KiSimulation *simulation,
                                  const KiAttack *hit, const KiFighter *attacker_fighter,
                                  const KiActorCommands *attacker_commands, uint8_t *response,
                                  const KiCombatWorkHooks *work) {
    unsigned victim = 1 - hit->credit;
    const KiFighter *victim_fighter = &simulation->fighters[victim];
    const KiActorCommands *defender_commands = &runtime->commands[victim];
    if ((!response && !runtime->breaker_force && !attacker_commands->attack_class) ||
        runtime->vitals[victim].defeated || runtime->players[victim].reaction == 37) {
        return 0;
    }
    /* 08D98 can bypass geometry. 09220 clears the pair before the
     * breaker and class checks, even if no damage is applied. */
    if (!hit->life && hit->owner < 2 && response &&
        (runtime->breaker_force || runtime->announcer.ultra_mode == 1 || runtime->finishing.type)) {
        response[0] = response[1] = 0;
        if (!runtime->breaker_force && !attacker_commands->attack_class) {
            return 0;
        }
    }
    if (!hit->life && hit->owner < 2 && runtime->breaker_force) {
        return 1;
    }
    /* 08d78: the final allocation tick may skip geometry, never eligibility. */
    if (!hit->life && hit->owner < 2 &&
        (runtime->announcer.ultra_mode == 1 || runtime->finishing.type)) {
        const KiAttack *other = defender_commands->attack_slot
                                    ? &runtime->attacks[defender_commands->attack_slot - 1]
                                    : NULL;
        if (attacker_commands->priority &&
            attacker_commands->priority == defender_commands->priority &&
            attacker_commands->attack_class == defender_commands->attack_class && other &&
            other->owner == victim &&
            (other->life || defender_commands->attack_slot == runtime->last_attack_slot) &&
            defender_commands->action_tick < attacker_commands->action_tick) {
            return 0;
        }
        return hit_eligibility[attacker_commands->attack_class * 20u + defender_commands->attack] !=
               0;
    }
    /* 08da4..08e28: round both world axes before the squared range check,
     * then round sqrt.s for polygon separation. Projected native X/Z mirror
     * the arcade axes; polygon orientation instead uses the projected X. */
    int32_t delta_x = victim_fighter->x_q8 - attacker_fighter->x_q8;
    int32_t delta_z = victim_fighter->depth_q8 - attacker_fighter->depth_q8;
    if (simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
        simulation->stage <= KI1_STAGE_SKY_PLATFORM) {
        delta_x = -delta_x;
        delta_z = -delta_z;
    }
    int dx = (delta_x + 128) >> 8, dz = (delta_z + 128) >> 8;
    int64_t square = (int64_t)dx * dx + (int64_t)dz * dz;
    if (square > 0x9000) {
        return 0;
    }
    int distance = (int)lrintf(sqrtf((float)square));
    int orient = victim_fighter->screen_x_q16 > attacker_fighter->screen_x_q16 ? 1 : -1;
    const KiAttack *other = defender_commands->attack_slot
                                ? &runtime->attacks[defender_commands->attack_slot - 1]
                                : NULL;
    bool same = attacker_commands->attack_class == defender_commands->attack_class;
    bool tied =
        attacker_commands->priority && attacker_commands->priority == defender_commands->priority;
    bool owned = other && other->owner == victim;
    /* Equal nonzero AA and classes protect the earlier action, even when the
     * defender's box was consumed earlier in this same pool traversal. */
    bool aa_pool = tied && same && owned &&
                   (other->life || defender_commands->attack_slot == runtime->last_attack_slot);
    int16_t attack_polygon[8], victim_polygons[16];
    const int16_t *hurt_polygon = fighter_hurt_polygon(runtime, victim, victim_fighter);
    /* 08f3c skips the defender's attack polygon for type18 attackers.
     * A club swing can reflect a projectile only on a valid body contact. */
    bool box =
        hit->owner < 2 && owned && other->life && simulation->separation_distance_q8 / 256 < 157;
    for (unsigned i = 0; i < 4; i++) {
        attack_polygon[2 * i] = (int8_t)hit->points[2 * i] * attacker_fighter->facing * orient;
        attack_polygon[2 * i + 1] =
            (attacker_fighter->elevation_q8 >> 8) - ((int8_t)hit->points[2 * i + 1] - 63);
        victim_polygons[2 * i] = distance + hurt_polygon[2 * i] * victim_fighter->facing * orient;
        victim_polygons[2 * i + 1] = (victim_fighter->elevation_q8 >> 8) - hurt_polygon[2 * i + 1];
        if (box) {
            victim_polygons[8 + 2 * i] =
                distance + (int8_t)other->points[2 * i] * victim_fighter->facing * orient;
            int y = (int)other->points[2 * i + 1] - 63;
            y &= 255;
            if (y >= 65) {
                y -= 256;
            }
            victim_polygons[9 + 2 * i] = (victim_fighter->elevation_q8 >> 8) - y;
        }
    }

    enum {
        TJ_ULTRA_LAUNCHER = 101,
        RIPTOR_LAUNCHER_EXTENSION = 24,
        THUNDER_MP_JUGGLE_FINISH = 83,
        JAGO_JUGGLE_EXTENSION = 4,
        EYEDOL_HEADBUTT = 24
    };

    /* Lower the launcher's two bottom vertices for grounded Riptor so the hit
     * can connect before the preceding reaction gives way to KO invulnerability. */
    if ((runtime->bug_fixes & KI_BUG_FIX_TJ_ULTRA_RIPTOR) && hit->type == TJ_ULTRA_LAUNCHER &&
        hit->owner < 2 && runtime->announcer.ultra_mode == 1 &&
        attacker_fighter->character == KI_CHARACTER_COMBO &&
        victim_fighter->character == KI_CHARACTER_RIPTOR && !victim_fighter->airborne) {
        attack_polygon[1] -= RIPTOR_LAUNCHER_EXTENSION;
        attack_polygon[3] -= RIPTOR_LAUNCHER_EXTENSION;
    }
    /* Jago's airborne hurtbox starts just above the ender's last swing. */
    if ((runtime->bug_fixes & KI_BUG_FIX_THUNDER_JUGGLE_JAGO) &&
        hit->type == THUNDER_MP_JUGGLE_FINISH && hit->owner < 2 &&
        attacker_fighter->character == KI_CHARACTER_THUNDER &&
        victim_fighter->character == KI_CHARACTER_JAGO && victim_fighter->airborne) {
        attack_polygon[1] += JAGO_JUGGLE_EXTENSION;
        attack_polygon[7] += JAGO_JUGGLE_EXTENSION;
    }
    /* In v1.5d body push leaves standing Fulgore 66 units away on the first
     * active tick. The Headbutt's front edge connects only up to 65. */
    if ((runtime->bug_fixes & KI_BUG_FIX_EYEDOL_HEADBUTT) && hit->type == EYEDOL_HEADBUTT &&
        hit->owner < 2 && !runtime->announcer.ultra_mode &&
        attacker_fighter->character == KI_CHARACTER_EYEDOL && attacker_fighter->facing == orient &&
        hurt_polygon == hurt_points[KI_CHARACTER_FULGORE][0]) {
        ++attack_polygon[0];
        ++attack_polygon[2];
    }
    if (work && work->polygons) {
        unsigned index = attacker_commands->attack_class * 20u + defender_commands->attack;
        bool eligible = !tied && attacker_commands->attack_class &&
                        index < sizeof hit_eligibility && hit_eligibility[index];
        work->polygons(work->context, orient, attacker_fighter->facing, eligible, box,
                       attacker_commands, defender_commands, attack_polygon, victim_polygons);
    }
    /* Original traversal nests body then attack edges inside each attacking
     * edge. Filtering must preserve that order; a whole-polygon early return
     * would skip a later eligible attack-box intersection. */
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < (box ? 8u : 4u); ++j) {
            unsigned k = (i + 1) & 3, l = (j & 4) | ((j + 1) & 3);
            if (!edges_intersect(attack_polygon[i * 2], attack_polygon[i * 2 + 1],
                                 attack_polygon[k * 2], attack_polygon[k * 2 + 1],
                                 victim_polygons[j * 2], victim_polygons[j * 2 + 1],
                                 victim_polygons[l * 2], victim_polygons[l * 2 + 1])) {
                continue;
            }
            if (response) {
                response[0] = response[1] = 0;
            }
            if (!runtime->breaker_force && !attacker_commands->attack_class) {
                return 0;
            }
            if (runtime->breaker_force) {
                return 1;
            }
            if (aa_pool && defender_commands->action_tick < attacker_commands->action_tick) {
                return 0;
            }
            unsigned column = defender_commands->attack;
            if (j >= 4) {
                if (!tied && same) {
                    if (attacker_commands->action_tick < defender_commands->action_tick) {
                        continue;
                    }
                    if (attacker_commands->action_tick == defender_commands->action_tick &&
                        ((simulation->tick + 221) & 1) != (1 - victim)) {
                        continue;
                    }
                }
                /* Equal AA but unequal classes/no live owned pool retains C0. */
                if (!tied || aa_pool) {
                    column = defender_commands->attack_class;
                }
            }
            if (hit_eligibility[attacker_commands->attack_class * 20u + column]) {
                return 1;
            }
        }
    }
    return 0;
}

/* One contact as apply_hit resolves it. The fields from response on are the
 * decisions that later parts of the routine read. */
typedef struct {
    KiCombatRuntime *runtime;
    const KiCombatHooks *hooks;
    KiSimulation *simulation;
    unsigned attacker, victim, hit_type, character;
    KiEffect *projectile;
    KiFighter *attacker_fighter, *victim_fighter;
    const unsigned char *response, *visual;
    bool absorbed, absorb_response, overflow_hit, protected_hit, blocked, high, exhausted_air_hit,
        knockdown_reaction;
    unsigned hit_count, reaction;
} KiHit;

/* 09548–095c8: BA and signed response13 qualify absorption before guard.
 * BB<5 grants a resource and suppresses life processing; overflow with F5
 * set instead takes the ordinary hit and selects Spinal's special recovery. */
KI_ALWAYS_INLINE void hit_absorb(KiHit *h) {
    KiActorCommands *shield = &h->runtime->commands[h->victim];
    if (shield->absorb_enabled && (int8_t)h->response[19] < 0) {
        unsigned count = (unsigned)shield->charge_count + 1;
        if (count < 6) {
            shield->charge_count = count;
            shield->absorb_overflow = 0;
            h->absorbed = h->absorb_response = true;
            if (h->hooks && h->hooks->effects) {
                ki_effects_resource_spawn(h->hooks->effects, h->simulation, h->victim, count);
            }
            emit_sound(h->runtime, h->hooks, h->simulation->tick, h->victim_fighter->character,
                       h->victim, 0x12d, true, 0x880095b4);
        } else if (shield->absorb_overflow) {
            shield->absorb_overflow = 255;
            h->overflow_hit = true; /* 09594 bypasses both guard tests. */
        } else {
            h->absorbed = h->absorb_response = true;
        }
    }
}

/* A guard or an absorption replaces the response with a synthesized one. */
KI_ALWAYS_INLINE void hit_guard(KiHit *h, uint8_t blocked_response[32]) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned victim = h->victim;
    KiEffect *projectile = h->projectile;
    const unsigned char *response = h->response;
    unsigned kind = response[19] & 63;
    h->protected_hit = runtime->reaction_ticks[victim] != 0;
    bool blocked =
        !h->overflow_hit && !h->absorbed && !h->protected_hit &&
        (runtime->players[victim].flags & 8) && runtime->guards[victim].active &&
        ((kind == 1 && h->attacker_fighter->velocity_y_q8 >= 128) ||
         (kind < 4 && block_eligibility[kind * 8 + runtime->guards[victim].guard_class]));
    /* 095CC forces a synthesized guard before ordinary eligibility.
     * Overflow bypasses that test but still meets the later 09834 test. */
    blocked = blocked || h->absorbed || (!h->overflow_hit && h->protected_hit);
    if (blocked) {
        runtime->jump_gate[victim] = 12; /* 0967C, before synthetic response. */
        runtime->commands[h->attacker].hit_action =
            0; /* 0x88009668: synthesized response preserves guard, no blood. */
        blocked_response[0] = 255;
        blocked_response[1] = response[30];
        blocked_response[3] = response[3];
        blocked_response[4] = response[31];
        blocked_response[18] = 20;
        blocked_response[24] = response[24] & 15;
        blocked_response[25] = response[25];
        blocked_response[26] = response[26];
        /* 096e4–09704: type18 variant2 retains the status selector on
         * guard, so Cinder's flame still emits fire from the blocking victim. */
        if (projectile && projectile->variant == 2) {
            blocked_response[29] = response[29];
        }
        response = blocked_response;
        h->visual = response;
        runtime->players[h->attacker].flags &= projectile ? 63u : 127u;
        if (projectile) {
            projectile->flags &= ~128u;
        }
        runtime->pending_freeze = 3; /* 0x88009770: delayed two-tick block pause. */
    }
    if (!blocked) {
        runtime->pending_freeze =
            response[23] & 127; /* 0977c: response-defined delayed hit pause. */
    }
    h->response = response;
    h->blocked = blocked;
}

/* 0978C precedes the protection and absorption exits. */
KI_ALWAYS_INLINE void hit_count(KiHit *h) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned attacker = h->attacker, victim = h->victim;
    const unsigned char *response = h->response;
    KiVitalState *attacker_vitals = &runtime->vitals[attacker];
    unsigned hit_count =
        runtime->commands[victim].previous_reaction ? runtime->commands[attacker].hits : 0;
    if (!(runtime->commands[victim].previous_reaction && (int8_t)response[12] < 0)) {
        if (runtime->commands[victim].links && hit_count) {
            --runtime->commands[victim].links;
        }
        if (hit_count < 80) {
            ++hit_count;
        }
    }
    runtime->commands[attacker].hits = hit_count;
    if (response[27]) {
        if (hit_count < 2) {
            runtime->commands[attacker].selection_ff = attacker_vitals->score >> 24;
            runtime->commands[attacker].combo_score_base = attacker_vitals->score & 0xffffff;
        } else if (hit_count >= 4 && (runtime->commands[attacker].selection_ff & 15)) {
            runtime->commands[attacker].selection_ff = 0xf0;
        }
    }
    h->hit_count = hit_count;
}

/* 09B38 uses the response after airborne redirection. */
KI_ALWAYS_INLINE void hit_stun(KiHit *h) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned victim = h->victim;
    const unsigned char *response = h->response;
    KiVitalState *victim_vitals = &runtime->vitals[victim];
    KiActorCommands *victim_commands = &runtime->commands[victim];
    unsigned stun = response[12] & 127u;
    if (runtime->announcer.ultra_mode) {
        victim_commands->stun = 0;
        victim_vitals->danger_ticks = 0;
    } else { /* 09b38–09bb8, before life damage is committed. */
        if (victim_commands->finish) {
            victim_vitals->danger_ticks = stun;
        } else if (!victim_commands->stun_cooldown) {
            unsigned prior = victim_vitals->second_bar && victim_vitals->life_q8 < 0x3000
                                 ? 0
                                 : victim_vitals->danger_ticks;
            victim_vitals->danger_ticks =
                (prior + 3 * (response[28] ? response[28] : stun)) & 65535;
        }
        unsigned n = victim_commands->stun + stun;
        victim_commands->stun = n < 250 ? n : 250;
    }
    runtime->commands[victim].finish = 0;
}

/* An airborne victim follows the air chain, a combo the combo reaction and a
 * crouching victim the crouch reaction. */
KI_ALWAYS_INLINE void hit_select_reaction(KiHit *h) {
    const unsigned char *response = h->response;
    KiFighter *victim_fighter = h->victim_fighter;
    if (h->protected_hit) {
        h->reaction = 255;
        return;
    }
    unsigned reaction = response[0];
    bool high = victim_fighter->shadow_height_q8 > 3072 || victim_fighter->velocity_y_q8 > 256;
    if (reaction != 255 && high) {
        unsigned guard = 0;
        while ((int8_t)response[21] < 0 && guard++ < 8) {
            response = hit_defs[h->character][response[21] & 127];
        }
        reaction = response[21];
        if (h->hooks && h->hooks->contact_response) {
            /* 098A4/098B0. Each air redirect replaces the response byte. */
            h->hooks->contact_response[0] = 1;
            h->hooks->contact_response[1] = (uint8_t)reaction;
        }
    } else if (reaction != 255 && h->hit_count >= 2) {
        reaction = response[22];
    } else if (reaction != 255 && victim_fighter->crouching) {
        reaction = response[20];
    }
    h->response = response;
    h->reaction = reaction;
    h->high = high;
}

/* 09740 reads Count in the delay slot, even for zero range. Use the
 * guard-adjusted response before the 098CC air redirect. */
KI_ALWAYS_INLINE uint32_t hit_sample(const KiHit *h) {
    const KiCombatRawActorHooks *actors = h->hooks ? h->hooks->raw_actors : NULL;
    return actors && actors->damage_difficulty && actors->damage_count
               ? actors->damage_count(actors->damage_context, h->victim, h->response[2])
               : 0;
}

/* Life damage, score and the finishing locks it can set. Returns the damage. */
KI_ALWAYS_INLINE unsigned hit_damage(KiHit *h, unsigned *prior_life_out, uint32_t count) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned attacker = h->attacker, victim = h->victim, hit_count = h->hit_count;
    const unsigned char *response = h->response;
    KiFighter *victim_fighter = h->victim_fighter;
    KiVitalState *attacker_vitals = &runtime->vitals[attacker],
                 *victim_vitals = &runtime->vitals[victim];
    const KiCombatRawActorHooks *actors = h->hooks ? h->hooks->raw_actors : NULL;
    const KiCpuAiDifficultyState *level = actors ? actors->damage_difficulty : NULL;
    bool special = level && level->special_actor == 0x8808bc00u + 256u * victim;
    const unsigned range = h->visual ? h->visual[2] : response[2];
    bool clocked = level && actors->damage_count;
    /* 097E0..09830 selects the scale bank and first-hit threshold together.
     * Both precede the separate 09A40 damage increase. */
    if (hit_count == 1) {
        victim_vitals->quarter_threshold =
            (int)victim_vitals->life_q8 - (special ? 0x5000 : 0x3000);
    }
    /* 09834 and 09914 both jump to motion after the Count sample,
     * chain count and first-contact threshold, before stun and life. */
    if (h->protected_hit || h->absorb_response) {
        *prior_life_out = victim_vitals->life_q8;
        runtime->hit_event = (KiHitEvent){
            runtime->hit_event.serial + 1, attacker, victim, h->hit_type, 0, victim_fighter->x_q8,
            victim_fighter->elevation_q8};
        return 0;
    }
    hit_stun(h);
    unsigned next_chain = hit_count + (special ? 0x60 / 2 : 0);
    _Static_assert(sizeof combo_damage_scale / sizeof *combo_damage_scale >= 256 + 0x60 / 2,
                   "Regenerate combat data for the special damage table");
    KiDamageContext context = {attacker_vitals->life_q8,         victim_vitals->life_q8,
                               attacker_vitals->second_bar != 0, victim_vitals->second_bar != 0,
                               attacker_vitals->danger,          combo_damage_scale[next_chain],
                               victim_vitals->half_damage != 0,  victim_vitals->quarter_threshold};
    unsigned prior_life = victim_vitals->life_q8;
    if (runtime->announcer.ultra_mode) {
        context.quarter_threshold = INT16_MIN;
    }
    /* 09944–09964 adds two base units only to a human Eyedol victim,
     * including synthesized guard responses. 09bd0's attacker is the physical
     * actor (owned type18 is not fighter11), so projectiles bypass its reduction. */
    unsigned base_damage = response[1] + (victim_fighter->character == KI_CHARACTER_EYEDOL &&
                                                  !(runtime->cpu_mask & (1u << victim))
                                              ? 2u
                                              : 0u);
    bool human_eyedol_hits_cpu = !h->projectile && h->character == KI_CHARACTER_EYEDOL &&
                                 !(runtime->cpu_mask & (1u << attacker)) &&
                                 (runtime->cpu_mask & (1u << victim));
    unsigned damage = 0;
    if (clocked) {
        uint32_t fraction = range ? count % (range << 8) : 0;
        /* 099A4 checks P2's CPU byte for victim P1, P1's for victim P2. */
        if (range && (runtime->cpu_mask & (1u << attacker))) {
            fraction = ki_cpu_ai_damage_fraction(fraction, range, level->effective_level);
        }
        damage = ki_damage_scaled((base_damage << 8) + fraction, &context, human_eyedol_hits_cpu,
                                  special, level->adjustment);
    } else {
        damage = ki_damage_q8_owned(base_damage, response[2], combat_random_word(runtime, victim),
                                    &context, human_eyedol_hits_cpu);
    }
    if (runtime->finishing.type) {
        damage = 0x3000;
    } else if (runtime->announcer.ultra_mode && damage < 512) {
        damage = 512;
    }
    if (response[27]) {
        attacker_vitals->score += hit_scores[response[27]];
    }
    victim_vitals->life_q8 = damage >= victim_vitals->life_q8 ? 0 : victim_vitals->life_q8 - damage;
    victim_fighter->zero_life = victim_vitals->life_q8 == 0;
    /* 09cfc..09d24: an underflow while air-response20 is selected replaces
     * that reaction with18 and marks the contact F0, including an empty
     * first bar. This is independent of E4/danger and stun90's fallback. */
    h->exhausted_air_hit = damage > prior_life && h->high && h->reaction == 20;
    if (h->exhausted_air_hit) {
        h->reaction = 18;
        if (h->hooks && h->hooks->contact_response) {
            h->hooks->contact_response[1] = 0xf0; /* 09D1C */
        }
    }
    runtime->hit_event = (KiHitEvent){
        runtime->hit_event.serial + 1, attacker, victim, h->hit_type, damage, victim_fighter->x_q8,
        victim_fighter->elevation_q8};
    *prior_life_out = prior_life;
    return damage;
}

/* 09df4–09f30: an exhausting hit publishes the finishing locks, and the
 * knockdown response replaces the reaction where the source forces it. */
KI_ALWAYS_INLINE void hit_knockdown(KiHit *h, unsigned damage, unsigned prior_life) {
    if (h->protected_hit || h->absorb_response) {
        return;
    }
    KiCombatRuntime *runtime = h->runtime;
    unsigned victim = h->victim;
    KiFighter *victim_fighter = h->victim_fighter;
    KiVitalState *victim_vitals = &runtime->vitals[victim];
    bool response_knockdown =
        !runtime->finishing.type && victim_vitals->danger && damage > prior_life;
    bool boss_death = response_knockdown && victim_fighter->character == KI_CHARACTER_EYEDOL &&
                      (runtime->cpu_mask & (1u << victim));
    if (victim_vitals->danger && damage > prior_life) {
        /* 09df4/09dfc publish raw E4 to8521/8520 before/at the9f10 branch.
         * 09ddc rejects a zero low byte; retain existing locks in that case. */
        uint8_t danger = (uint8_t)victim_vitals->danger; /* arcade +0xE4 */
        if (danger) {
            runtime->danger_lock = danger;
            runtime->finish_committed = danger;
        }
        if (!runtime->finishing.type) {
            runtime->pending_freeze = victim_vitals->danger >= 86 ? 8 : 2;
            runtime->commands[0].invulnerability = runtime->commands[1].invulnerability =
                90; /* 09e00–09e10. */
        }
    }
    /* 09e98–09f30 also forces the ordinary knockdown response at stun90>=101,
     * or a first contact with accumulated92>=350. This precedes effects/recoil;
     * response106 reaches the latter branch without exhausting the life bar.
     * 094dc–09508 selects the fallback from34657 by the attacking character. */
    if (boss_death) {
        runtime->boss_death_ticks = 1;
        runtime->boss_death_player = victim;
        runtime->boss_death_kind = (int8_t)h->response[6] >= 3;
        victim_fighter->motion_rate = victim_fighter->script_rate = 208;
        if (runtime->boss_death_kind) {
            victim_fighter->motion_rate = victim_fighter->script_rate = 96;
            victim_fighter->shadow_hidden = true;
            victim_fighter->jitter_ticks = 100;
            victim_fighter->ground_drop_q8 = 1024;
        } else {
            h->reaction = 47;
            h->knockdown_reaction = true;
        }
    }
    if (!boss_death && !runtime->finishing.type &&
        (response_knockdown || runtime->commands[victim].stun >= 101 ||
         (h->hit_count < 2 && victim_vitals->danger_ticks >= 350))) {
        if ((int8_t)h->response[6] < 3) {
            h->knockdown_reaction = true;
            h->response = hit_defs[h->character][knockdown_responses[h->character]];
            h->reaction = h->response[0];
        }
        runtime->pending_freeze = victim_vitals->danger >= 86 ? 8
                                  : victim_vitals->danger     ? 2
                                                              : runtime->pending_freeze + 10;
    }
}

/* Effects, flash and the victim's reaction. */
KI_ALWAYS_INLINE void hit_present(KiHit *h) {
    KiCombatRuntime *runtime = h->runtime;
    const KiCombatHooks *hooks = h->hooks;
    KiSimulation *simulation = h->simulation;
    unsigned attacker = h->attacker, victim = h->victim;
    KiEffect *projectile = h->projectile;
    const unsigned char *response = h->response, *visual = h->visual;
    /* Original base colors for the scoped fighters are Combo0/Fulgore7.
     * Projectile scripts own their mutable color separately. */
    if (hooks && hooks->effects && hooks->effect_bank) {
        ki_effects_status_hit(hooks->effects, hooks->effect_bank, simulation, victim, response,
                              projectile ? projectile->color
                                         : (simulation->fighters[attacker].character == 7   ? 1
                                            : simulation->fighters[attacker].character == 4 ? 6
                                            : simulation->fighters[attacker].character == 1 ? 7
                                                                                            : 0),
                              h->attacker_fighter);
    }
    /* Arcade A52C–A62C starts contact shake from the hit-flash path.
     * F4 suppresses the flash, and a zero flash distance skips the path. */
    bool hit_flash = visual[25] && !runtime->reaction_ticks[victim];
    if (hit_flash && (visual[24] >> 5)) {
        ki_simulation_shake(simulation, visual[24] >> 5);
    }
    /* 09808 publishes this hit's chain count before A4BC reads the blood bonus. */
    runtime->vitals[victim].chain_hits = h->hit_count;
    if (hooks && hooks->hit) {
        uint8_t fx[32];
        memcpy(fx, visual, 32);
        fx[9] = response[9];
        fx[11] = response[11];
        if (!hit_flash) {
            fx[25] = 0;
        }
        hooks->hit(hooks->context, simulation, attacker, victim, fx, h->blocked,
                   h->attacker_fighter);
    }
    ++runtime->vitals[victim].received_hits;
    if (h->reaction != 255) {
        begin_reaction(runtime, hooks, simulation, victim, h->reaction);
    }
}

/* 09f34..09f60 bypasses the table's vertical motion even if
 * 09fe0 later falls back to the table's horizontal recoil. */
static inline bool hit_air_launch(const KiHit *h) {
    return h->high && h->response[21] == 20 && (int8_t)h->response[6] < 5;
}

/* 0990c–09940 follows06598, rather than belonging to generic reaction
 * setup. Absorption retains the presentation; a guard retains only mode9.
 * Ordinary hits and invisible guards cancel95 and97 immediately. */
KI_ALWAYS_INLINE void hit_victim_state(KiHit *h) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned victim = h->victim;
    KiFighter *victim_fighter = h->victim_fighter;
    KiActorCommands *shield = &runtime->commands[victim];
    if (!h->protected_hit && !h->absorb_response &&
        !(h->blocked && runtime->commands[victim].render_flags == 9)) {
        runtime->commands[victim].render_flags = 0;
        /* The native hit installs the final reaction once. In the arcade
         * 09940 clears the first glow before 09D20 or 09EEC can call
         * 06598 again. That second 06650 starts from a cleared byte. */
        runtime->commands[victim].glow_phase =
            h->exhausted_air_hit || h->knockdown_reaction ? 0xc0 : 0;
    }
    if (!h->protected_hit && h->response[0] != 255 &&
        victim_fighter->character == KI_CHARACTER_SPINAL && shield->absorb_overflow == 255) {
        shield->absorb_overflow = 0;
        runtime->players[victim].script = 0x88050cec; /* 098dc–09908. */
    }
    if ((int8_t)h->response[6] && !hit_air_launch(h)) {
        victim_fighter->velocity_y_q8 = (int8_t)h->response[6] * 256;
        victim_fighter->gravity = h->response[7] * 2;
        if (h->hit_type == EYEDOL_ULTRA_LAUNCH_HIT && !h->projectile && !h->blocked &&
            eyedol_ultra_contains(runtime->players[h->attacker].script)) {
            /* Thunder's Ultra uses 59 units/tick and gravity 110. Increase both
             * for a higher apex with a similar time in the air. */
            victim_fighter->velocity_y_q8 = 76 * 256;
            victim_fighter->gravity = 144;
        }
    }
    /* A164–A188: melee uses the shared physical axis, retained during overlap. */
    victim_fighter->impact_direction =
        h->projectile ? (h->projectile->dx >= 0 ? 1 : -1)
                      : (h->simulation->axis_x < 0 ? -1 : 1) * (h->attacker ? -1 : 1);
}

static inline void attack_line(const KiHit *h, int32_t *x, int32_t *z) {
    int direction = h->attacker ? -1 : 1;
    int32_t ax = h->simulation->axis_x, az = h->simulation->axis_z;
    *x = direction * (ax || az ? ax : 256);
    *z = direction * az;
}

/* A164–A244: the runtime6 strong-launch branch rotates the line vector;
 * it is deterministic, not a random lateral shove. */
KI_ALWAYS_INLINE void hit_impact_axis(KiHit *h, bool fall_response) {
    const KiCombatHooks *hooks = h->hooks;
    KiSimulation *simulation = h->simulation;
    KiVitalState *victim_vitals = &h->runtime->vitals[h->victim];
    int32_t ax, az;
    attack_line(h, &ax, &az);
    if ((int8_t)h->response[6] >= 4 && !simulation->stage_turn_ticks && hooks &&
        hooks->effect_bank) {
        const bool ki2 = simulation->planar_world.depth_enabled;
        const bool roof_melee = !ki2 && !h->projectile &&
                                (simulation->stage == KI1_STAGE_CASTLE_ROOFTOP ||
                                 simulation->stage == KI1_STAGE_CHICAGO_ROOFTOP);
        if (roof_melee) {
            /* A1CC–A244 rotates the arcade X/Z basis before publication.
             * Native X is mirrored. Mirror around the integer
             * rotation to preserve the source table and rounding. */
            bool mirror_depth = hooks->raw_actors && hooks->raw_actors->opening.pass;
            ax = -ax;
            if (mirror_depth) {
                az = -az;
            }
            ki_projected_turn_axis(hooks->effect_bank + KI_FX_COSINES, roof_turn_angle(simulation),
                                   &ax, &az);
            ax = -ax;
            if (mirror_depth) {
                az = -az;
            }
        } else {
            unsigned angle =
                ki2                                                                           ? 16
                : simulation->fighters[0].screen_x_q16 > simulation->fighters[1].screen_x_q16 ? 240
                                                                                              : 16;
            ki_projected_turn_axis(hooks->effect_bank + KI_FX_COSINES, angle, &ax, &az);
        }
        simulation->stage_turn_ticks = 120;
    }
    h->victim_fighter->impact_axis_x = ax;
    h->victim_fighter->impact_axis_z = az;
    /* Eyedol's Ultra reuses fall-capable fireballs and a headbutt.
     * Keep the victim onstage until the final launcher connects. */
    if (h->hit_type != EYEDOL_ULTRA_LAUNCH_HIT &&
        eyedol_ultra_contains(h->runtime->players[h->attacker].script)) {
        fall_response = false;
    }
    /* 09534/09544 uses signed response byte17(hex), before fallback tables. */
    simulation->stage_fall_eligible =
        simulation->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                simulation->stage <= KI1_STAGE_SKY_PLATFORM && fall_response &&
                ki_projected_fall_life_allowed(simulation->stage, victim_vitals->second_bar,
                                               victim_vitals->life_q8)
            ? h->victim + 1
            : 0;
}

/* The victim's knockback and launch, then the attacker's recoil. */
KI_ALWAYS_INLINE void hit_impact_motion(KiHit *h, int prior_impact_impulse, int prior_velocity_y) {
    KiCombatRuntime *runtime = h->runtime;
    unsigned attacker = h->attacker;
    KiEffect *projectile = h->projectile;
    KiFighter *attacker_fighter = h->attacker_fighter, *victim_fighter = h->victim_fighter;
    const unsigned char *response = h->response;
    victim_fighter->impact_speed_q8 = (response[4] & 15) * 256;
    victim_fighter->impact_impulse_q8 = (response[4] >> 4) * 256;
    victim_fighter->impact_decay_q8 = response[5];
    if (h->exhausted_air_hit && (int8_t)response[6] < 5) {
        /* F0: 09f5c/09f88 -> 0a074..0a0cc. Keep the response for sounds and
         * effects; only the reaction and these motion fields change. */
        victim_fighter->impact_impulse_q8 = prior_impact_impulse;
        victim_fighter->impact_speed_q8 = 1280;
        victim_fighter->impact_decay_q8 = 16;
        victim_fighter->velocity_y_q8 = 1792;
        victim_fighter->gravity = 128;
    } else if (hit_air_launch(h)) {
        /* 09f98..09fc4 checks the physical actor. Type18 shots take
         * 0a0b0 even above ground. Eyedol always takes 0a060. */
        victim_fighter->impact_impulse_q8 = prior_impact_impulse;
        if (!projectile && attacker_fighter->character == KI_CHARACTER_EYEDOL) {
            victim_fighter->impact_speed_q8 = 1536;
            victim_fighter->impact_decay_q8 = 2;
            victim_fighter->velocity_y_q8 = 1280;
            victim_fighter->gravity = 144;
        } else if (projectile || !attacker_fighter->shadow_height_q8) {
            victim_fighter->impact_speed_q8 = 1024;
            victim_fighter->impact_decay_q8 = 8;
            victim_fighter->velocity_y_q8 = 1280;
            victim_fighter->gravity = 112;
        } else if (response[7] == 1) {
            victim_fighter->impact_speed_q8 = 768;
            victim_fighter->impact_decay_q8 = 2;
            victim_fighter->velocity_y_q8 = 1536;
            victim_fighter->gravity = 96;
        } else if (!(runtime->players[attacker].flags & 4)) {
            /* 09fe0 -> 0a0d0 is the only path here that writes +7e. */
            victim_fighter->impact_impulse_q8 = (response[4] >> 4) * 256;
        } else {
            /* 09ff8 runs before the signed horizontal check at 0a024. */
            attacker_fighter->velocity_y_q8 = (768 + attacker_fighter->velocity_y_q8) >> 1;
            victim_fighter->impact_decay_q8 = 8;
            int vx = attacker_fighter->velocity_x_q8 * attacker_fighter->facing;
            if (vx < 0) {
                victim_fighter->impact_speed_q8 = 768;
                victim_fighter->velocity_y_q8 = 896;
                victim_fighter->gravity = 120;
            } else {
                victim_fighter->velocity_y_q8 = (1280 + prior_velocity_y) >> 1;
                if (victim_fighter->velocity_y_q8 < 320) {
                    victim_fighter->velocity_y_q8 = 320;
                }
                victim_fighter->impact_speed_q8 = (vx >> 1) + 576 + (vx == 0 ? 384 : 0);
                /* 0a044 quarters the nonnegative actor +28 before facing
                 * converts it back to world motion. */
                attacker_fighter->velocity_x_q8 = (vx >> 2) * attacker_fighter->facing;
                victim_fighter->gravity = 128;
            }
        }
    }
    /* 0a0f4–0a13c: when this attacker was hit earlier in the same pool
     * traversal and either actor is elevated, reduce both retained speeds. */
    if (((projectile ? projectile->flags : runtime->players[attacker].flags) & 0x30) == 0x30 &&
        (victim_fighter->shadow_height_q8 || attacker_fighter->shadow_height_q8)) {
        victim_fighter->impact_speed_q8 -= victim_fighter->impact_speed_q8 >> 2;
        attacker_fighter->impact_speed_q8 -= attacker_fighter->impact_speed_q8 >> 2;
    }
    if (projectile) {
        victim_fighter->impact_impulse_q8 = projectile->impulse;
        if ((int8_t)response[16]) {
            projectile->vy = (int8_t)response[16] * 256;
            projectile->gravity = response[17] * 2;
        }
        return;
    } /* 0a154 copies the entire direction/impulse word. */
    /* A248–A2c0: a held Forward contact copies response recoil to the attacker,
     * unless the victim is still suppressed by a recent boundary clip. */
    if ((runtime->input.held[attacker] & (attacker_fighter->facing > 0 ? 512 : 256)) &&
        response[14] && !victim_fighter->boundary_hold) {
        attacker_fighter->impact_direction = victim_fighter->impact_direction;
        if (ki_simulation_world_axes(h->simulation)) {
            /* A298/A29C retain the attack line from A174/A17C. Only the
             * victim's vector goes through the strong-launch rotation. */
            attack_line(h, &attacker_fighter->impact_axis_x, &attacker_fighter->impact_axis_z);
        }
        attacker_fighter->impact_speed_q8 = (response[14] & 15) * 256;
        attacker_fighter->impact_impulse_q8 = (response[14] >> 4) * 256;
        attacker_fighter->impact_decay_q8 = response[15];
    }
    if ((int8_t)response[16]) {
        attacker_fighter->velocity_y_q8 = (int8_t)response[16] * 256;
        attacker_fighter->gravity = response[17] * 2;
    }
}

/* 09F68 and the airborne redirects publish velocity before A644.
 * In particular, a launcher can skip the draw even for a grounded victim. */
KI_ALWAYS_INLINE void hit_sounds(KiHit *h) {
    const KiCombatHooks *hooks = h->hooks;
    KiCombatRuntime *runtime = h->runtime;
    KiSimulation *simulation = h->simulation;
    unsigned attacker = h->attacker, victim = h->victim;
    KiEffect *projectile = h->projectile;
    const unsigned char *visual = h->visual;
    /* A630..A674: a non-projectile hit below the signed velocity
     * cutoff advances the shared stream. The sound selector load in
     * the call delay slot replaces the computed value, even when muted. */
    const KiCombatRawActorHooks *actors = hooks ? hooks->raw_actors : NULL;
    if (actors && actors->actor_random && (!projectile || projectile->type != 18) &&
        h->victim_fighter->velocity_y_q8 < 0xf01) {
        (void)actors->actor_random(actors->actor_random_context);
    }
    /* A674/A69c use the stored contact sound data, not an airborne redirect.
     * The special finishing-response override is handled elsewhere. */
    emit_sound(runtime, hooks, simulation->tick, h->victim_fighter->character, victim, visual[8],
               false, 0x8800a674);
    emit_sound(runtime, hooks, simulation->tick, h->character, attacker, visual[18], false,
               0x8800a69c);
    runtime->breaker_force = runtime->breaker_notice = 0; /* A6a8 word clear. */
}

static void apply_hit(KiCombatRuntime *runtime, const KiCombatHooks *hooks,
                      KiSimulation *simulation, unsigned attacker, unsigned hit_type,
                      KiEffect *projectile) {
    unsigned victim = 1 - attacker;
    KiFighter physical =
        projectile ? projectile_fighter(projectile) : simulation->fighters[attacker];
    KiFighter *attacker_fighter = projectile ? &physical : &simulation->fighters[attacker],
              *victim_fighter = &simulation->fighters[victim];
    int prior_impact_impulse = victim_fighter->impact_impulse_q8;
    int prior_velocity_y = victim_fighter->velocity_y_q8;
    unsigned character =
        projectile ? projectile->character : simulation->fighters[attacker].character;
    /* 094A8 publishes the credited fighter, including for a projectile.
     * This replaces the whole word even when FF8C just set its low byte. */
    if (hooks && hooks->contact_attacker) {
        uint32_t address = 0x8808bc00u + 256u * attacker;
        for (unsigned i = 0; i < 4; ++i) {
            hooks->contact_attacker[i] = (uint8_t)(address >> (8 * i));
        }
    }
    uint8_t action = runtime->commands[attacker].action; /* arcade +0x1E: 094ac load. */
    /* 094b0 stores a zero word at the credited player's +D4, for projectile
     * contacts too. That clears +D4/D5/D6/D7 together; +D8 and the other
     * player's bytes stay. */
    KiActorAiState *ai = &runtime->ai_actors[attacker];
    ai->history_cursor = ai->reserved_d5 = 0;
    ai->hint.category = ai->hint.delay = 0;
    runtime->commands[attacker].hit_action = action;
    if (hooks && hooks->ai_hints && hooks->ai_hints->trail_ticks) {
        hooks->ai_hints->trail_ticks[attacker] = 200; /* 094C0, before guard or absorption. */
    }
    const unsigned char *response = hit_defs[character][hit_type & 127];
    const bool fall_response =
        (int8_t)response[23] < 0; /* 09534 precedes absorption/guard/fallback. */
    if (hooks && hooks->fall_victim) {
        /* 09534/09544 publishes the original actor address before the
         * stage or life gates. It persists until the next contact. */
        uint32_t address = fall_response ? 0x8808bc00u + 256u * victim : 0;
        for (unsigned i = 0; i < 4; ++i) {
            hooks->fall_victim[i] = (uint8_t)(address >> (8 * i));
        }
    }
    uint8_t blocked_response[32] = {0};
    KiHit hit = {.runtime = runtime,
                 .hooks = hooks,
                 .simulation = simulation,
                 .attacker = attacker,
                 .victim = victim,
                 .hit_type = hit_type,
                 .character = character,
                 .projectile = projectile,
                 .attacker_fighter = attacker_fighter,
                 .victim_fighter = victim_fighter,
                 .response = response,
                 .visual = response};
    const KiCombatWorkHooks *work = combat_work(hooks);
    if (work && work->before_hit) {
        work->before_hit(work->context, attacker, victim);
    }
    hit_absorb(&hit);
    hit_guard(&hit, blocked_response);
    uint32_t count = hit_sample(&hit);
    hit_count(&hit);
    hit_select_reaction(&hit);
    unsigned selected_reaction = hit.reaction;
    unsigned prior_life;
    unsigned damage = hit_damage(&hit, &prior_life, count);
    hit_knockdown(&hit, damage, prior_life);
    hit_present(&hit);
    hit_victim_state(&hit);
    if (ki_simulation_world_axes(simulation)) {
        hit_impact_axis(&hit, fall_response);
    }
    hit_impact_motion(&hit, prior_impact_impulse, prior_velocity_y);
    if (work && work->impact) {
        KiImpactWork event = {.victim = victim,
                              .attacker = attacker,
                              .hit_count = hit.hit_count,
                              .reaction = hit.reaction,
                              .damage = damage,
                              .previous_life = prior_life,
                              .physical = attacker_fighter,
                              .response = hit.response,
                              .visual = hit.visual,
                              .descriptor =
                                  reaction_defs[victim_fighter->character][selected_reaction & 63],
                              .projectile = projectile != NULL,
                              .knockdown = hit.knockdown_reaction,
                              .blocked = hit.blocked,
                              .fall = fall_response,
                              .high = hit.high,
                              .absorbed = hit.absorbed,
                              .exhausted = hit.exhausted_air_hit};
        work->impact(work->context, &event);
    }
    hit_sounds(&hit);
}
