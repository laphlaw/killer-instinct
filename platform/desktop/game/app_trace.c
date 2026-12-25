/* Writes CSV diagnostics for desktop sessions, fights, and effects. */
#include "app_trace.h"
#include "stage.h"
#include "core/stages.h"

void ki_app_trace_projectile_header(FILE *stream) {
    fprintf(stream,
            "tick,actor,type,owner,character,flags,group,glow,frame,pc,kind,style,attack_class,"
            "attack_slot,eligibility,timer,x,y,z,vy,speed,dx,dz,facing,shadow_height,sx,sy,stretch_"
            "x,stretch_y,scale,palette,status0_ticks,status0_phase,status0_height,status0_color,"
            "status1_ticks,status1_phase,status1_height,status1_color,order,saved_x,saved_z,orbit_"
            "radius,orbit_radius_now,orbit_phase,orbit_height,launch_limit,orbit_delta,return_"
            "speed,select_height,select_ticks,flight_ticks,return_ticks,render_flags,body_clip,"
            "effect_script,victim,emitter_count,spread_speed,spread_y,angle_min,angle_max,offset_x,"
            "offset_y,steering,color,variant\n");
}

void ki_app_trace_particle_header(FILE *stream) {
    fprintf(stream, "tick,index,type,life,phase,color,x,y,z,vx,vy,vz,gravity,resource_owner,"
                    "resource_index,resource_angle,resource_radius,resource_target_y\n");
}

void ki_app_trace_scene_header(FILE *stream) {
    fprintf(stream, "tick,death,death_player,death_kind,movie_kind,stage");
    for (unsigned p = 1; p <= 2; ++p) {
        fprintf(
            stream,
            ",p%u_motion_rate,p%u_script_rate,p%u_ground_drop,p%u_jitter_ticks,p%u_jitter_offset",
            p, p, p, p, p);
    }
    fprintf(stream,
            ",stage_fall,fall_player,fall_eligible,turn_ticks,p1_depth,p2_depth,p1_impact_x,p1_"
            "impact_z,p2_impact_x,p2_impact_z,fall_disabled,fall_initialized,fall_actor_y,fall_"
            "scroll,fall_phase,fall_shake,fall_overlay_clock,fall_sounded,fall_draw,fall_draw_y,"
            "fall_overlay_frame,fall_background,fall_body,fall_overlay");
    for (unsigned i = 0; i < 13; ++i) {
        fprintf(stream, ",camera%u", i);
    }
    fprintf(stream, "\n");
}

void ki_app_trace_session_header(FILE *stream) {
    fprintf(stream, "tick,phase,mode,bout,winner,p1_character,p2_character,game_tick,timer,p1_"
                    "input,p2_input,p1_life,p2_life,game_hash,cpu_mask,p1_palette,p2_palette,p1_"
                    "confirmed,p2_confirmed,stage_index,original_stage,automatic_stage\n");
}

void ki_app_trace_announcer_header(FILE *stream) {
    fprintf(stream, "tick,p1_timer,p1_count,p2_timer,p2_count,suppression,ultra_mode,p1_bonus,p2_"
                    "bonus,danger_dialog,p1_best_amount,p2_best_amount\n");
}

static const char *const game_fighter_columns[] = {"x",      "y",        "vy",    "facing", "group",
                                                   "frame",  "action",   "hits",  "life",   "bar",
                                                   "danger", "defeated", "score", "error",  NULL};

