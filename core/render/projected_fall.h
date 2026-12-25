/* The stage-fall sequence on the rooftops and Sky Platform: per-stage
 * parameters, who may fall, and the scrolling fall scene. */

#ifndef KI_PROJECTED_FALL_H
#define KI_PROJECTED_FALL_H
#include <stdint.h>
#include "core/stages.h"

/* v1.5d 15bb4/15d98: the bundle root's +44 picks one ten-word record at
 * 0x88035d40. These are per-stage drawing parameters; the rest of the fall
 * is elsewhere. Sector data stays in the assets. */
typedef struct {
    int32_t background_repeats, camera_y_offset, stop_height;
    int32_t actor_y_limit, body_mode, overlay_y, overlay_rate_shift;
    int32_t asset_sector, asset_sectors, impact_sound;
} KiProjectedFallParameters;

static inline const KiProjectedFallParameters *ki_projected_fall_parameters(unsigned stage) {
    static const KiProjectedFallParameters parameters[4] = {
        {0, 0, 700000, 360, 180, 220, 1, 115358, 224, 1525},
        {9, 185000, -800000, 200, 150, 270, 2, 115134, 224, 1271},
        {0, 0, 700000, 360, 190, 220, 1, 179488, 295, 1525},
        {0, 0, -800000, 360, 200, 600, 2, 179783, 168, 1130},
    };
    return stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_SKY_PLATFORM
               ? &parameters[stage - KI1_STAGE_CASTLE_ROOFTOP]
               : 0;
}

/* Draw only the falling fighter after geometry that can cover the survivor. */
enum { KI_PROJECTED_ACTORS_FALL_VICTIM = 1u << 4 };

/* Castle Rooftop, Desert Rooftop and Sky Platform share a deck at world Y=14. */
static inline int ki_projected_fall_below_deck(uint32_t fall_ticks, float camera_height) {
    return fall_ticks && camera_height < 14.0f;
}

/* Immutable overlay-group headers from the four original fall packets. */
static inline unsigned ki_projected_fall_overlay_frames(unsigned stage) {
    static const unsigned frames[4] = {31, 23, 26, 23};
    return stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_SKY_PLATFORM
               ? frames[stage - KI1_STAGE_CASTLE_ROOFTOP]
               : 0;
}

/* 08794–088dc: remaining gates (clock, qualifying contact, impact flag,
 * crossing the clipped boundary) belong to the caller. Sky9 differs from the
 * three rooftops: it does not require zero life on the final bar. */
static inline int ki_projected_fall_life_allowed(unsigned stage, unsigned second_bar,
                                                 unsigned life) {
    return stage >= KI1_STAGE_CASTLE_ROOFTOP && stage <= KI1_STAGE_SKY_PLATFORM &&
           (stage == KI1_STAGE_SKY_PLATFORM || (second_bar && !life));
}

/* The state 1457c..148b4 updates each tick. Drawing reads values saved before
 * and after the update, so skipping frames does not advance scroll, shake or
 * overlay. The caller moves the actors and handles the stream and result. */
typedef struct {
    int16_t actor_y, scroll, phase, overlay_clock;
    uint8_t initialized, disabled, shake, sounded;
    int16_t draw_scroll, draw_shake, draw_y, draw_overlay_frame;
    uint8_t draw_background, draw_body, draw_overlay;
} KiProjectedFallScene;

static inline void ki_projected_fall_scene_reset(KiProjectedFallScene *s) {
    *s = (KiProjectedFallScene){.scroll = -1200};
}

/* Returns the original once-only impact cue, or zero. overlay_frames comes
 * from the immutable stage asset's frame table, not from render calls. */
static inline unsigned ki_projected_fall_scene_tick(KiProjectedFallScene *s,
                                                    const KiProjectedFallParameters *p,
                                                    unsigned overlay_frames) {
    static const int16_t offsets[12] = {640,  -1280, 1280, -1280, 1920, -1920,
                                        3200, -3200, 3200, -3200, 3840, 0};
    if (!s->disabled) {
        return 0;
    }
    s->initialized = 1;
    if (s->phase == 1) {
        s->shake = 40;
    }
    int scroll = s->scroll;
    s->draw_background = 0;
    if (scroll >= 240) {
        if (s->phase < 5) {
            ++s->phase;
        }
        s->draw_background = 1;
        scroll = 0;
    }
    s->draw_shake = 0;
    if (s->shake) {
        --s->shake;
        s->draw_shake = offsets[s->shake >> 2];
    }
    s->draw_scroll = scroll < 0 ? 0 : scroll;
    unsigned cue = 0;
    if (s->scroll < 240) {
        s->scroll += 30;
    } else if (!s->sounded) {
        s->sounded = 1;
        cue = p->impact_sound;
    }
    s->draw_body = s->draw_overlay = 0;
    if (s->scroll >= 0) {
        int y = s->actor_y - s->scroll;
        if (y >= p->actor_y_limit) {
            y = p->actor_y_limit;
            s->actor_y = y + s->scroll;
        }
        s->draw_y = y;
        s->draw_body = 1;
        s->actor_y += 60;
        if (s->scroll >= 240 && overlay_frames >= 2) {
            unsigned index = (unsigned)s->overlay_clock >> p->overlay_rate_shift;
            if (index < overlay_frames - 2) {
                ++s->overlay_clock;
                s->draw_overlay = 1;
            } else if (p->overlay_rate_shift == 2) {
                s->draw_overlay = 1;
            }
            s->draw_overlay_frame = (int16_t)index;
        }
    }
    return cue;
}
#endif
