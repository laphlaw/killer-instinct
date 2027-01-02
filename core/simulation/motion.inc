/* Fighter free motion: jumps, landings, walking, crouching and turning to
 * face the opponent. Private implementation included by simulation.c. */

static void motion_advance(KiFighter *fighter, unsigned player);

static void start_landing(KiFighter *fighter, unsigned player, int timer, unsigned advances) {
    player = fighter->character;
    fighter->animation = KI_ANIM_LANDING;
    fighter->motion_index = 0;
    fighter->motion_timer_q8 = timer;
    fighter->motion_controls = false;
    fighter->velocity_x_q8 = 0;
    fighter->gravity = 96;
    fighter->reaction_landing = false;
    fighter->guard_interrupt = true;
    fighter->action_mask = fighter->command_mask = 0x3bf;
    /* Landing scripts explicitly write group+34, including after a
     * ground special selects an air normal without a prior free jump. */
    fighter->motion_group = player == 9   ? 42
                            : player == 8 ? 27
                            : player == 6 ? 16
                            : player == 5 ? 45
                            : player == 4 ? 23
                            : player == 2 ? 28
                            : player == 1 ? 40
                                          : 13;
    fighter->motion_glow = player == 7 ? 13 : player == 4 ? 23 : player == 1 ? 40 : 0;
    if (player >= 2) {
        fighter->action_mask = fighter->command_mask = 0xbf;
    }
    while (advances--) {
        motion_advance(fighter, player);
    }
}

static void motion_advance(KiFighter *fighter, unsigned player) {
    player = fighter->character;
    if (fighter->motion_timer_q8 >= 256) {
        fighter->motion_timer_q8 -= 256;
        return;
    }
    const MotionFrame *script;
    unsigned count;
next_pose:
    if (fighter->animation == KI_ANIM_LANDING) {
        script = player == 9   ? land_spinal
                 : player == 8 ? land_riptor
                 : player == 7 ? land_cinder
                 : player == 6 ? land_glacius
                 : player == 5 ? land_thunder
                 : player == 4 ? land_orchid
                 : player == 3 ? land_jago
                 : player == 2 ? land_sabrewulf
                 : player      ? land_fulgore
                               : land_combo;
        count = player == 9   ? 6
                : player == 8 ? 7
                : player == 7 ? 5
                : player == 6 ? 6
                : player == 5 ? 4
                : player == 4 ? 9
                : player == 3 ? 5
                : player == 2 ? 7
                : player      ? 6
                              : 4;
        if (fighter->motion_index >= count) {
            fighter->animation = KI_ANIM_IDLE;
            fighter->motion_controls = true;
            fighter->motion_glow = 0;
            fighter->action_mask = fighter->command_mask = 255;
            return;
        }
        if (fighter->motion_index == ((player == 9 || player == 8 || player == 7 || player == 6 ||
                                       player == 5 || player == 4 || !player)
                                          ? 1u
                                          : 2u)) {
            fighter->motion_controls = true;
            fighter->action_mask = fighter->command_mask = player >= 2 ? 255 : 0x3ff;
        }
    } else {
        script = player == 9   ? jump_spinal
                 : player == 8 ? jump_riptor
                 : player == 7 ? jump_cinder
                 : player == 6 ? jump_glacius
                 : player == 5 ? (fighter->motion_variant == 0   ? jump_thunder_neutral
                                  : fighter->motion_variant == 1 ? jump_thunder_forward
                                                                 : jump_thunder_back)
                 : player == 4 ? (fighter->motion_variant == 0   ? jump_orchid_neutral
                                  : fighter->motion_variant == 1 ? jump_orchid_forward
                                                                 : jump_orchid_back)
                 : player == 3 ? (fighter->motion_variant == 0   ? jump_jago_neutral
                                  : fighter->motion_variant == 1 ? jump_jago_forward
                                                                 : jump_jago_back)
                 : player == 2 ? jump_sabrewulf
                 : player      ? jump_fulgore
                 : fighter->motion_variant == 0 ? jump_combo_neutral
                 : fighter->motion_variant == 1 ? jump_combo_forward
                                                : jump_combo_back;
        count =
            player == 9   ? 13
            : player == 8 ? 10
            : player == 7 ? 13
            : player == 6 ? 18
            : player == 5 ? 10
            : player == 4
                ? (fighter->motion_variant == 2   ? sizeof(jump_orchid_back) / sizeof(*script)
                   : fighter->motion_variant == 1 ? sizeof(jump_orchid_forward) / sizeof(*script)
                                                  : sizeof(jump_orchid_neutral) / sizeof(*script))
            : player == 3 ? (fighter->motion_variant == 0   ? 19
                             : fighter->motion_variant == 1 ? 17
                                                            : 15)
            : player == 2 ? 11
            : player      ? 13
                          : 18;
        if (fighter->motion_index >= count) {
            if (!player && fighter->motion_variant) {
                start_landing(fighter, player, fighter->motion_timer_q8, 1);
                return;
            }
            fighter->motion_index = count - 1;
        }
    }
    MotionFrame frame = script[fighter->motion_index++];
    fighter->motion_frame = frame.frame;
    if (player == KI_CHARACTER_SPINAL) {
        fighter->motion_group = frame.group;
    }
    if (player == KI_CHARACTER_ORCHID || player == KI_CHARACTER_CINDER) {
        fighter->motion_group = frame.group;
        fighter->motion_glow = frame.group;
    }
    fighter->motion_timer_q8 =
        (fighter->motion_timer_q8 & 255) +
        ((int)frame.duration << 16) / (fighter->script_rate ? fighter->script_rate : 208) - 256;
    /* 067E4 immediately consumes the next pose on underflow. Carry only
     * +18's low byte, even when the one-unit pose was too short to show.
     * Do not loop on the held final pose of a free jump. */
    if (fighter->motion_timer_q8 < 0 && fighter->motion_index < count) {
        goto next_pose;
    }
}

