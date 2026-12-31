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

/* v1.5d, default CPU in MAME. Count consecutive vblanks at each movie
 * counter value from zero on the first pass. Decode time stretches some
 * pictures beyond the nominal two ticks. Reuse the same runs for seeking,
 * text and audio, even when a host skips drawing an intermediate frame. */
typedef struct {
    uint8_t frames, ticks;
} KiAttractPictureRun;

static inline const KiAttractPictureRun *ki_attract_picture_runs(unsigned scene) {
    static const KiAttractPictureRun nintendo[] = {
        {187, 2}, {12, 3}, {1, 5}, {1, 3}, {7, 4}, {1, 3}, {1, 2}, {0, 0}};
    static const KiAttractPictureRun title[] = {{18, 3}, {74, 2}, {15, 3}, {39, 2}, {0, 0}};
    static const KiAttractPictureRun stories[][18] = {
        {{2, 2}, {1, 3}, {5, 2}, {2, 3}, {1, 2}, {1, 4}, {19, 3}, {1, 2}, {8, 3},
         {3, 2}, {1, 3}, {2, 2}, {8, 3}, {4, 2}, {1, 4}, {1, 2}, {30, 3}},
        {{101, 3}, {11, 2}, {39, 3}},
        {{113, 2}},
        {{1, 2}, {1, 4}, {59, 3}, {11, 2}, {13, 3}, {1, 2}},
        {{97, 3}},
        {{34, 3}, {1, 2}, {1, 4}, {1, 3}, {7, 2}, {3, 3}, {42, 2}, {2, 3}, {7, 2}},
        {{37, 3}, {3, 2}, {3, 3}, {19, 2}, {1, 4}, {20, 3}},
        {{61, 3}},
        {{40, 3}, {1, 2}, {1, 4}, {39, 3}},
        {{100, 3}},
    };
    if (scene >= 6) {
        return stories[scene - 6];
    }
    return scene == 3 ? nintendo : scene == 5 ? title : NULL;
}

static inline unsigned ki_attract_scene_frame(unsigned scene, unsigned tick) {
    const KiAttractScene *s = &ki_attract_scenes[scene];
    unsigned frame = 0;
    if (s->id == 83) {
        while (frame + 1 < KI_ULTRA64_FRAMES && tick >= ki_ultra64_frame_starts[frame + 1]) {
            ++frame;
        }
        return frame + 1;
    }
    const KiAttractPictureRun *run = ki_attract_picture_runs(scene);
    if (!run) {
        frame = tick / s->cadence;
    } else {
        while (run->frames) {
            unsigned span = run->frames * run->ticks;
            if (tick < span) {
                return frame + tick / run->ticks + 1;
            }
            tick -= span;
            frame += run->frames;
            ++run;
        }
    }
    return frame < s->frames ? frame + 1 : s->frames;
}

static inline unsigned ki_attract_scene_frame_tick(unsigned scene, unsigned frame) {
    const KiAttractScene *s = &ki_attract_scenes[scene];
    if (s->id == 83) {
        return ki_ultra64_frame_starts[frame];
    }
    const KiAttractPictureRun *run = ki_attract_picture_runs(scene);
    if (!run) {
        return frame * s->cadence;
    }
    unsigned tick = 0;
    while (run->frames && frame > run->frames) {
        tick += run->frames * run->ticks;
        frame -= run->frames;
        ++run;
    }
    return tick + frame * run->ticks;
}

/* Cold boot scene lengths in arcade vblanks, including the still at the end.
 * The two blank ticks before Ultra 64 are counted separately. */
static inline unsigned ki_attract_scene_ticks(unsigned scene) {
    static const unsigned short opening[] = {307, 256, 246, 457, KI_ULTRA64_TICKS, 369};
    if (scene < 6) {
        return opening[scene];
    }
    const KiAttractScene *s = &ki_attract_scenes[scene];
    return ki_attract_scene_frame_tick(scene, s->frames) +
           (s->hold + 1) * KI_ATTRACT_STORY_HOLD_CADENCE;
}

static inline unsigned ki_attract_story_step(unsigned scene, unsigned tick) {
    const unsigned frames = ki_attract_scenes[scene].frames;
    const unsigned span = ki_attract_scene_frame_tick(scene, frames);
    return tick < span ? ki_attract_scene_frame(scene, tick) - 1
                       : frames + (tick - span) / KI_ATTRACT_STORY_HOLD_CADENCE;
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
        /* The first pass shows only the short biography captions. */
        static const unsigned short short_story[] = {276, 465, 249, 269, 314,
                                                     261, 251, 205, 266, 323};
        return short_story[scene - 6];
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
