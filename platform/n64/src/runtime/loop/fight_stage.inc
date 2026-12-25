/* Arenas that compose a whole frame, and the copy that lets fighters prepare early. */

static bool copy_backdrop_with_fighter_prepare(const uint16_t *source, surface_t *frame,
                                               const KiGame *state) {
    rspq_syncpoint_t copied;
    if (!stage_decode_rsp_queue_published_copy(source, frame->buffer, &copied)) {
        return false;
    }
    rspq_flush();
    ki_fighters_prepare_early(frame, state);
    /* Tint and actor painters start only once the display buffer is complete.
     * Fighter index work queued after the marker keeps its existing waits. */
    rspq_syncpoint_wait(copied);
    return true;
}

/* Whether the hit flash is solid, and this buffer can take it as one fill. */
static bool solid_flash(const surface_t *fb) {
    return !options_open && !ki_feedback_region_mode && game.combat.finishing.flash_draw >= 29 &&
           !KI_SURFACE_BGR(fb) && !((uintptr_t)fb->buffer & 15) && fb->width == 320 &&
           fb->height == 240 && fb->stride == 640;
}

static bool compose_arena_frame(KiN64ArenaRenderer *stage, surface_t *fb) {
    const bool flash = solid_flash(fb);
    /* Canyon and Coliseum normally paint into BGR before converting.
     * Keep that format for fighter preparation and fill RGBA directly. */
    bool skip_layered = flash && (arena == KI1_STAGE_CANYON || arena == KI1_STAGE_COLISEUM) &&
                        stage->loaded && stage->coliseum.bgr &&
                        stage->coliseum.initial.original_stage == arena &&
                        simulation->stage == arena && game.layered_scene.initialized &&
                        (arena != KI1_STAGE_CANYON || game.canyon_scene.initialized);
    /* Normal Desert Rooftop and Sky Platform paint the fighters and solid flash last.
     * Fall scenes have a different painter order and retain their path. */
    bool skip_projected = flash && stage->loaded && simulation->stage == arena &&
                          !simulation->stage_fall_scene.disabled &&
                          ((arena == KI1_STAGE_DESERT_ROOFTOP && stage->projected &&
                            game.projected_scene8.initialized) ||
                           (arena == KI1_STAGE_SKY_PLATFORM && stage->sky_platform &&
                            stage->sky_platform->mode == 1 && game.projected_scene.initialized));
    /* Castle Rooftop can draw geometry or lightning after the actor pass.
     * Admit only branches where the actors' solid fill is last. */
    bool skip_castle_rooftop =
        flash && arena == KI1_STAGE_CASTLE_ROOFTOP && stage->loaded && simulation->stage == arena &&
        stage->castle_rooftop && stage->castle_rooftop->bgr && stage->castle_rooftop->ready &&
        game.projected_scene6.initialized && !simulation->stage_fall_scene.disabled &&
        ((ki_castle_rooftop_layer(KI_CASTLE_ROOFTOP_LIGHTNING) &&
          game.projected_flash.draw_level == 10) ||
         (!game.projected_flash.draw_level && game.projected_scene6.order[8] == 8));
    ki_n64_layered_clear_hud_target();
    if (perf_capture && arena == KI1_STAGE_CANYON) {
        ki_canyon_render_path = KI_CANYON_PATH_UNKNOWN;
    }
    if (skip_projected) {
        ki_fighters_present(&game);
        ki_fighters_prepare_draw(fb, simulation);
        ki_hit_effects_draw_us = 0;
        ki_fighters_flash(fb, game.combat.finishing.flash_draw);
        return true;
    }
    if (skip_layered || skip_castle_rooftop) {
        if (perf_capture && arena == KI1_STAGE_CANYON) {
            ki_canyon_render_path = KI_CANYON_PATH_WORLD_SKIPPED;
        }
        if (skip_castle_rooftop) {
            assert(ki_projected_scene6_valid(&game.projected_scene6, 1) &&
                   ki_projected_flash_valid(&game.projected_flash));
        }
        uint16_t *pixels = skip_castle_rooftop ? stage->castle_rooftop->bgr : stage->coliseum.bgr;
        surface_t bgr = ki_n64_cpu_surface(pixels, 1);
        ki_fighters_present(&game);
        ki_fighters_prepare_draw(&bgr, simulation);
        ki_hit_effects_draw_us = 0;
        ki_fighters_flash(fb, game.combat.finishing.flash_draw);
        return true;
    }
    if (deferred_audio) {
        if (arena == KI1_STAGE_COLISEUM) {
            ki_n64_coliseum_after_rdp_submit(finish_deferred_audio);
        } else if (arena == KI1_STAGE_CANYON) {
            ki_n64_canyon_after_sky_submit(finish_deferred_audio);
        } else {
            ki_desert_rooftop_rdp_after_submit(finish_deferred_audio);
        }
    }
    return ki_n64_arena_compose_live(stage, fb, &game);
}