static void crouch_advance(KiFighter *fighter, unsigned player, bool down) {
    player = fighter->character;
    unsigned end = 5;
    if (!down) {
        if (fighter->motion_group != 11) {
            fighter->motion_group = 11;
            fighter->motion_frame = end + 1;
        }
        if (fighter->motion_frame == 1) {
            fighter->animation = KI_ANIM_IDLE;
            fighter->crouching = false;
            fighter->motion_controls = true;
            fighter->motion_glow = 0;
            fighter->action_mask = fighter->command_mask = 255;
            return;
        }
        --fighter->motion_frame;
        fighter->motion_timer_q8 = 1;
        fighter->motion_glow = (player == 1 || player == 7) ? 11 : 0;
        return;
    }
    if (fighter->motion_group == 11 && fighter->motion_frame < end) {
        ++fighter->motion_frame;
        fighter->motion_timer_q8 = 1;
        fighter->motion_glow = (player == 1 || player == 7) ? 11 : 0;
        return;
    }
    fighter->motion_group = 10;
    fighter->crouch_phase_q8 += 48;
    int count = player == 9   ? 22
                : player == 8 ? 15
                : player == 7 ? 9
                : player == 5 ? 25
                : player >= 2 ? 10
                : player      ? 34
                              : 8;
    if (fighter->crouch_phase_q8 >= count * 256) {
        fighter->crouch_phase_q8 -= count * 256;
    }
    fighter->motion_frame = (player == 9   ? crouch_spinal
                             : player == 8 ? crouch_riptor
                             : player == 7 ? crouch_cinder
                             : player == 6 ? crouch_glacius
                             : player == 5 ? crouch_thunder
                             : player >= 2 ? crouch_sabrewulf
                             : player      ? crouch_fulgore
                                           : crouch_combo)[fighter->crouch_phase_q8 >> 8];
    fighter->motion_timer_q8 = 0;
    fighter->motion_glow = (player == 1 || player == 7) ? 10 : 0;
}

