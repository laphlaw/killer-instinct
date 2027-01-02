/* The checkpoint format: every saved field of KiGame, visited in order. The
 * order is part of the format, so append new fields at the end of the
 * payload (visit_KiGame_appended) and bump the version whenever this list
 * changes. */
static void visit_KiFighter(Codec *c, KiFighter *v) {
    U8(v->character);
    I(v->x_q8);
    I(v->facing);
    E(v->animation);
    U(v->animation_tick);
    U16(v->walk_phase_q8);
    U16(v->walk_frame);
    U(v->push_notice);
    F(v->screen_x);
    F(v->screen_y);
    I(v->screen_x_q16);
    I(v->screen_y_q16);
    U(v->projection_scale);
    U(v->sprite_scale_x);
    U(v->sprite_scale_y);
    B(v->shadow_hidden);
    I(v->elevation_q8);
    I(v->shadow_height_q8);
    I(v->velocity_y_q8);
    I(v->velocity_x_q8);
    B(v->airborne);
    B(v->crouching);
    B(v->combat_lock);
    U16(v->action_mask);
    U16(v->command_mask);
    B(v->action_visual);
    U(v->action_group);
    U(v->action_frame);
    U(v->action_glow);
    U(v->motion_group);
    U(v->motion_frame);
    U(v->motion_glow);
    I(v->motion_timer_q8);
    U(v->motion_index);
    U(v->motion_variant);
    I(v->gravity);
    I(v->crouch_phase_q8);
    B(v->motion_controls);
    I(v->action_timer_q8);
    B(v->reaction_lock);
    B(v->reaction_landing);
    B(v->guard_interrupt);
    B(v->zero_life);
    B(v->forced_control);
    B(v->frozen);
    I(v->forced_direction);
    I(v->push_radius_override);
    I(v->recovery_protection);
    I(v->impact_speed_q8);
    I(v->impact_decay_q8);
    I(v->impact_impulse_q8);
    I(v->impact_direction);
    I(v->ground_q8);
    I(v->depth_q8);
    I(v->motion_axis_x);
    I(v->motion_axis_z);
    I(v->impact_axis_x);
    I(v->impact_axis_z);
    U8(v->boundary_hold);
    U16(v->motion_rate);
    U16(v->script_rate);
    I(v->ground_drop_q8);
    U8(v->jitter_ticks);
    I8(v->jitter_offset);
}

static void visit_KiProjectedFallScene(Codec *c, KiProjectedFallScene *v) {
    I16(v->actor_y);
    I16(v->scroll);
    I16(v->phase);
    I16(v->overlay_clock);
    U8(v->initialized);
    U8(v->disabled);
    U8(v->shake);
    U8(v->sounded);
    I16(v->draw_scroll);
    I16(v->draw_shake);
    I16(v->draw_y);
    I16(v->draw_overlay_frame);
    U8(v->draw_background);
    U8(v->draw_body);
    U8(v->draw_overlay);
}

