/* Which movie or still picture the front end shows, so a held picture is drawn once. */

typedef struct {
    unsigned cycle, scene, picture;
    bool active, versus, attract, ending;
    unsigned prepare; /* 1 + the logo to load under this held picture */
} OpeningPicture;

enum {
    CART_CREDITS_PICTURE = 71,
    CART_VICTORY_PICTURE,
    CART_LADDER_HOLD_PICTURE,
    CART_EXTRAS_VERSUS_PICTURE
};

static bool cart_home_attract(const KiN64Frontend *f) {
    return f->active && f->session.home_attract && f->session.phase == KI_SESSION_ATTRACT_MOVIE;
}

static OpeningPicture opening_picture(const KiN64Frontend *f) {
    unsigned tick, cycle;
    if (ki_n64_frontend_credits_tick(f, &tick)) {
        return (OpeningPicture){.scene = CART_CREDITS_PICTURE, .picture = tick, .active = true};
    }
    unsigned character, frame;
    if (ki_n64_frontend_extras_portrait(f, &character, &tick)) {
        return (OpeningPicture){.scene = CART_EXTRAS_VERSUS_PICTURE,
                                .cycle = character,
                                .picture = tick / 2,
                                .active = true,
                                .versus = true};
    }
    if (ki_n64_frontend_extras_victory(f, &character, &frame)) {
        return (OpeningPicture){
            .scene = CART_VICTORY_PICTURE, .cycle = character, .picture = frame, .active = true};
    }
    if (f->active && f->media && f->session.phase == KI_SESSION_VICTORY_MOVIE) {
        return (OpeningPicture){.scene = CART_VICTORY_PICTURE,
                                .cycle = f->session.characters[f->session.winner],
                                .picture = f->session.phase_ticks / KI_MOVIE_VICTORY_FRAME_TICKS,
                                .active = true};
    }
    if (f->active && f->frames && f->session.phase == KI_SESSION_LADDER &&
        !f->session.ladder_scroll) {
        return (OpeningPicture){.scene = CART_LADDER_HOLD_PICTURE,
                                .cycle = f->selection.animation[0] / 4,
                                .picture = f->selection.animation[1] / 4,
                                .active = true};
    }
    if (f->active && f->frames &&
        (f->session.phase == KI_SESSION_VERSUS_MOVIE ||
         f->session.phase == KI_SESSION_MATCH_LOAD)) {
        unsigned side = ki_session_fight_side(&f->session, 0);
        return (OpeningPicture){
            .cycle = f->session.characters[side],
            .scene = f->session.characters[side ^ 1],
            .picture =
                f->session.phase == KI_SESSION_MATCH_LOAD ? UINT32_MAX : f->session.phase_ticks / 2,
            .active = true,
            .versus = true,
        };
    }
    unsigned local = 0;
    const KiEndingSceneInfo *ending = ki_n64_frontend_ending_scene(f, &local);
    if (ending) {
        const unsigned rate = ki_n64_cart64_movie_rate(f->media, ki_ending_clip_index(ending->id));
        const unsigned span = ending->frames * ending->cadence;
        const unsigned picture = local < span ? local / (ending->cadence / rate)
                                              : ending->frames * rate + (local - span) / 3;
        return (OpeningPicture){
            .scene = ending->id, .picture = picture, .active = true, .ending = true};
    }
    if (!ki_n64_frontend_extras_attract(f, &cycle, &tick)) {
        if (!cart_home_attract(f)) {
            return (OpeningPicture){0};
        }
        tick = f->session.phase_ticks;
        cycle = f->session.attract_cycle;
    }
    const unsigned absolute = tick;
    unsigned scene = ki_attract_arcade_scene_at(cycle, &tick);
    if (scene == KI_ATTRACT_ARCADE_BLANK && !f->extras_open) {
        /* Submit the two-tick blank once, leaving a buffer for Ultra 64. */
        return (OpeningPicture){.cycle = cycle, .scene = scene, .active = true, .attract = true};
    }
    if (scene >= KI_ATTRACT_SCENES) {
        return (OpeningPicture){0};
    }
    /* The last ticks before a logo hold this picture while the logo loads. */
    unsigned prepare = 0;
    const unsigned length = ki_attract_arcade_scene_ticks(cycle, scene);
    const unsigned after = absolute - tick + length;
    unsigned next_tick = after;
    unsigned next = ki_attract_arcade_scene_at(cycle, &next_tick);
    if (!f->extras_open && next == KI_ATTRACT_ARCADE_BLANK && ki_n64_nintendo_hold(scene, tick)) {
        next_tick = after + ki_attract_arcade_scene_ticks(cycle, next);
        next = ki_attract_arcade_scene_at(cycle, &next_tick);
        return (OpeningPicture){.cycle = cycle,
                                .scene = KI_ATTRACT_ARCADE_BLANK,
                                .active = true,
                                .attract = true,
                                .prepare = ki_n64_opening_scene(next) ? next + 1 : 0};
    }
    if (!f->extras_open && next < KI_ATTRACT_SCENES && ki_n64_opening_scene(next) &&
        length > KI_N64_OPENING_LEAD && tick + KI_N64_OPENING_LEAD >= length) {
        tick = length - KI_N64_OPENING_LEAD - 1;
        prepare = next + 1;
    }
    /* A held biography picture is redrawn when its text advances. */
    unsigned picture =
        scene >= 6 ? ki_attract_story_step(scene, tick) : ki_attract_scene_frame(scene, tick);
    if (ki_n64_opening_scene(scene)) {
        picture = ki_n64_opening_picture(scene, tick);
    }
    return (OpeningPicture){
        .cycle = cycle,
        .scene = scene,
        .picture = picture,
        .active = true,
        .attract = true,
        .prepare = prepare,
    };
}