void ki_simulation_finish_action(KiFighter *fighter, unsigned player, bool crouch, bool down) {
    /* A finished standing or landing script can leave some height. Only the
     * free jump and landing animations delay handing back control. */
    if (fighter->animation == KI_ANIM_JUMP || fighter->animation == KI_ANIM_LANDING) {
        return;
    }
    if (crouch) {
        /* 06830 reopens 0330C jump selection on the next input pass. */
        fighter->motion_controls = true;
        fighter->animation = KI_ANIM_CROUCH;
        fighter->crouching = true;
        fighter->action_mask = fighter->command_mask = 127;
        crouch_advance(fighter, player, down);
    } else {
        fighter->animation = KI_ANIM_IDLE;
        fighter->crouching = false;
        fighter->motion_controls = true;
        fighter->action_mask = fighter->command_mask = 255;
    }
}

static void retain_motion_axis(KiSimulation *simulation, unsigned player) {
    /* 039b4/058fc copy the shared pair axis into actor74/78. */
    simulation->fighters[player].motion_axis_x =
        simulation->axis_x ? simulation->axis_x : (!simulation->axis_z ? 256 : 0);
    simulation->fighters[player].motion_axis_z = simulation->axis_z;
}

static void set_facing(KiSimulation *simulation, unsigned player, int facing) {
    KiFighter *fighter = &simulation->fighters[player];
    if (projected(simulation) && facing != fighter->facing) {
        /* Native velocity is screen signed; source actor28 is relative.
         * Changing this representation must preserve the source velocity. */
        fighter->velocity_x_q8 = (int32_t)(0u - (uint32_t)fighter->velocity_x_q8);
    }
    fighter->facing = facing;
    /* 058f0 comes before 058fc/05908: use the newly selected facing. */
    retain_motion_axis(simulation, player);
}

void ki_simulation_face_opponent(KiSimulation *simulation, unsigned player) {
    /* 0x88006d38: equality faces left; original field +0x24 stores +/-2. */
    int facing =
        simulation->fighters[player].screen_x < simulation->fighters[1 - player].screen_x ? 1 : -1;
    set_facing(simulation, player, facing);
}

static void automatic_facing(KiSimulation *simulation, unsigned player, const KiFighter *other) {
    KiFighter *fighter = &simulation->fighters[player];
    /* 0x88005880: normal state 0/1 only, height <=32, and retain facing
     * while a >=16-high opponent is within 11 world pixels. Scripts can
     * explicitly turn crouch, attack and landing states independently. */
    if (fighter->combat_lock || fighter->animation > KI_ANIM_BACKWARD ||
        fighter->shadow_height_q8 > 8192) {
        return;
    }
    if (other->shadow_height_q8 >= 4096 && simulation->separation_distance_q8 < 2816) {
        return;
    }
    /* A very high launch makes screen X unstable near the fixed camera plane
     * and mirrors it behind the plane. Use the fighters' physical order there. */
    if (fixed_actor_projection(simulation) &&
        ki_fixed_projection_view(other->elevation_q8,
                                 simulation->camera_y_q8 ? simulation->camera_y_q8 : 218112)
                .depth <= 0.02f) {
        set_facing(simulation, player, fighter->x_q8 < other->x_q8 ? 1 : -1);
        return;
    }
    ki_simulation_face_opponent(simulation, player);
}

static void advance_walk_phase(KiFighter *fighter, int step) {
    if (!step) {
        fighter->walk_phase_q8 = 0;
        return;
    }
    int period = ki_fighter_walk_period_q8(fighter->character);
    int phase = fighter->walk_phase_q8 + step;
    if (phase <= 0) {
        phase += period;
    }
    if (phase >= period) {
        phase -= period;
    }
    /* Keep malformed checkpoint rates outside the pose table. */
    fighter->walk_phase_q8 = (unsigned)phase < (unsigned)period ? (uint16_t)phase : 0;
}