static void visit_KiSimulation(Codec *c, KiSimulation *v) {
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiFighter(c, &v->fighters[i]);
    }
    I(v->camera_x_q8);
    I(v->target_x_q8);
    U(v->tick);
    U(v->scroll);
    I(v->camera_y_q8);
    U(v->shake_index);
    B(v->shake_active);
    U(v->shake_id);
    B(v->defer_finalize);
    B(v->freeze_actors);
    U8(v->body_push_disabled);
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiFighter(c, &v->prior_fighters[i]);
    }
    I(v->axis_x);
    I(v->axis_z);
    U(v->stage_fall_ticks);
    U8(v->stage_fall_player);
    U8(v->stage_fall_eligible);
    U8(v->stage_turn_ticks);
    U8(v->stage_fall_draw_ticks);
    visit_KiProjectedFallScene(c, &v->stage_fall_scene);
    I(v->prior_gap);
    U(v->stage);
    for (unsigned i = 0; i < 13; ++i) {
        I(v->stage_camera.camera.value[i]);
    }
    I(v->stage_camera.skew);
    I(v->stage_camera.target_x);
    U8(v->stage_zoom_hold);
    U8(v->stage_zoom_ticks);
    I(v->stage_shake);
    for (unsigned i = 0; i < 50; ++i) {
        for (unsigned j = 0; j < 12; ++j) {
            F(v->stage_mesh.node[i][j]);
        }
    }
    for (unsigned i = 0; i < 45; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->stage_mesh.vertex[i][j]);
            I(v->stage_points[i][j]);
        }
    }
    I(v->separation_distance_q8);
    KiProjectedMotion *m = &v->projected_motion;
    for (unsigned i = 0; i < 13; ++i) {
        I(m->camera.value[i]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        F(m->origin[i]);
    }
    I(m->yaw_base);
    I(m->yaw_delta);
    I(m->pitch_base);
    I(m->pitch_delta);
    I(m->heading_bias);
    I(m->heading);
    I(m->yaw_velocity);
    I(m->height_rate);
    I(m->sky_phase);
    I(m->wobble_phase);
    I(m->saved_count);
    for (unsigned i = 0; i < 13; ++i) {
        I(v->projected_actor_camera.value[i]);
    }
    for (unsigned i = 0; i < 2; ++i) {
        for (unsigned j = 0; j < 2; ++j) {
            I(v->previous_world[i][j]);
        }
    }
}

static void visit_KiCombatState(Codec *c, KiCombatState *v) {
    U(v->script);
    I(v->timer_q8);
    U(v->action);
    U(v->group);
    U(v->frame);
    U(v->glow);
    U(v->flags);
    U(v->hurt);
    U(v->pending_attacks);
    U(v->command_gate);
    U(v->active);
    U(v->air);
    U(v->hit_life);
    U(v->hit_type);
    U(v->hit_connected);
    U(v->confirm_ticks);
    U(v->hits);
    U(v->age);
    U(v->error);
    for (unsigned i = 0; i < 8; ++i) {
        I16(v->hit_xy[i]);
    }
    U(v->reaction);
}

static void visit_KiVitalState(Codec *c, KiVitalState *v) {
    U(v->life_q8);
    U(v->second_bar);
    U(v->received_hits);
    U(v->chain_hits);
    U(v->half_damage);
    U(v->danger);
    I16(v->quarter_threshold);
    U(v->rng);
    U(v->score);
    U(v->defeated);
    U(v->danger_ticks);
    U(v->last_input_mask);
}

static void visit_KiHitEvent(Codec *c, KiHitEvent *v) {
    U(v->serial);
    U(v->attacker);
    U(v->victim);
    U(v->hit_type);
    U(v->damage_q8);
    I(v->x_q8);
    I(v->y_q8);
}

static void visit_KiGuardState(Codec *c, KiGuardState *v) {
    U(v->source);
    U(v->kind);
    U(v->ticks);
    U(v->held_source);
    U(v->selection);
    U(v->guard_class);
    U(v->active);
    U(v->block_script);
    U(v->block_group);
    U8(v->source_air);
}

static void visit_KiCancelState(Codec *c, KiCancelState *v) {
    U(v->mask);
    U(v->pressed);
    U(v->script);
}

static void visit_KiCommandHistory(Codec *c, KiCommandHistory *v) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < 256; ++i) {
            U(v->samples[p][i]);
        }
    }
    U(v->cursor);
    U(v->count);
    for (unsigned p = 0; p < 2; ++p) {
        U16(v->held[p]);
        U16(v->pressed[p]);
        U16(v->released[p]);
    }
}

