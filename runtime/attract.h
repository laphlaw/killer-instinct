#pragma once
#include "movie.h"
#include "ultra64_timing.h"

typedef struct {
    unsigned id, asset, segments, frames, cadence, hold, x, y;
} KiAttractScene;

#ifdef KI_FRAME_EXPORT
extern KiAttractScene ki_attract_scenes[16];
#else
#include "build/generated/attract_data.h"
#endif

typedef struct {
    const uint8_t *data;
    size_t bytes;
    KiMoviePlayer player;
} KiAttractMedia;

enum { KI_ATTRACT_STORY_HOLD_CADENCE = 2 };

static inline unsigned ki_attract_scene_ticks(unsigned scene) {
    const KiAttractScene *s = &ki_attract_scenes[scene];
    /* The arcade biography's held image advances every two vblanks. */
    unsigned hold_cadence = scene >= 6 ? KI_ATTRACT_STORY_HOLD_CADENCE : 3;
    return s->id == 83 ? KI_ULTRA64_TICKS : s->frames * s->cadence + (s->hold + 1) * hold_cadence;
}

/* Source scene83 includes decoder-dependent frame spacing. Preserve measured
 * visible offsets; a fast native decoder must not collapse them to2ticks. */
static inline unsigned ki_attract_scene_frame(unsigned scene, unsigned tick) {
    const KiAttractScene *s = &ki_attract_scenes[scene];
    if (s->id == 83) {
        unsigned frame = 1;
        while (frame < KI_ULTRA64_FRAMES && tick >= ki_ultra64_frame_starts[frame]) {
            ++frame;
        }
        return frame;
    }
    unsigned frame = tick / s->cadence + 1;
    return frame > s->frames ? s->frames : frame;
}

static inline unsigned ki_attract_scene_frame_tick(unsigned scene, unsigned frame) {
    return ki_attract_scenes[scene].id == 83 ? ki_ultra64_frame_starts[frame]
                                             : frame * ki_attract_scenes[scene].cadence;
}

static inline unsigned ki_attract_story_step(unsigned scene, unsigned tick) {
    const KiAttractScene *movie = &ki_attract_scenes[scene];
    unsigned span = movie->frames * movie->cadence;
    return tick < span ? tick / movie->cadence
                       : movie->frames + (tick - span) / KI_ATTRACT_STORY_HOLD_CADENCE;
}

/* Preserve the opening. Later native cycles visit the original bio pairs in
 * source3daf8 order, followed by title85 and the existing native CPU demo.
 * Complete arcade operator/ranking/text clocks remain separate. */
enum { KI_ATTRACT_SCENES = 16, KI_ATTRACT_STREAMS = 19 };

static inline unsigned ki_attract_cycle_scene(unsigned cycle, unsigned index) {
    if (!cycle) {
        return index < 6 ? index : KI_ATTRACT_SCENES;
    }
    if (index < 2) {
        return 6 + ((cycle - 1) % 5) * 2 + index;
    }
    return index == 2 ? 5 : KI_ATTRACT_SCENES;
}

static inline unsigned ki_attract_media_ticks(unsigned cycle) {
    unsigned n = 0;
    for (unsigned i = 0;; ++i) {
        unsigned scene = ki_attract_cycle_scene(cycle, i);
        if (scene == KI_ATTRACT_SCENES) {
            break;
        }
        n += ki_attract_scene_ticks(scene);
    }
    return n;
}

int ki_attract_media_init(KiAttractMedia *, const void *, size_t);
int ki_attract_media_draw(KiAttractMedia *, unsigned cycle, unsigned tick, uint16_t *);
void ki_attract_media_events(const KiAttractMedia *, unsigned cycle, unsigned tick, unsigned now,
                             KiSoundSink, void *);

/* Complete positive3daf8 chronology up to the original-3 record browser.
 * Subsequent passes prepend the two titles surrounding the original demo.
 * Existing legacy APIs keep their original minimum-attract schedule. */
enum { KI_ATTRACT_ARCADE_BLANK = KI_ATTRACT_SCENES + 1 };

static inline unsigned ki_attract_arcade_scene(unsigned cycle, unsigned index) {
    static const unsigned sequence[] = {
        0, 1,  2,  3, KI_ATTRACT_ARCADE_BLANK, 4, 5, 2, 6, 7, 5, 8, 9, 5, 5, 10, 11, 5, 12, 13,
        5, 14, 15, 5};
    if (cycle) {
        if (index < 2) {
            return 5;
        }
        index -= 2;
    }
    return index < sizeof(sequence) / sizeof(*sequence) ? sequence[index] : KI_ATTRACT_SCENES;
}

static inline unsigned ki_attract_arcade_scene_ticks(unsigned cycle, unsigned scene) {
    if (scene == KI_ATTRACT_ARCADE_BLANK) {
        return 2;
    }
    if (!cycle && scene >= 6) {
        const KiAttractScene *s = &ki_attract_scenes[scene];
        return s->frames * s->cadence + 11 * 3;
    }
    return ki_attract_scene_ticks(scene);
}

static inline unsigned ki_attract_arcade_ticks(unsigned cycle) {
    unsigned ticks = 0;
    for (unsigned i = 0;; ++i) {
        unsigned scene = ki_attract_arcade_scene(cycle, i);
        if (scene == KI_ATTRACT_SCENES) {
            return ticks;
        }
        ticks += ki_attract_arcade_scene_ticks(cycle, scene);
    }
}

/* Source-4 pauses: ordinal0 before bio91, ordinal1 after the first post-records
 * title on later passes. Host resumes media at the same tick after the demo. */
static inline unsigned ki_attract_arcade_demo_tick(unsigned cycle, unsigned ordinal) {
    if (ordinal > 1 || (!cycle && ordinal == 1)) {
        return ~0u;
    }
    unsigned ticks = 0, limit = ordinal == 1 ? 1 : 14 + (cycle ? 2 : 0);
    for (unsigned i = 0; i < limit; ++i) {
        ticks += ki_attract_arcade_scene_ticks(cycle, ki_attract_arcade_scene(cycle, i));
    }
    return ticks;
}

int ki_attract_arcade_draw(KiAttractMedia *, unsigned cycle, unsigned tick, uint16_t *);
void ki_attract_arcade_events(const KiAttractMedia *, unsigned cycle, unsigned tick, unsigned now,
                              KiSoundSink, void *);
unsigned ki_attract_arcade_scene_at(unsigned cycle, unsigned *tick);
#include "selection.h"
void ki_attract_arcade_overlay(KiSelection *, uint16_t *, unsigned cycle, unsigned tick,
                               unsigned credits, unsigned start_price, unsigned continue_price);
void ki_attract_home_overlay(KiSelection *, uint16_t *, unsigned cycle, unsigned tick);
void ki_attract_home_overlay_rgba(KiSelection *, uint16_t *, unsigned cycle, unsigned tick);

/* Predecoded KI1 hosts share scene timing and cues without allocating a decoder. */
unsigned ki_attract_scene_at(unsigned cycle, unsigned *tick);
void ki_attract_sound_events(unsigned cycle, unsigned tick, unsigned now, KiSoundSink, void *);