static const char *const game_combat_columns[] = {"active",
                                                  "flags",
                                                  "script",
                                                  "timer",
                                                  "guard",
                                                  "guard_class",
                                                  "threat_source",
                                                  "threat_kind",
                                                  "threat_ticks",
                                                  "cancel_mask",
                                                  "cancel_pressed",
                                                  "cancel_script",
                                                  "action_mask",
                                                  "command_mask",
                                                  "command_gate",
                                                  "input_word",
                                                  "released",
                                                  "history_latest",
                                                  "history_hash",
                                                  "history_offset",
                                                  "action_1d",
                                                  "action_1e",
                                                  "pending",
                                                  "pending_metadata",
                                                  "selection_ff",
                                                  "received_metadata",
                                                  "hits_8d",
                                                  "links_b9",
                                                  "count_bb",
                                                  "state_dc",
                                                  "attack_c0",
                                                  "defense_cc",
                                                  "previous_reaction",
                                                  "combo_b8",
                                                  "finish_91",
                                                  "attack_class_8a",
                                                  "priority_aa",
                                                  "attack_slot",
                                                  "action_tick",
                                                  "afterimage_f9",
                                                  "ultra_score_ticks",
                                                  "stun_90",
                                                  "stun_cooldown_dd",
                                                  "best_combo_e7",
                                                  "combo_score_base",
                                                  "absorb_ba",
                                                  "absorb_f5",
                                                  "resource_hidden_96",
                                                  "glow",
                                                  "vx",
                                                  "recovery_protection",
                                                  "idle_variant",
                                                  "idle_next",
                                                  "visual_timer",
                                                  "push_notice",
                                                  "animation",
                                                  "impact_speed",
                                                  "character",
                                                  "walk_phase",
                                                  "hurt_selector",
                                                  "invulnerability_a4",
                                                  "reaction_landing",
                                                  "guard_interrupt_2e",
                                                  "boundary_hold_de",
                                                  "danger_ticks",
                                                  "cinematic_sector",
                                                  "cinematic_remaining",
                                                  "cinematic_first",
                                                  "cinematic_rate",
                                                  "screen_x_q16",
                                                  "screen_y_q16",
                                                  "projection_scale",
                                                  "sprite_scale_x",
                                                  "sprite_scale_y",
                                                  "shadow_height",
                                                  "body_clip_mode",
                                                  "body_clip",
                                                  NULL};

void ki_app_trace_game_header(FILE *stream) {
    if (!stream) {
        return;
    }
    setvbuf(stream, NULL, _IOLBF, 0);
    fprintf(stream, "tick,p1_direction,p2_direction,p1_held,p2_held,p1_edges,p2_edges,camera_x,"
                    "camera_y,scroll");
    for (unsigned p = 1; p <= 2; ++p) {
        for (const char *const *field = game_fighter_columns; *field; ++field) {
            fprintf(stream, ",p%u_%s", p, *field);
        }
    }
    fprintf(stream, ",effects_active,effects_errors");
    for (unsigned p = 1; p <= 2; ++p) {
        for (const char *const *field = game_combat_columns; *field; ++field) {
            fprintf(stream, ",p%u_%s", p, *field);
        }
    }
    fprintf(stream,
            ",last_attack_slot,attack_pool_hash,round_ticks,breaker_force,breaker_notice,p1_bonus,"
            "p2_bonus,finisher_type,finisher_owner,finisher_delay,finisher_result_owner,finisher_"
            "result_ticks,finisher_display,finisher_display_ticks,finisher_hold,finisher_hold2,"
            "finisher_tint,finisher_tint_target,finisher_tint_mask,scene,scene_player,scene_x,"
            "scene_dx,scene_y,scene_dy,scene_z,scene_dz,scene_base,scene_phase,finisher_flash,p1_"
            "shadow_hidden,p2_shadow_hidden,hud_tick,p1_flash_tip,p2_flash_tip");
    for (unsigned p = 1; p <= 2; ++p) {
        fprintf(
            stream,
            ",p%u_body_palette_8c,p%u_morph_character_bc,p%u_morph_palette_bd,p%u_morph_action_bf",
            p, p, p, p);
    }
    fprintf(stream, ",body_push_disabled\n");
}

static unsigned history_hash(const KiCommandHistory *h, unsigned p) {
    unsigned hash = 2166136261u;
    for (unsigned i = 0; i < h->count; ++i) {
        unsigned word = h->samples[p][(h->cursor - h->count + i) & 255];
        for (unsigned b = 0; b < 4; ++b) {
            hash = (hash ^ ((word >> (8 * b)) & 255)) * 16777619u;
        }
    }
    return hash;
}

static unsigned effect_order(const KiGame *game, unsigned actor) {
    unsigned i = 0;
    while (i < 32 && game->effects.order[i] != actor) {
        ++i;
    }
    return i;
}