void ki_simulation_crouch_input(KiFighter *fighter, int direction) {
    if (direction) {
        fighter->push_notice = 0;
    } else if (fighter->push_notice) {
        --fighter->push_notice;
    }
    int step = ki_fighter_walk_step_q8(fighter->motion_rate);
    advance_walk_phase(fighter, direction ? (direction == fighter->facing ? step : -step) : 0);
}

void ki_simulation_resume_walk(KiSimulation *simulation, unsigned i, int direction,
                               unsigned speed_character) {
    retain_motion_axis(simulation, i);
    KiFighter *fighter = &simulation->fighters[i];
    KiAnimation animation = direction == 0                 ? KI_ANIM_IDLE
                            : direction == fighter->facing ? KI_ANIM_FORWARD
                                                           : KI_ANIM_BACKWARD;
    int step = ki_fighter_walk_step_q8(fighter->motion_rate);
    int phase_step = direction ? (animation == KI_ANIM_FORWARD ? step : -step) : 0;
    if (direction) {
        fighter->push_notice = 0;
    } else if (fighter->push_notice) {
        --fighter->push_notice;
        if (fighter->push_notice >= 5) {
            phase_step = -192;
            animation = KI_ANIM_BACKWARD;
        }
    }
    fighter->animation_tick = animation == fighter->animation ? fighter->animation_tick + 1 : 0;
    fighter->animation = animation;
    advance_walk_phase(fighter, phase_step);
    if (phase_step) {
        int frames = (fighter->character == 0 || fighter->character == 6) ? 16 : 15;
        fighter->walk_frame =
            (uint16_t)(fighter->character == 10  ? ((fighter->walk_phase_q8 >> 8) / 3) + 2
                       : fighter->character == 9 ? walk_spinal[fighter->walk_phase_q8 >> 8]
                       : fighter->character == 8 ? walk_riptor[fighter->walk_phase_q8 >> 8]
                       : fighter->character == 5 ? walk_thunder[fighter->walk_phase_q8 >> 8]
                       : (fighter->character == 3 || fighter->character == 7)
                           ? ((fighter->walk_phase_q8 >> 8) / 3) % 15 + 2
                           : ((fighter->walk_phase_q8 >> 8) / 3 +
                              (fighter->character == 1 ? 1 : 0)) %
                                     frames +
                                 1);
    }
    /* 02CFC..02D1C selects the speed table before the fighter VM.
     * 039C8 reloads identity for the walk phase, but 03A78..03AC0
     * still use the original speed on a mid-update morph. */
    /* 03AFC multiplies the selected signed speed by +40. Both cabinet
     * rates (208 and 320) produce integral Q8 steps before projection. */
    int speed =
        animation == KI_ANIM_FORWARD
            ? (speed_character == 9                                                    ? 400
               : speed_character == 2                                                  ? 576
               : speed_character == 3 || speed_character == 4 || speed_character == 10 ? 608
                                                                                       : 544)
            : (speed_character == 10 ? 512 : 384);
    int rate = fighter->motion_rate ? fighter->motion_rate : 208;
    step = direction * ((rate * speed) >> 8);
    /* 03b50–03b80 moves along actor74/78 even on flat stages. The
     * projected facing used to choose backwalk can oppose that world axis. */
    if (!projected(simulation) && fighter->motion_axis_x * fighter->facing * (i ? -1 : 1) < 0) {
        step = -step;
    }
    ki_simulation_move(simulation, i, step);
    /* 03BE4 skips clipping. Actor effects see the walk before the 020CC world pass. */
}

/* Free movement helpers; the coordinator owns their ordering. */
static void advance_vertical_motion(KiSimulation *simulation, KiFighter *fighter,
                                    int32_t motion_ground) {
    if (simulation->stage == KI1_STAGE_CASTLE_INTERIOR || simulation->stage == KI1_STAGE_CANYON ||
        fighter->elevation_q8 > motion_ground || fighter->velocity_y_q8 > 0) {
        int rate = fighter->motion_rate ? fighter->motion_rate : 208;
        int32_t velocity = fighter->velocity_y_q8 * 256 - fighter->gravity * rate;
        fighter->velocity_y_q8 = floor_shift(velocity, 8);
        fighter->elevation_q8 += (int32_t)(((int64_t)velocity * rate) >> 16);
    }
    /* Original 08754 clamps at the floor even when integration was skipped.
     * Recovery scripts can wait for negative vertical speed at zero height. */
    if (fighter->elevation_q8 <= motion_ground) {
        fighter->elevation_q8 = motion_ground;
        fighter->velocity_y_q8 = -1536;
    }
}