static void visit_KiActorCommands(Codec *c, KiActorCommands *v) {
    U8(v->hit_action);
    U8(v->action);
    U8(v->pending);
    U8(v->pending_metadata);
    U8(v->selection_ff);
    U8(v->received_metadata);
    U8(v->hits);
    U8(v->links);
    U8(v->charge_count);
    U8(v->state_dc);
    U8(v->attack);
    U8(v->defense);
    U8(v->absorb_enabled);
    U8(v->absorb_overflow);
    U8(v->resource_hidden);
    U8(v->render_flags);
    U8(v->glow_phase);
    U8(v->previous_reaction);
    U8(v->combo);
    U8(v->finish);
    U8(v->attack_class);
    U8(v->invulnerability);
    U8(v->ultra_score_ticks);
    U8(v->priority);
    U8(v->attack_slot);
    U16(v->action_tick);
    U8(v->afterimage);
    U8(v->stun);
    U8(v->stun_cooldown);
    U8(v->best_combo);
    U(v->combo_score_base);
    U8(v->orbit_count);
    U8(v->body_clip_mode);
    U(v->body_clip);
    /* The old body palette used only the low byte of this word. */
    uint32_t palette = scalar(c, v->body_palette | (uint32_t)v->glow_override << 8);
    if (c->in) {
        if ((palette >> 8) > 14) {
            c->ok = false;
        }
        v->body_palette = (uint8_t)palette;
        v->glow_override = palette >> 8;
    }
    U8(v->morph_character);
    U8(v->morph_palette);
    U8(v->queued_action);
}

static void visit_KiAttack(Codec *c, KiAttack *v) {
    U8(v->owner);
    U8(v->credit);
    U8(v->life);
    U8(v->type);
    for (unsigned i = 0; i < 8; ++i) {
        U8(v->points[i]);
    }
}

static void visit_KiActorAiState(Codec *c, KiActorAiState *v) {
    U8(v->history_cursor);
    U8(v->reserved_d5);
    U8(v->hint.category);
    U8(v->hint.delay);
    U8(v->hint.cooldown);
}

static void visit_KiAnnouncerState(Codec *c, KiAnnouncerState *v) {
    for (unsigned p = 0; p < 2; ++p) {
        U8(v->timer[p]);
        U8(v->count[p]);
    }
    U8(v->suppression);
    U8(v->danger_dialog);
    U16(v->ultra_mode);
    U8(v->music_flags);
    for (unsigned p = 0; p < 2; ++p) {
        U(v->bonus[p]);
    }
    for (unsigned p = 0; p < 2; ++p) {
        U(v->best_combo_amount[p]);
    }
}

static void visit_KiCinematicState(Codec *c, KiCinematicState *v) {
    U(v->sector);
    U16(v->remaining);
    U8(v->first);
    U8(v->rate);
    U8(v->index);
}

static void visit_KiFinishingState(Codec *c, KiFinishingState *v, uint8_t *result_mode,
                                   uint8_t *defeat_retries) {
    U8(v->type);
    U8(v->owner);
    U8(v->display);
    U8(v->display_ticks);
    U8(v->hold);
    U8(v->hold2);
    U8(v->tint);
    U8(v->tint_target);
    U8(v->flash);
    U8(v->flash_draw);
    U16(v->tint_mask);
    U16(v->delay);
    /* Version 73 adds the timeout mode and 74 the defeat retry count to this word. */
    uint32_t result =
        v->result_owner | ((uint32_t)*result_mode << 8) | ((uint32_t)*defeat_retries << 16);
    U(result);
    if (c->in) {
        unsigned owner = result & 255u, mode = (result >> 8) & 255u, retries = result >> 16;
        if ((c->version < DEFEAT_RETRY_STATE_VERSION &&
             ((c->version == STATE_VERSION) != (mode == KI_RESULT_ORDINARY))) ||
            (c->version < DOWNED_STATE_VERSION &&
             ((c->version == DEFEAT_RETRY_STATE_VERSION) != (retries != 0))) ||
            retries > 100 ||
            mode > KI_RESULT_TIMEOUT_DRAW ||
            (mode == KI_RESULT_TIMEOUT && owner != 8 && owner != 9) ||
            (mode == KI_RESULT_TIMEOUT_DRAW && owner != 9)) {
            c->ok = false;
        }
        v->result_owner = (uint8_t)owner;
        *result_mode = (uint8_t)mode;
        *defeat_retries = (uint8_t)retries;
    }
    U8(v->result_ticks);
    for (unsigned p = 0; p < 2; ++p) {
        visit_KiCinematicState(c, &v->cinematic[p]);
    }
    U8(v->scene.phase);
    U8(v->scene.player);
    I(v->scene.x);
    I(v->scene.dx);
    I(v->scene.y);
    I(v->scene.dy);
    I(v->scene.z);
    I(v->scene.dz);
    I(v->scene.base);
    I(v->scene.step);
    for (unsigned ch = 0; ch < KI_CHARACTER_COUNT; ++ch) {
        for (unsigned g = 0; g < 200; ++g) {
            U8(v->groups[ch][g]);
        }
    }
}

