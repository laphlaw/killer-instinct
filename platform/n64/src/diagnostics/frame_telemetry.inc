/* Periodic log rows of the main loop. The automated checks parse them, so keep
 * their names, fields and order. */

static void report_schedule(GameLoop *loop) {
    if (KI_SESSION_TELEMETRY(loop->frame_count % 60 == 0) &&
        loop->last_sched_frame != loop->frame_count) {
        loop->last_sched_frame = loop->frame_count;
        debugf("SCHED frame=%u tick=%u debt_ticks=%llu\n", loop->frame_count,
               (unsigned)simulation->tick,
               (unsigned long long)(loop->clock.accumulator / loop->clock.tick_denominator));
    }
}

static void report_session(const GameLoop *loop) {
    debugf("SESSION frame=%u tick=%u phase=%u phase_tick=%u game_tick=%u character1=%u "
           "character2=%u palette1=%u palette2=%u result_owner=%u result_ticks=%u result_delay=%u "
           "mode=%u bout=%u clock=%u timer=%u timer_fraction=%u score_bank1=%u score_bank2=%u\n",
           loop->frame_count, frontend.session.ticks, frontend.session.phase,
           frontend.session.phase_ticks, (unsigned)simulation->tick, characters[0], characters[1],
           frontend.palette_ids[0], frontend.palette_ids[1], game.combat.finishing.result_owner,
           game.combat.finishing.result_ticks, game.combat.finishing.delay, frontend.session.mode,
           frontend.session.bout, frontend.session.clock_ticks, game.hud.timer,
           game.hud.timer_fraction, frontend.session.score[0], frontend.session.score[1]);
}

static void report_cpu_input(const GameLoop *loop) {
    debugf("CPU_INPUT frame=%u tick=%u original_cpu=%u cpu_mask=%u effective1=%u effective2=%u "
           "rng=%u\n",
           loop->frame_count, (unsigned)simulation->tick, cpu_p2, game.combat.cpu_mask,
           effective_held[0], effective_held[1], (unsigned)original_cpu.rng_state);
}

static void report_practice_clock(const GameLoop *loop) {
    debugf("PRACTICE_CLOCK tick=%u visible=%u seconds=%u fraction=%u result_mode=%u "
           "result_ticks=%u breaker_power=%u charges=%u\n",
           (unsigned)simulation->tick, game.hud.timer_visible, game.hud.timer,
           game.hud.timer_fraction, game.combat.result_mode, game.combat.finishing.result_ticks,
           loop->player_menu.practice.breaker_power, game.combat.commands[0].charge_count);
}

static void report_fight(const GameLoop *loop, const GameFrame *frame, unsigned now_vi,
                         unsigned total_us) {
    debugf(
        "KI frame=%u tick=%u vi=%u dvi=%u p1x=%ld p2x=%ld p1y=%ld p2y=%ld vy1=%ld vy2=%ld "
        "airborne1=%d airborne2=%d crouch1=%d crouch2=%d cam_y=%ld cam=%ld scroll=%u pad1=%d "
        "pad2=%d up1=%d up2=%d down1=%d down2=%d buttons1=%u buttons2=%u demo=%u profile=%d "
        "boxes=%d polygons=%u g1=%u f1=%u g2=%u f2=%u us=%u interval_us=%u cpu_us=%u prepare_us=%u "
        "acquire_us=%u draw_us=%u sprite_us=%u overlay_us=%u transfer_us=%u decode_us=%u "
        "transfer_bytes=%u cache_misses=%u transfer_total=%u max_transfer_us=%u hits1=%u hits2=%u "
        "confirm1=%u confirm2=%u action1=%u action2=%u active1=%u active2=%u combat_error1=%u "
        "combat_error2=%u hitlife1=%u hitlife2=%u timer1=%d timer2=%d refs_us=%u rsp_us=%u "
        "warp_us=%u prior_wait_us=%u hud_us=%u life1=%u life2=%u bar1=%u bar2=%u reaction1=%u "
        "reaction2=%u danger1=%u danger2=%u damage=%u hit_serial=%u defeated1=%u defeated2=%u "
        "score1=%u score2=%u effects_us=%u effects_active=%u effects_peak=%u effects_error=%u "
        "guard1=%u guard2=%u stage=%u character1=%u character2=%u render_scroll=%u\n",
        loop->frame_count, (unsigned)simulation->tick, now_vi, now_vi - loop->last_vi,
        (long)simulation->fighters[0].x_q8, (long)simulation->fighters[1].x_q8,
        (long)simulation->fighters[0].elevation_q8, (long)simulation->fighters[1].elevation_q8,
        (long)simulation->fighters[0].velocity_y_q8, (long)simulation->fighters[1].velocity_y_q8,
        simulation->fighters[0].airborne, simulation->fighters[1].airborne,
        simulation->fighters[0].crouching, simulation->fighters[1].crouching,
        (long)simulation->camera_y_q8, (long)simulation->camera_x_q8, simulation->scroll,
        frame->input[0].direction, frame->input[1].direction, frame->input[0].up,
        frame->input[1].up, frame->input[0].down, frame->input[1].down, frame->input[0].attacks,
        frame->input[1].attacks, loop->debug.demo, loop->debug.profile, loop->debug.boxes,
        frame->shape_count, ki_fighter_group(0), ki_fighter_frame(0), ki_fighter_group(1),
        ki_fighter_frame(1), total_us, frame->interval_us, frame->cpu_us, frame->prepare_us,
        frame->acquire_us, frame->draw_us, frame->sprite_us, frame->overlay_us,
        ki_fighters_last_transfer_us, ki_fighters_last_decode_us, ki_fighters_last_transfer_bytes,
        ki_fighters_cache_misses, ki_fighters_transfer_total_bytes, ki_fighters_max_transfer_us,
        game.combat.players[0].hits, game.combat.players[1].hits,
        game.combat.players[0].confirm_ticks, game.combat.players[1].confirm_ticks,
        game.combat.players[0].action, game.combat.players[1].action, game.combat.players[0].active,
        game.combat.players[1].active, game.combat.players[0].error, game.combat.players[1].error,
        game.combat.players[0].hit_life, game.combat.players[1].hit_life,
        game.combat.players[0].timer_q8, game.combat.players[1].timer_q8,
        (unsigned)loop->stage.flat.metrics.references_us,
        (unsigned)loop->stage.flat.metrics.rsp_completed_us,
        (unsigned)loop->stage.flat.metrics.warp_completed_us,
        (unsigned)loop->stage.flat.metrics.prior_gpu_wait_us, frame->hud_us,
        game.combat.vitals[0].life_q8, game.combat.vitals[1].life_q8,
        game.combat.vitals[0].second_bar, game.combat.vitals[1].second_bar,
        game.combat.players[0].reaction, game.combat.players[1].reaction,
        game.combat.vitals[0].danger, game.combat.vitals[1].danger, game.combat.hit_event.damage_q8,
        game.combat.hit_event.serial, game.combat.vitals[0].defeated,
        game.combat.vitals[1].defeated, game.combat.vitals[0].score, game.combat.vitals[1].score,
        ki_hit_effects_draw_us, game.effects.active, game.effects.peak, game.effects.errors,
        game.combat.guards[0].active, game.combat.guards[1].active, simulation->stage,
        characters[0], characters[1], frame->render_scroll);
}

