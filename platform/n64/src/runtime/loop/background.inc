/* The arena's background: sampling, scroll and what the fight does to it. */

enum { CAMERA_REST_Y_Q8 = 218112 };

/* How far a jump or a shake moved the camera. */
static int camera_rows(const KiSimulation *state) {
    return (state->camera_y_q8 - CAMERA_REST_Y_Q8) / 256;
}

static bool is_flat_stage(unsigned id) {
    switch (id) {
    case KI1_STAGE_BOXING_GYM:
    case KI1_STAGE_CASTLE_INTERIOR:
    case KI1_STAGE_CHICAGO_ALLEY:
    case KI1_STAGE_MOUNTAIN_TEMPLE:
    case KI1_STAGE_CASTLE_ENTRANCE:
    case KI1_STAGE_TIGER_SHRINE:
    case KI1_STAGE_MOUNTAIN_SHRINE:
    case KI1_STAGE_ALTAR:
    case KI1_STAGE_SKULL_CHAMBER:
    case KI1_STAGE_LAVA_BRIDGE:
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        return true;
    default:
        return false;
    }
}

/* Never read inactive flat state for layered/projected or excluded profiles.
 * Nearest whole-pixel sampling requires a matching loaded bank even when requested. */
static bool bg_sample_available(const KiN64ArenaRenderer *r) {
    if (!r || !r->loaded || !ki_arena_spec(r->arena) || !is_flat_stage(r->arena)) {
        return false;
    }
    return r->flat.arena == r->arena && ki_stage_nearest_available(&r->flat);
}

/* COARSE deliberately removes fine background motion. The simulation camera,
 * fighter projection and actual vertical shake retain their original values. */
static unsigned background_coarse_scroll(unsigned stage, unsigned requested) {
    if (background_coarse && stage == KI1_STAGE_MOUNTAIN_TEMPLE) {
        return requested & ~7u;
    }
    return requested;
}

static bool frame_has_shadow(const KiEffectsState *effects) {
    for (unsigned i = 2; i < 32; ++i) {
        if (effects->actors[i].type == 31 && effects->actors[i].frame) {
            return true;
        }
    }
    return false;
}

/* Whether no tint, flash or danger dialog changes the whole picture. */
static bool screen_effects_idle(void) {
    return !game.combat.finishing.tint && !game.combat.finishing.tint_target &&
           !game.combat.finishing.flash_draw && !game.combat.announcer.danger_dialog;
}