static void visit_KiCombatRuntime(Codec *c, KiCombatRuntime *v) {
    for (unsigned i = 0; i < 32; ++i) {
        visit_KiAttack(c, &v->attacks[i]);
    }
    U(v->last_attack_slot);
    visit_KiCommandHistory(c, &v->input);
    for (unsigned p = 0; p < 2; ++p) {
        visit_KiActorCommands(c, &v->commands[p]);
    }
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiGuardState(c, &v->guards[i]);
    }
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiCancelState(c, &v->cancels[i]);
    }
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiCombatState(c, &v->players[i]);
    }
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiVitalState(c, &v->vitals[i]);
    }
    visit_KiHitEvent(c, &v->hit_event);
    visit_KiAnnouncerState(c, &v->announcer);
    visit_KiFinishingState(c, &v->finishing, &v->result_mode, &v->defeat_retries);
    U(v->round_ticks);
    U(v->round_loser);
    U(v->pending_freeze);
    U(v->freeze_ticks);
    U8(v->breaker_force);
    U8(v->breaker_notice);
    U(v->finish_committed);
    U16(v->boss_death_ticks);
    U8(v->boss_death_player);
    U8(v->boss_death_kind);
    /* Use spare bits so older states load with optional bug fixes off. */
    uint32_t combat_options =
        v->cpu_mask | ((uint32_t)v->easy_combo_breakers << 2) |
        ((uint32_t)v->cpu_breaker_frequency << 3) | ((uint32_t)v->cpu_breaker_delay[0] << 5) |
        ((uint32_t)v->cpu_breaker_delay[1] << 10) | ((uint32_t)v->bug_fixes << 15);
    NARROW(combat_options, 0, 0x7fffff);
    if (c->in) {
        v->cpu_mask = combat_options & 3u;
        v->easy_combo_breakers = !!(combat_options & 4u);
        v->cpu_breaker_frequency = (combat_options >> 3) & 3u;
        v->cpu_breaker_delay[0] = (combat_options >> 5) & 31u;
        v->cpu_breaker_delay[1] = (combat_options >> 10) & 31u;
        v->bug_fixes = combat_options >> 15;
        if (v->cpu_breaker_frequency >= KI_CPU_BREAKERS_COUNT ||
            (v->bug_fixes & ~KI_BUG_FIX_MASK)) {
            c->ok = false;
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        visit_KiActorAiState(c, &v->ai_actors[p]);
    }
}

static void visit_KiAnimationState(Codec *c, KiAnimationState *v) {
    U(v->group);
    U(v->frame);
    I(v->timer_q8);
    U(v->rng_state);
    U(v->idle_variant);
    U(v->idle_next);
    U(v->script_active);
}