static void write_projectiles(FILE *stream, const KiGame *game) {
    if (stream) {
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *e = &game->effects.actors[i];
            fprintf(
                stream,
                "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                game->simulation.tick, i, e->type, e->owner, e->character, e->flags, e->group,
                e->glow, e->frame, e->pc, e->kind, e->style, e->attack_class, e->attack_slot,
                e->eligibility, e->timer, e->x, e->y, e->z, e->vy, e->speed, e->dx, e->dz,
                e->facing, e->shadow_height, e->sx, e->sy);
            fprintf(stream, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", e->stretch_x, e->stretch_y,
                    e->scale, e->palette, game->effects.status[0].ticks,
                    game->effects.status[0].phase, game->effects.status[0].height,
                    game->effects.status[0].color, game->effects.status[1].ticks,
                    game->effects.status[1].phase, game->effects.status[1].height,
                    game->effects.status[1].color);
            fprintf(stream, ",%u,%d,%d,%u,%u,%u,%u,%u,%d,%d,%u,%u,%u,%u,%u,%u",
                    effect_order(game, i), e->saved_x, e->saved_z, e->orbit_radius,
                    e->orbit_radius_now, e->orbit_phase, e->orbit_height, e->launch_limit,
                    e->orbit_delta, e->return_speed, e->select_height, e->select_ticks,
                    e->flight_ticks, e->return_ticks, e->render_flags, e->body_clip);
            fprintf(stream, ",%u,%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u\n", e->script, e->victim,
                    e->count, e->spread_speed, e->spread_y, e->angle_min, e->angle_max, e->offset_x,
                    e->offset_y, e->steering, e->color, e->variant);
        }
    }
}

static void write_particles(FILE *stream, const KiGame *game) {
    if (stream) {
        for (unsigned i = 0; i < KI_PARTICLES; ++i) {
            const KiParticle *p = &game->effects.particles[i];
            fprintf(stream, "%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%u,%u,%u,%u,%d\n",
                    game->simulation.tick, i, p->type, p->life, p->phase, p->color, p->x, p->y,
                    p->z, p->vx, p->vy, p->vz, p->gravity, p->resource_owner, p->resource_index,
                    p->resource_angle, p->resource_radius, p->resource_target_y);
        }
    }
}

static void write_scene(FILE *stream, const KiGame *game, const KiSession *session) {
    if (stream) {
        fprintf(stream, "%u,%u,%u,%u,%u,%u", game->simulation.tick, game->combat.boss_death_ticks,
                game->combat.boss_death_player, game->combat.boss_death_kind,
                session ? session->boss_movie_kind : 0, game->simulation.stage);
        for (unsigned p = 0; p < 2; ++p) {
            const KiFighter *f = &game->simulation.fighters[p];
            fprintf(stream, ",%u,%u,%d,%u,%d", f->motion_rate ? f->motion_rate : 208,
                    f->script_rate ? f->script_rate : 208, f->ground_drop_q8, f->jitter_ticks,
                    f->jitter_offset);
        }
        fprintf(stream, ",%u,%u,%u,%u,%d,%d,%d,%d,%d,%d", game->simulation.stage_fall_ticks,
                game->simulation.stage_fall_player, game->simulation.stage_fall_eligible,
                game->simulation.stage_turn_ticks, game->simulation.fighters[0].depth_q8,
                game->simulation.fighters[1].depth_q8, game->simulation.fighters[0].impact_axis_x,
                game->simulation.fighters[0].impact_axis_z,
                game->simulation.fighters[1].impact_axis_x,
                game->simulation.fighters[1].impact_axis_z);
        const KiProjectedFallScene *f = &game->simulation.stage_fall_scene;
        fprintf(stream, ",%u,%u,%d,%d,%d,%u,%d,%u,%u,%d,%d,%u,%u,%u", f->disabled, f->initialized,
                f->actor_y, f->scroll, f->phase, f->shake, f->overlay_clock, f->sounded,
                game->simulation.stage_fall_draw_ticks, f->draw_y, f->draw_overlay_frame,
                f->draw_background, f->draw_body, f->draw_overlay);
        const KiLayeredCamera *c = game->simulation.stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                                           game->simulation.stage <= KI1_STAGE_SKY_PLATFORM
                                       ? &game->simulation.projected_motion.camera
                                       : &game->simulation.stage_camera.camera;
        for (unsigned i = 0; i < 13; ++i) {
            fprintf(stream, ",%d", c->value[i]);
        }
        fprintf(stream, "\n");
    }
}