static void finish_reaction_landing(KiFighter *fighter, unsigned player, int32_t motion_ground) {
    if (fighter->reaction_landing && fighter->elevation_q8 - motion_ground <= 2048 &&
        fighter->velocity_y_q8 <= 0) {
        fighter->reaction_lock = false;
        fighter->reaction_landing = false;
        fighter->combat_lock = false;
        fighter->action_visual = false;
        fighter->impact_speed_q8 = fighter->impact_impulse_q8 = fighter->impact_decay_q8 = 0;
        start_landing(fighter, player, 0, 1);
    }
}

unsigned ki_simulation_jump_impulse(KiSimulation *simulation, unsigned player, int direction) {
    KiFighter *fighter = &simulation->fighters[player];
    int toward = fighter->facing;
    int travel = direction;
    if (arcade_flat_axis(simulation)) {
        const KiFighter *other = &simulation->fighters[1 - player];
        toward = other->screen_x_q16 < fighter->screen_x_q16 ? -1 : 1;
        /* 03350 selects the entry by screen side, then 033d0 copies the
         * retained axis. At close range it can point against that side. */
        int32_t axis = player ? -simulation->axis_x : simulation->axis_x;
        if (axis && (axis < 0) != (toward < 0)) {
            travel = -travel;
        }
    }
    bool backward = direction && direction != toward;
    fighter->velocity_y_q8 = direction ? 2688 : 2816;
    fighter->gravity = backward ? 168 : 152;
    fighter->velocity_x_q8 = travel * (backward ? 960 : 1024);
    retain_motion_axis(simulation, player); /* 033c8..033dc. */
    return !direction ? 0 : backward ? 2 : 1;
}

static void start_jump(KiSimulation *simulation, unsigned player, int direction) {
    KiFighter *fighter = &simulation->fighters[player];

    /* Neutral TJ and all Fulgore/Sabre jump roots set actor2E=1.
     * Directional TJ roots omit that write; landing replaces it with2. */
    fighter->animation = KI_ANIM_JUMP;
    fighter->crouching = false;
    fighter->reaction_landing = fighter->character != 0 || direction == 0;
    fighter->guard_interrupt = false;
    fighter->action_mask = fighter->command_mask = 63;
    fighter->push_notice = 0;
    fighter->walk_phase_q8 = 0;
    fighter->motion_group = fighter->character == 9   ? 42
                            : fighter->character == 8 ? 27
                            : fighter->character == 6 ? 16
                            : fighter->character == 5 ? 45
                            : fighter->character == 4 ? 23
                            : fighter->character == 2 ? 28
                            : fighter->character == 1 ? 40
                                                      : 13;
    fighter->motion_variant = ki_simulation_jump_impulse(simulation, player, direction);
    fighter->motion_controls = false;
    fighter->motion_glow = 0;
    fighter->motion_index = 0;
    fighter->motion_timer_q8 = 0;
    motion_advance(fighter, player);
}

static void start_crouch(KiFighter *fighter) {

    fighter->animation = KI_ANIM_CROUCH;
    fighter->crouching = true;
    fighter->guard_interrupt = true;
    fighter->action_mask = fighter->command_mask = 127;
    fighter->motion_controls = false;
    fighter->push_notice = 0;
    fighter->walk_phase_q8 = 0;
    fighter->motion_group = 11;
    fighter->motion_frame = fighter->character == 1 ? 3 : 1;
    fighter->motion_timer_q8 = 59;
    fighter->motion_glow = fighter->character == 7 ? 11 : 0;
}