static void visit_KiEffect(Codec *c, KiEffect *v) {
    I(v->x);
    I(v->y);
    I(v->z);
    I(v->vy);
    I(v->gravity);
    I(v->sx);
    I(v->sy);
    I(v->scale);
    I16(v->dx);
    I16(v->dz);
    I16(v->speed);
    I16(v->impulse);
    I(v->timer);
    U(v->pc);
    U(v->group);
    U(v->frame);
    U(v->type);
    U(v->script);
    U(v->victim);
    U(v->palette);
    U(v->count);
    U8(v->spread_speed);
    U8(v->spread_y);
    if (v->type == 18 || v->type == 19) {
        U8(v->flame_fade);
    } else {
        U8(v->angle_min);
    }
    U8(v->angle_max);
    I8(v->offset_x);
    U8(v->offset_y);
    I(v->facing);
    U8(v->owner);
    U8(v->character);
    U8(v->flags);
    U8(v->glow);
    U8(v->kind);
    U8(v->style);
    U8(v->variant);
    U8(v->color);
    U8(v->attack_class);
    U8(v->combo_class);
    U8(v->attack_slot);
    U8(v->eligibility);
    I(v->shadow_height);
    U16(v->stretch_x);
    U16(v->stretch_y);
    I(v->saved_x);
    I(v->saved_z);
    U16(v->orbit_radius);
    U16(v->orbit_radius_now);
    U16(v->orbit_phase);
    U16(v->orbit_height);
    U16(v->launch_limit);
    I16(v->orbit_delta);
    I16(v->return_speed);
    U8(v->select_height);
    U8(v->select_ticks);
    U8(v->flight_ticks);
    U8(v->return_ticks);
    U8(v->render_flags);
    U8(v->steering);
    U(v->body_clip);
}

static void visit_KiHitStatus(Codec *c, KiHitStatus *v) {
    U8(v->ticks);
    U8(v->phase);
    U8(v->height);
    U8(v->color);
}

static void visit_KiParticle(Codec *c, KiParticle *v) {
    U8(v->type);
    U8(v->life);
    U8(v->phase);
    U8(v->color);
    I(v->x);
    I(v->y);
    I(v->z);
    I16(v->vx);
    I16(v->vy);
    I16(v->vz);
    I16(v->gravity);
    U8(v->resource_owner);
    U8(v->resource_index);
    U8(v->resource_angle);
    U8(v->resource_radius);
    I(v->resource_target_y);
}

static void visit_KiEffectsState(Codec *c, KiEffectsState *v) {
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        visit_KiParticle(c, &v->particles[i]);
    }
    for (unsigned p = 0; p < 2; ++p) {
        visit_KiHitStatus(c, &v->status[p]);
    }
    for (unsigned i = 0; i < 32; ++i) {
        visit_KiEffect(c, &v->actors[i]);
    }
    for (unsigned i = 0; i < 32; ++i) {
        U8(v->order[i]);
    }
    U(v->rng);
    U(v->random_clock);
    for (unsigned i = 0; i < 2; ++i) {
        I(v->previous_fighter_x[i]);
    }
    U(v->active);
    U(v->peak);
    U(v->errors);
}

static void visit_KiHudPlayer(Codec *c, KiHudPlayer *v) {
    U8(v->character);
    U16(v->life_q8);
    U16(v->display_q8);
    U8(v->second_bar);
    U8(v->flash_tip);
    U8(v->danger_tip);
    U(v->score);
}

static void visit_KiHudState(Codec *c, KiHudState *v) {
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiHudPlayer(c, &v->players[i]);
    }
    U(v->tick);
    U16(v->timer);
    U8(v->timer_fraction);
    U8(v->timer_visible);
}

static void visit_KiLayeredObject(Codec *c, KiLayeredObject *v) {
    I(v->x);
    I(v->y);
    I(v->velocity);
    I(v->width);
    I(v->height);
}

static void visit_KiLayeredCloud(Codec *c, KiLayeredCloud *v) {
    I16(v->x);
    I16(v->y);
    I16(v->countdown);
    I16(v->phase);
    I16(v->delay);
    I16(v->velocity);
    I16(v->scale);
}

