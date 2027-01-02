#pragma once
#include <stddef.h>
#include <stdint.h>
#include "core/audio/sound.h"

/* Original selection movies, source29e04/31170..324d8. Decoding is native
 * arithmetic, with immutable compressed data and a disposable seek cache. */
static inline unsigned ki_movie_versus_frames(unsigned character) {
    static const unsigned frames[] = {47, 47, 47, 47, 47, 47, 47, 45, 47, 47, 46};
    return character < 11 ? frames[character] : 0;
}

enum { KI_MOVIE_VICTORY_FRAME_TICKS = 3 }; /* Native cadence; exact original clock remains open. */

static inline unsigned ki_movie_victory_frames(unsigned character) {
    static const unsigned frames[] = {62, 66, 62, 61, 75, 61, 52, 60, 64, 61, 55};
    return character < 11 ? frames[character] : 0;
}

typedef struct {
    const uint8_t *data, *quant, *zigzag;
    size_t bytes, bit, trees[6], tree_end[6];
    unsigned frames, decoded, width, height;
    int error;
    int quantized[2][64];
} KiMovie;

typedef struct {
    KiMovie decoder;
    unsigned character;
    uint16_t pixels[320 * 240];
} KiMoviePlayer;

typedef struct {
    const uint8_t *data;
    size_t bytes;
    unsigned victory;
    KiMoviePlayer players[2];
    /* Optional selected backing: directory remains in data; no logical offsets
     * are used as physical pointers. Resident initializers leave selected zero. */
    const uint8_t *selected_data[2];
    size_t selected_bytes[2];
    unsigned selected_characters[2], selected;
} KiMovies;

enum { KI_MOVIE_DIRECTORY_BYTES = 360 };

typedef struct {
    uint32_t offset, bytes, frames;
} KiMovieClipInfo;

enum { KI_PORTRAIT_FRAMES = 47 };

/* 25034 counts down by two for each pair. Frame zero means hidden. */
static inline unsigned ki_portrait_logo(unsigned pair) {
    return pair < 4 ? 0 : pair >= 24 ? 41 : 2 * (pair - 3);
}

typedef struct {
    unsigned opponent;
    unsigned left[KI_PORTRAIT_FRAMES], right[KI_PORTRAIT_FRAMES];
    size_t bit[2][KI_PORTRAIT_FRAMES];
} KiPortraitWork;

/* A session hook may opt into timing after including this header.
 * Only clock builds provide decoder timing implementations. */
unsigned ki_movie_title_work(const uint8_t *clip, size_t bytes, const uint8_t *bank,
                             size_t bank_bytes, unsigned due, unsigned *boundary);
unsigned ki_movie_portrait_boundary(const KiPortraitWork *, const uint8_t *bank, size_t bytes,
                                    unsigned side, unsigned frame, unsigned due);
#if defined(KI_CASTLE_CLOCK) || defined(KI_CABINET_CLOCK)
int ki_movie_clip_work(unsigned *out, const uint8_t *bank, size_t bytes, unsigned character,
                       unsigned side);
int ki_movie_pair_work(KiPortraitWork *, const uint8_t *bank, size_t bytes, unsigned opponent);
int ki_movie_portrait_work(KiPortraitWork *, const uint8_t *bank, size_t bytes);
#endif

int ki_movie_init(KiMovie *, const uint8_t *, size_t, const uint8_t *quant, const uint8_t *zigzag);
/* 1 decoded, 0 exhausted, -1 malformed. Pixels are original packed BGR555.
 * Callers supply a full320x240 destination; mirror reproduces313fc. */
int ki_movie_frame(KiMovie *, uint16_t *, unsigned x, unsigned mirror);
/* Decode at the canvas origin and service the caller after each block row. */
int ki_movie_frame_with_service(KiMovie *, uint16_t *, void (*service)(void));
/* Original ending rectangles use both coordinates. Reject a padded block grid
 * that cannot fit the full destination, before writing any decoded pixels. */
int ki_movie_frame_at(KiMovie *, uint16_t *, unsigned x, unsigned y, unsigned mirror);
/* Special falling scene assets use a caller-owned320x480 or320x240 canvas.
 * Ordinary movie/ending entry points retain the strict320x240 bounds above. */
int ki_movie_frame_fall(KiMovie *, uint16_t *, unsigned height);
int ki_movie_frame_fall_with_service(KiMovie *, uint16_t *, unsigned height, void (*service)(void));
int ki_movies_init(KiMovies *, const void *, size_t);
int ki_movies_victory_init(KiMovies *, const void *, size_t);
int ki_movies_has_victory(const KiMovies *, unsigned character);
/* Validate the complete directory against the full logical file size, without
 * reading clip payloads. victory must be0(KIMV) or1(KIVC). On failure info is
 * cleared. Offset/bytes describe an exact original clip to read externally.
 * Clips are limited to UINT32_MAX/8 bytes for portable32-bit bit addressing. */
int ki_movies_clip_info(const void *directory, size_t directory_bytes, size_t asset_bytes,
                        unsigned victory, unsigned character, KiMovieClipInfo *info);
/* Borrow directory (including quant/zigzag) and exact selected clip buffers for
 * the object's lifetime. Versus consumes both array entries; victory only entry0.
 * Duplicate choices may share a clip buffer. Existing draw/seek APIs apply;
 * an unselected character for that side is rejected. No I/O or allocation.
 * Failure clears s; payload corruption discovered while decoding returns0 from
 * draw, with the existing decoder error semantics. */
int ki_movies_selected_init(KiMovies *, const void *directory, size_t directory_bytes,
                            size_t asset_bytes, unsigned victory, const unsigned characters[2],
                            const void *const clips[2], const size_t clip_bytes[2]);
int ki_movies_victory_draw(KiMovies *, unsigned character, unsigned tick, uint16_t *);
int ki_movies_draw_one(KiMovies *, unsigned character, unsigned side, unsigned tick, uint16_t *);
int ki_movies_draw(KiMovies *, const unsigned characters[2], unsigned tick, uint16_t *);

/* Original29f0c requests, once per simulation frame rather than per draw.
 * The file-independent schedule also serves exact offline frame playback. */
void ki_movie_victory_events(unsigned character, unsigned tick, unsigned session_tick,
                             unsigned side, KiSoundSink, void *);
void ki_movies_victory_events(const KiMovies *, unsigned character, unsigned tick,
                              unsigned session_tick, unsigned side, KiSoundSink, void *);