static void write_game(FILE *stream, const KiGame *game, const KiInput in[2],
                       const unsigned actualHeld[2], const unsigned edges[2]) {
    if (!stream) {
        return;
    }
    fprintf(stream, "%u,%d,%d,%u,%u,%u,%u,%d,%d,%u", game->simulation.tick, in[0].direction,
            in[1].direction, actualHeld[0], actualHeld[1], edges[0], edges[1],
            game->simulation.camera_x_q8, game->simulation.camera_y_q8, game->simulation.scroll);
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &game->simulation.fighters[p];
        fprintf(stream, ",%d,%d,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", f->x_q8, f->elevation_q8,
                f->velocity_y_q8, f->facing, ki_game_visual(game, p).group,
                ki_game_visual(game, p).frame, game->combat.players[p].action,
                game->combat.players[p].hits, game->combat.vitals[p].life_q8,
                game->combat.vitals[p].second_bar, game->combat.vitals[p].danger,
                game->combat.vitals[p].defeated, game->combat.vitals[p].score,
                game->combat.players[p].error);
    }
    fprintf(stream, ",%u,%u", game->effects.active, game->effects.errors);
    for (unsigned p = 0; p < 2; ++p) {
        const KiCombatState *c = &game->combat.players[p];
        const KiGuardState *g = &game->combat.guards[p];
        fprintf(stream, ",%u,%u,%u,%d,%u,%u,%u,%u,%u", c->active, c->flags, c->script, c->timer_q8,
                g->selection, g->guard_class, g->source, g->kind, g->ticks);
        const KiCancelState *b = &game->combat.cancels[p];
        fprintf(stream, ",%u,%u,%u", b->mask, b->pressed, b->script);
        fprintf(stream, ",%u,%u,%u", game->simulation.fighters[p].action_mask,
                game->simulation.fighters[p].command_mask, c->command_gate);
        const KiCommandHistory *h = &game->combat.input;
        fprintf(stream, ",%u,%u,%u,%u,%u", h->held[p] | ((unsigned)h->pressed[p] << 16),
                h->released[p], h->samples[p][(h->cursor - 1) & 255], history_hash(h, p),
                h->cursor * 4);
        const KiActorCommands *q = &game->combat.commands[p];
        fprintf(stream, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", q->hit_action, q->action,
                q->pending, q->pending_metadata, q->selection_ff, q->received_metadata, q->hits,
                q->links, q->charge_count, q->state_dc, q->attack, q->defense, q->previous_reaction,
                q->combo, q->finish);
        fprintf(stream, ",%u,%u,%u,%u", q->attack_class, q->priority, q->attack_slot,
                q->action_tick);
        fprintf(stream, ",%u,%u", q->afterimage, q->ultra_score_ticks);
        fprintf(stream, ",%u,%u,%u,%u", q->stun, q->stun_cooldown, q->best_combo,
                q->combo_score_base);
        fprintf(stream, ",%u,%u,%u", q->absorb_enabled, q->absorb_overflow, q->resource_hidden);
        fprintf(stream, ",%u,%d,%d", ki_game_visual(game, p).glow,
                game->simulation.fighters[p].velocity_x_q8 * game->simulation.fighters[p].facing,
                game->simulation.fighters[p].recovery_protection);
        fprintf(stream, ",%u,%u,%d", game->animation[p].idle_variant, game->animation[p].idle_next,
                game->animation[p].timer_q8);
        fprintf(stream, ",%d,%u", game->simulation.fighters[p].push_notice,
                game->simulation.fighters[p].animation);
        fprintf(stream, ",%d,%u,%u", game->simulation.fighters[p].impact_speed_q8,
                game->simulation.fighters[p].character, game->simulation.fighters[p].walk_phase_q8);
        fprintf(stream, ",%u,%u,%u", c->hurt, q->invulnerability,
                game->simulation.fighters[p].reaction_landing);
        fprintf(stream, ",%u,%u", game->simulation.fighters[p].guard_interrupt,
                game->simulation.fighters[p].boundary_hold);
        fprintf(stream, ",%u", game->combat.vitals[p].danger_ticks);
        const KiCinematicState *z = &game->combat.finishing.cinematic[p];
        fprintf(stream, ",%u,%u,%u,%u", z->sector, z->remaining, z->first, z->rate);
        fprintf(stream, ",%d,%d,%u,%u,%u,%d", game->simulation.fighters[p].screen_x_q16,
                game->simulation.fighters[p].screen_y_q16,
                game->simulation.fighters[p].projection_scale,
                game->simulation.fighters[p].sprite_scale_x,
                game->simulation.fighters[p].sprite_scale_y,
                game->simulation.fighters[p].shadow_height_q8);
        fprintf(stream, ",%u,%u", q->body_clip_mode, q->body_clip);
    }
    uint32_t pool_hash = 2166136261u;
    for (unsigned i = 0; i < 32; ++i) {
        const KiAttack *a = &game->combat.attacks[i];
        const uint8_t bytes[12] = {a->owner,     a->credit,    a->life,      a->type,
                                   a->points[0], a->points[1], a->points[2], a->points[3],
                                   a->points[4], a->points[5], a->points[6], a->points[7]};
        for (unsigned j = 0; j < 12; ++j) {
            pool_hash = (pool_hash ^ bytes[j]) * 16777619u;
        }
    }
    fprintf(stream, ",%u,%u,%u,%u,%u,%u,%u", game->combat.last_attack_slot, pool_hash,
            game->combat.round_ticks, game->combat.breaker_force, game->combat.breaker_notice,
            game->combat.announcer.bonus[0], game->combat.announcer.bonus[1]);
    const KiFinishingState *z = &game->combat.finishing;
    fprintf(stream, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", z->type, z->owner, z->delay,
            z->result_owner, z->result_ticks, z->display, z->display_ticks, z->hold, z->hold2,
            z->tint, z->tint_target, z->tint_mask);
    const KiFinishingScene *v = &z->scene;
    fprintf(stream, ",%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%u,%u,%u", v->phase, v->player, v->x, v->dx,
            v->y, v->dy, v->z, v->dz, v->base, v->step, z->flash,
            game->simulation.fighters[0].shadow_hidden, game->simulation.fighters[1].shadow_hidden);
    fprintf(stream, ",%u,%u,%u", game->hud.tick, game->hud.players[0].flash_tip,
            game->hud.players[1].flash_tip);
    for (unsigned p = 0; p < 2; ++p) {
        const KiActorCommands *q = &game->combat.commands[p];
        fprintf(stream, ",%u,%u,%u,%u", q->body_palette, q->morph_character, q->morph_palette,
                q->queued_action);
    }
    fprintf(stream, ",%u\n", game->simulation.body_push_disabled);
}

