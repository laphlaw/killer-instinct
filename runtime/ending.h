#pragma once
#include "movie.h"
#include "selection.h"
#include "core/audio/sound.h"

typedef struct {
    unsigned id, asset, segments, frames, cadence, hold, x, y, x1, y1, clear;
} KiEndingSceneInfo;

#ifdef KI_FRAME_EXPORT
extern unsigned ki_ending_lists[11][7];
extern KiEndingSceneInfo ki_ending_scenes[32];
extern KiEndingSceneInfo ki_boss_scenes[6];
#else
#include "build/generated/ending_data.h"
#endif

/* Native cadence deliberately provisional; source clocks/loading/fades remain open.
 * All timeline decisions occur on session ticks, independent of decoder caches. */
enum {
    KI_ENDING_CHARACTERS = sizeof ki_ending_lists / sizeof *ki_ending_lists,
    KI_ENDING_SCENES = sizeof ki_ending_scenes / sizeof *ki_ending_scenes,
    KI_ENDING_MOVIE_CLIPS = 6 + KI_ENDING_SCENES
};

static inline unsigned ki_ending_count(unsigned ch) {
    return ch < KI_ENDING_CHARACTERS ? ki_ending_lists[ch][0] : 0;
}

static inline unsigned ki_ending_clip_index(unsigned id) {
    return id - 32 - (id > 67);
}

static inline const KiEndingSceneInfo *ki_ending_clip(unsigned index) {
    if (index < 6) {
        return &ki_boss_scenes[index];
    }
    return index < KI_ENDING_MOVIE_CLIPS ? &ki_ending_scenes[index - 6] : NULL;
}

static inline const KiEndingSceneInfo *ki_ending_source_scene(unsigned id) {
    return id >= 32 && id <= 70 && id != 67 ? ki_ending_clip(ki_ending_clip_index(id)) : NULL;
}

static inline const KiEndingSceneInfo *ki_ending_scene(unsigned ch, unsigned index) {
    return index < ki_ending_count(ch) ? ki_ending_source_scene(ki_ending_lists[ch][index + 1])
                                       : NULL;
}

static inline unsigned ki_ending_scene_ticks(const KiEndingSceneInfo *s) {
    return s ? s->frames * s->cadence + (s->hold + 1) * 3 : 0;
}

static inline unsigned ki_ending_picture_step(const KiEndingSceneInfo *scene, unsigned local) {
    unsigned span = scene->frames * scene->cadence;
    return local < span ? local / scene->cadence : scene->frames + (local - span) / 3;
}

static inline unsigned ki_ending_ticks(unsigned ch) {
    unsigned n = 0;
    for (unsigned i = 0; i < ki_ending_count(ch); ++i) {
        n += ki_ending_scene_ticks(ki_ending_scene(ch, i));
    }
    return n;
}

static inline const KiEndingSceneInfo *ki_ending_at(unsigned ch, unsigned tick, unsigned *local) {
    for (unsigned i = 0; i < ki_ending_count(ch); ++i) {
        const KiEndingSceneInfo *s = ki_ending_scene(ch, i);
        unsigned n = ki_ending_scene_ticks(s);
        if (tick < n) {
            *local = tick;
            return s;
        }
        tick -= n;
    }
    return NULL;
}

enum {
    KI_ENDINGS_LEGACY_DIRECTORY_BYTES = 18456,
    KI_ENDINGS_DIRECTORY_BYTES = 18504,
    KI_ENDINGS_SELECTED_CLIPS = 2
};

typedef struct {
    const uint8_t *data;
    size_t bytes;
    KiMoviePlayer player;
    unsigned segment;
    const uint8_t *selected_data[KI_ENDINGS_SELECTED_CLIPS];
    size_t selected_bytes[KI_ENDINGS_SELECTED_CLIPS];
    unsigned selected_assets[KI_ENDINGS_SELECTED_CLIPS], selected_count, selected;
} KiEndings;

/* Validated borrowed metadata only; no movie decoder or frame allocation.
 * Keep the complete directory prefix alive until the view is discarded.
 * Logical size validates original offsets but does not authorize payload reads.
 * The legacy KiEndings layout and resident/selected movie APIs are unchanged. */
typedef struct {
    const uint8_t *data;
    size_t bytes;
} KiEndingsView;

int ki_endings_view_init(KiEndingsView *, const void *prefix, size_t prefix_bytes,
                         size_t logical_bytes);