static void visit_KiLayeredView(Codec *c, KiLayeredView *v) {
    I(v->origin_x);
    I(v->shake);
    I(v->sky_frame);
    I(v->sky_phase);
}

static void visit_KiLayeredScene(Codec *c, KiLayeredScene *v) {
    U(v->initialized);
    U(v->sky_count);
    U(v->sky_cadence);
    visit_KiLayeredView(c, &v->view);
    for (unsigned i = 0; i < 4; ++i) {
        visit_KiLayeredObject(c, &v->objects[i]);
        visit_KiLayeredObject(c, &v->draw_objects[i]);
    }
    for (unsigned i = 0; i < 6; ++i) {
        visit_KiLayeredCloud(c, &v->clouds[i]);
        visit_KiLayeredCloud(c, &v->draw_clouds[i]);
    }
}

static void visit_KiCanyonScene(Codec *c, KiCanyonScene *v) {
    U(v->initialized);
    F(v->range);
    F(v->inside_y);
    I(v->inside_y_q16);
    for (unsigned i = 0; i < 2; ++i) {
        I(v->reset_counters[i]);
    }
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < 18; ++j) {
            I(v->geometry.actor[i].value[j]);
        }
    }
    for (unsigned i = 0; i < 20; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->geometry.world[i][j]);
            I(v->geometry.projected[i][j]);
        }
    }
    I(v->geometry.frame_bias);
    U8(v->geometry.flat_height);
}

static void visit_KiCpuAiState(Codec *c, KiCpuAiState *v) {
    /* This original representation asserts alignment1 and complete byte coverage,
     * including reserved storage and aliases; it contains no native padding. */
    unsigned char *bytes = (unsigned char *)v;
    for (size_t i = 0; i < sizeof(*v); ++i) {
        U8(bytes[i]);
    }
}

static void visit_KiCpuAiNativeSharedGlobals(Codec *c, KiCpuAiNativeSharedGlobals *v) {
    U8(v->difficulty.effective_level);
    U8(v->difficulty.adjustment);
    U(v->difficulty.special_actor);
    U8(v->global_danger);
    for (unsigned i = 0; i < 4; ++i) {
        U8(v->selection_latch[i]);
    }
    U8(v->opponent_size);
}

static void visit_KiPaletteCommandState(Codec *c, KiPaletteCommandState *v) {
    U(v->source_cache_359c8);
    uint32_t scratch = (uint32_t)v->scratch_01 | (uint32_t)v->scratch_49 << 8;
    U(scratch);
    if (c->in) {
        if (scratch & 0xffff0000u) {
            c->ok = false;
        } else {
            v->scratch_01 = (uint8_t)scratch;
            v->scratch_49 = (uint8_t)(scratch >> 8);
        }
    }
}

static void visit_KiEffectConfig(Codec *c, KiEffectConfig *v) {
    U8(v->dc20);
    U8(v->dc21);
}

static void visit_KiProjectedScene9(Codec *c, KiProjectedScene9 *v) {
    U(v->initialized);
    for (unsigned i = 0; i < KI_SKY_PLATFORM_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->world[i][j]);
            I(v->projected[i][j]);
        }
    }
}

static void visit_KiProjectedScene8(Codec *c, KiProjectedScene8 *v) {
    U(v->initialized);
    for (unsigned i = 0; i < KI_DESERT_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->world[i][j]);
            I(v->projected[i][j]);
        }
    }
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < 18; ++j) {
            I(v->objects.object[i].value[j]);
        }
    }
    I(v->objects.yaw_frame);
    for (unsigned i = 0; i < 3; ++i) {
        I(v->screen.x[i]);
        I(v->screen.center[i]);
        I(v->screen.y[i]);
    }
    I(v->screen.vertical_shift);
    I(v->screen.pan);
    for (unsigned i = 0; i < 8; ++i) {
        U(v->order[i]);
    }
}