void ki_app_trace_frame(const KiAppTraceFiles *files, const KiGame *game, const KiSession *session,
                        const KiInput in[2], const unsigned actualHeld[2],
                        const unsigned edges[2]) {
    write_projectiles(files->projectile, game);
    write_particles(files->particle, game);
    write_scene(files->scene, game, session);
    write_game(files->game, game, in, actualHeld, edges);
}

void ki_app_trace_session(FILE *stream, const KiSession *session, const KiGame *game,
                          const unsigned held[2], bool automatic_stage) {
    if (stream) {
        fprintf(stream, "%u,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                session->ticks, ki_session_phase_name(session->phase), session->mode, session->bout,
                session->winner, session->characters[0], session->characters[1],
                game->simulation.tick, game->hud.timer, held[0], held[1],
                game->combat.vitals[0].life_q8, game->combat.vitals[1].life_q8, ki_game_hash(game),
                game->combat.cpu_mask, session->palettes[0], session->palettes[1],
                session->confirmed[0], session->confirmed[1], ki_stage_selected(),
                ki_stage_original(), automatic_stage);
    }
}

void ki_app_trace_announcer(FILE *stream, const KiGame *game) {
    if (stream) {
        const KiAnnouncerState *a = &game->combat.announcer;
        fprintf(stream, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", game->simulation.tick, a->timer[0],
                a->count[0], a->timer[1], a->count[1], a->suppression, a->ultra_mode, a->bonus[0],
                a->bonus[1], a->danger_dialog, a->best_combo_amount[0], a->best_combo_amount[1]);
    }
}