int ki_endings_view_overlay(const KiEndingsView *, KiSelection *, unsigned source_scene,
                            unsigned local_tick, uint16_t *canvas);
int ki_endings_view_overlay_rgba(const KiEndingsView *, KiSelection *, unsigned source_scene,
                                 unsigned local_tick, uint16_t *canvas);
void ki_endings_view_events(const KiEndingsView *, unsigned ch, unsigned tick,
                            unsigned session_tick, KiSoundSink, void *);
void ki_boss_view_events(const KiEndingsView *, unsigned death_kind, unsigned tick,
                         unsigned session_tick, KiSoundSink, void *);
int ki_credits_view_draw(const KiEndingsView *, KiSelection *, unsigned tick, uint16_t *);
/* Draw the even scroll position on a caller-cleared RGBA canvas. */
int ki_credits_view_raster_rgba(const KiEndingsView *, KiSelection *, unsigned tick, uint16_t *);
int ki_endings_init(KiEndings *, const void *, size_t);
/* Validate the complete ending directory prefix against the full logical asset size,
 * including directory, scene descriptors, text/event bounds and frame sums.
 * No payload reads; failure/unknown asset clears info. */
int ki_endings_clip_info(const void *prefix, size_t prefix_bytes, size_t logical_bytes,
                         unsigned asset, KiMovieClipInfo *info);
/* Borrow stable prefix and0..2 distinct selected stream buffers. Keep them
 * alive until object/decoder disposal or reinitialization. Bind all segments
 * before drawing a scene; unbound movie draws reject. Count0 permits NULL
 * arrays and metadata-only credits/events, never resident offset addressing.
 * No I/O/allocation. Failure clears s. Resident APIs/codec/text clocks remain
 * unchanged; payload errors discovered during draw retain decoder semantics. */
int ki_endings_selected_init(KiEndings *, const void *prefix, size_t prefix_bytes,
                             size_t logical_bytes, const unsigned *asset_ids,
                             const void *const *clips, const size_t *clip_bytes, unsigned count);
/* Compose only the original evolving text onto a clean320x240 BGR555 canvas.
 * source_scene is an authored ending scene ID; local_tick is within ki_ending_scene_ticks(scene).
 * Requires initialized endings metadata and the existing initialized selection
 * art/UI owner. Count0 selected backing is sufficient; no movie payload or
 * player cache is read/changed. Invalid arguments reject without canvas writes.
 * Call on a fresh clean canvas for every draw; text is not accumulated. */
int ki_endings_overlay(const KiEndings *, KiSelection *, unsigned source_scene, unsigned local_tick,
                       uint16_t *canvas);
int ki_endings_draw(KiEndings *, KiSelection *, unsigned ch, unsigned tick, uint16_t *);
/* Original29f0c direct command requests; consumer PCM/device acceptance separate. */
void ki_endings_events(const KiEndings *, unsigned ch, unsigned tick, unsigned session_tick,
                       KiSoundSink, void *);

/* Original final-boss lists at3dba8/3dbb0, selected by623e. */
static inline const KiEndingSceneInfo *ki_boss_at(unsigned death_kind, unsigned tick,
                                                  unsigned *local) {
    for (unsigned i = 0; i < 3; ++i) {
        const KiEndingSceneInfo *s = &ki_boss_scenes[(death_kind ? 0 : 3) + i];
        unsigned n = ki_ending_scene_ticks(s);
        if (tick < n) {
            *local = tick;
            return s;
        }
        tick -= n;
    }
    return NULL;
}

static inline unsigned ki_boss_ticks(unsigned death_kind) {
    unsigned n = 0;
    for (unsigned i = 0; i < 3; ++i) {
        n += ki_ending_scene_ticks(&ki_boss_scenes[(death_kind ? 0 : 3) + i]);
    }
    return n;
}

int ki_boss_draw(KiEndings *, KiSelection *, unsigned death_kind, unsigned tick, uint16_t *);
void ki_boss_events(const KiEndings *, unsigned death_kind, unsigned tick, unsigned session_tick,
                    KiSoundSink, void *);

/* Original scroll and tail, plus three rows for the final credit. */
enum { KI_CREDITS_TICKS = 4670 + 3 * 16 * 2 + 100 };

int ki_credits_draw(const KiEndings *, KiSelection *, unsigned tick, uint16_t *);
void ki_credits_events(unsigned tick, unsigned session_tick, KiSoundSink, void *);