static void visit_KiProjectedScene7(Codec *c, KiProjectedScene7 *v) {
    U(v->initialized);
    for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->world[i][j]);
            I(v->projected[i][j]);
        }
    }
    for (unsigned i = 0; i < 8; ++i) {
        I(v->screen.x[i]);
        I(v->screen.elapsed[i]);
        I(v->screen.frame[i]);
        I(v->screen.delay[i]);
        I(v->screen.center[i]);
        I(v->screen.y[i]);
        I(v->screen.draw_frame[i]);
    }
    I(v->monitor_elapsed);
    I(v->monitor_frame);
    I(v->monitor_draw_frame);
    U(v->monitor_installed);
    U(v->monitor_draw_installed);
    for (unsigned i = 0; i < KI_CHICAGO_ROOFTOP_FEEDBACK_WORDS; ++i) {
        U(v->feedback[i]);
        U(v->draw_feedback[i]);
    }
    U(v->feedback_installed);
    U(v->draw_feedback_installed);
    U(v->feedback_tick);
    I(v->screen.vertical_shift);
    for (unsigned i = 0; i < 2; ++i) {
        I(v->screen.pan[i]);
    }
}

static void visit_KiProjectedScene6(Codec *c, KiProjectedScene6 *v) {
    U(v->initialized);
    for (unsigned i = 0; i < KI_CASTLE_ROOFTOP_POINTS; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            F(v->world[i][j]);
            I(v->projected[i][j]);
        }
    }
    for (unsigned i = 0; i < 8; ++i) {
        for (unsigned j = 0; j < 12; ++j) {
            I(v->objects.object[i].value[j]);
        }
    }
    I(v->objects.elapsed);
    I(v->objects.target_index);
    I(v->objects.reset_counter);
    I(v->screen.x);
    I(v->screen.elapsed);
    I(v->screen.frame);
    I(v->screen.delay);
    I(v->screen.center);
    I(v->screen.y);
    I(v->screen.draw_frame);
    I(v->screen.draw_enabled);
    I(v->screen.vertical_shift);
    for (unsigned i = 0; i < 2; ++i) {
        I(v->screen.pan[i]);
    }
    I(v->screen.flash_latch);
    I(v->screen.flash_request);
    for (unsigned i = 0; i < 9; ++i) {
        U(v->order[i]);
    }
    I(v->actor_scale);
}