static void report_performance(const GameLoop *loop, const GameFrame *frame, unsigned now_vi,
                               unsigned total_us) {
    debugf("KI_PERF frame=%u tick=%u phase=%u stage=%u vi=%u dvi=%u interval_us=%u us=%u cpu_us=%u "
           "sprite_us=%u draw_us=%u hud_us=%u combat_error1=%u combat_error2=%u effects_error=%u "
           "defeated1=%u defeated2=%u\n",
           loop->frame_count, (unsigned)simulation->tick, frontend.session.phase, simulation->stage,
           now_vi, now_vi - loop->last_vi, frame->interval_us, total_us, frame->cpu_us,
           frame->sprite_us, frame->draw_us, frame->hud_us, game.combat.players[0].error,
           game.combat.players[1].error, game.effects.errors, game.combat.vitals[0].defeated,
           game.combat.vitals[1].defeated);
}

static void report_resources(GameLoop *loop) {
    unsigned ca[8];
    ki_n64_ember_density_stats(ca);
    debugf("CINDER_AMBIENT_STATS frame=%u tick=%u arena=%u half=%u eligible=%u drawn=%u skipped=%u "
           "type1_retained=%u type3_retained=%u odd_skipped=%u even_skipped=%u\n",
           loop->frame_count, (unsigned)simulation->tick, arena, ca[0], ca[1], ca[2], ca[3], ca[4],
           ca[5], ca[6], ca[7]);
    unsigned gg[5];
    ki_n64_glow_stats(gg);
    debugf("GLAC_GLOW_STATS frame=%u tick=%u arena=%u on=%u eligible=%u drawn=%u skipped=%u "
           "ordinary_body=%u\n",
           loop->frame_count, (unsigned)simulation->tick, arena, gg[0], gg[1], gg[2], gg[3], gg[4]);
    ki_n64_audio_report(loop->frame_count, (unsigned)simulation->tick);
    loop->last_audio_tick = (unsigned)simulation->tick;
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("HEAP frame=%u used=%d free=%d fragmented=%d\n", loop->frame_count, heap.used, heap.free,
           heap.fragmented);
}

static void report_frame(GameLoop *loop, const GameFrame *frame) {
    const bool due = KI_SESSION_TELEMETRY(loop->frame_count % KI_N64_TELEMETRY_PERIOD == 0);
    if (due && frontend.active) {
        report_session(loop);
    }
    if (due) {
        report_cpu_input(loop);
    }
    if (due && loop->player_menu.practice.active) {
        report_practice_clock(loop);
    }
    const unsigned now_vi = vi_count;
    const unsigned total_us = TIMER_MICROS(get_ticks() - frame->start);
    if (frame->hash_edge || due) {
        report_fight(loop, frame, now_vi, total_us);
    }
    if (KI_N64_TELEMETRY_PERIOD > 1 &&
        KI_SESSION_TELEMETRY(!loop->usb_log || loop->frame_count % 60 == 0)) {
        report_performance(loop, frame, now_vi, total_us);
    }
    if (KI_SESSION_TELEMETRY(loop->frame_count % 60 == 0)) {
        report_resources(loop);
    }
    loop->last_vi = now_vi;
}