/* State appended from v58 on, in version order after the complete v57 payload. */
static void visit_KiGame_appended(Codec *c, KiGame *v) {
    /* Version 58 added the AI state, after the complete version 57 payload. */
    visit_KiCpuAiState(c, &v->cpu_ai_state);
    for (unsigned i = 0; i < 14; ++i) {
        U8(v->cpu_ai_output[i]);
    }
    /* Append shared globals after the complete v59 payload. */
    visit_KiCpuAiNativeSharedGlobals(c, &v->cpu_ai_globals);
    /* Version 75 uses the second byte only while 84F6 is live.
     * Earlier payloads keep their original size and range check. */
    uint32_t locks = v->combat.danger_lock | ((uint32_t)v->combat.downed_priority << 8);
    U(locks);
    if (c->in) {
        unsigned downed = locks >> 8;
        if (c->version == DOWNED_STATE_VERSION ? (downed != 128 && downed != 129) : downed != 0) {
            c->ok = false;
        }
        v->combat.danger_lock = (uint8_t)locks;
        v->combat.downed_priority = (uint8_t)downed;
    }
    /* Append v62 raw packed clock after the complete v61 payload. */
    U(v->match_clock);
    /* Append v63 raw counter/half after the complete v62 payload. */
    U(v->clock_counter);
    U16(v->clock_half);
    /* Append v64 raw6229 after the complete v63 payload. */
    U8(v->combat.round_6229);
    /* Append one packed word after the complete v64 payload. U16 would occupy
     * four bytes per slot; packing preserves exactly four new wire bytes. */
    uint32_t floor_refresh =
        (uint32_t)v->combat.floor_refresh[0] | (uint32_t)v->combat.floor_refresh[1] << 16;
    U(floor_refresh);
    if (c->in) {
        v->combat.floor_refresh[0] = (uint16_t)floor_refresh;
        v->combat.floor_refresh[1] = (uint16_t)(floor_refresh >> 16);
    }
    /* Append v66 raw actor46 bytes after the complete v65 payload. */
    for (unsigned i = 0; i < 2; ++i) {
        U8(v->combat.jump_gate[i]);
    }
    /* Append v67 raw actorF4 bytes after the complete v66 payload. */
    for (unsigned i = 0; i < 2; ++i) {
        U8(v->combat.reaction_ticks[i]);
    }
    /* Append v68 after the complete v67 payload. Pack two raw86 halfwords per
     * wire word; ordinary U16 visitors would occupy four bytes each. */
    for (unsigned i = 0; i < 32; i += 2) {
        uint32_t decay =
            (uint32_t)v->effects.actors[i].decay | (uint32_t)v->effects.actors[i + 1].decay << 16;
        U(decay);
        if (c->in) {
            v->effects.actors[i].decay = (uint16_t)decay;
            v->effects.actors[i + 1].decay = (uint16_t)(decay >> 16);
        }
    }
    for (unsigned i = 0; i < 32; ++i) {
        U(v->effects.actors[i].word_5c);
    }
    /* Append v69 after the complete v68 payload. Raw4C words retain all bits;
     * two base1C bytes share one word with a required zero upper halfword. */
    for (unsigned i = 0; i < 2; ++i) {
        U(v->combat.base_rate[i]);
    }
    uint32_t base_groups = (uint32_t)v->combat.base_group[0] | (uint32_t)v->combat.base_group[1]
                                                                   << 8;
    U(base_groups);
    if (c->in) {
        if (base_groups & 0xffff0000u) {
            c->ok = false;
        } else {
            v->combat.base_group[0] = (uint8_t)base_groups;
            v->combat.base_group[1] = (uint8_t)(base_groups >> 8);
        }
    }

    /* Version 70, appended after all of version 69. Save every bit of the
     * rate: the LH loads of +40 and +42 read opposite halves of this word. */
    for (unsigned i = 0; i < 32; ++i) {
        U(v->effects.actors[i].rate);
    }
    U(v->delta_x);
    U(v->delta_z);

    /* Append v71 after the entire v70 payload: raw cache, packed scratch bytes,
     * then separate raw configuration byte scalars. No source defaults/backfill. */
    visit_KiPaletteCommandState(c, &v->palette_commands);
    visit_KiEffectConfig(c, &v->effect_config);
}

static void visit_KiGame(Codec *c, KiGame *v) {
    visit_KiCanyonScene(c, &v->canyon_scene);
    visit_KiLayeredScene(c, &v->layered_scene);
    visit_KiSimulation(c, &v->simulation);
    visit_KiCombatRuntime(c, &v->combat);
    for (unsigned i = 0; i < 2; ++i) {
        visit_KiAnimationState(c, &v->animation[i]);
    }
    visit_KiEffectsState(c, &v->effects);
    visit_KiHudState(c, &v->hud);
    for (unsigned i = 0; i < 2; ++i) {
        U16(v->previous_held[i]);
    }
    visit_KiProjectedScene9(c, &v->projected_scene);
    visit_KiProjectedScene8(c, &v->projected_scene8);
    visit_KiProjectedScene7(c, &v->projected_scene7);
    /* Castle Rooftop and its simulation key, appended; every field saved in
     * version 44 stays. */
    visit_KiProjectedScene6(c, &v->projected_scene6);
    I(v->simulation.projected_actor_scale);
    /* Append separate stage lightning; preserve every state45 payload field. */
    I(v->projected_flash.level);
    I(v->projected_flash.draw_level);
    I(v->projected_flash.sound_timer);
    visit_KiGame_appended(c, v);
}
