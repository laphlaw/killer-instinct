/* Cartridge movie adapter for the existing arcade frontend timelines. */
#include "media_frames.h"
#include "platform/n64/n64_error.h"
#include "movie_frames.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/audio/audio_memory_policy.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "runtime/movie.h"
#include "runtime/ending.h"
#include "runtime/attract.h"
#include <libdragon.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 320, HALF = 160, HEIGHT = 240, CANVAS = WIDTH * HEIGHT * 2 };

/* The high bit of the frame count selects MPEG-1 for that catalog entry. */
#define CART_MOVIE_MPEG1 UINT32_C(0x80000000)
#define CART_MOVIE_RATE_SHIFT 24
#define CART_MOVIE_RATE_MASK UINT32_C(0x07000000)
#define CART_MOVIE_COUNT_MASK UINT32_C(0x00ffffff)

typedef struct {
    char name[16];
    uint32_t frames;
} CatalogEntry;

static_assert(sizeof(CatalogEntry) == KI_N64_CART_MOVIE_ENTRY_BYTES);

typedef struct {
    video_t *video;
    yuv_blitter_t blitter;
    uint16_t *pixels;
    unsigned width, current, rendered, frames, decoded, max_us, missed, ending_poll_us;
    uint64_t total_us;
    uint64_t motion_start, motion_end, last_submission;
    unsigned last_shown, submitted_pictures, longest_submission_interval_us,
        long_submission_intervals;
    const char *family;
    unsigned clip;
    bool bgr, mirrored, centered, cropped_attract, buffered_ending;
} Stream;

struct KiN64MediaFrames {
    Stream stream;
    unsigned first, count;
    bool owned;
};

struct KiN64MovieFrames {
    Stream sides[2];
    yuv_blitter_t mirror_match;
    bool owned;
};

/* Each fixed-size H.264 portrait uses two reference pictures and one
 * current picture. libdragon requests 47 bytes of padding per picture. */
enum {
    PORTRAIT_PICTURE_BYTES = HALF * HEIGHT * 3 / 2 + 47,
    PORTRAIT_SLOT_BYTES = (PORTRAIT_PICTURE_BYTES + 15) & ~15,
    PORTRAIT_SLOTS = 2
};

static KiN64MovieFrames *portrait_owner;
static uint8_t *portrait_pictures;
static unsigned portrait_slots_used;
static bool portrait_decoding;

void *__real_malloc_uncached(size_t size);
void __real_free_uncached(void *buffer);

void *__wrap_malloc_uncached(size_t size) {
    if (!portrait_decoding || size != PORTRAIT_PICTURE_BYTES) {
        return __real_malloc_uncached(size);
    }
    for (unsigned slot = 0; slot < PORTRAIT_SLOTS; ++slot) {
        if (portrait_slots_used & (1u << slot)) {
            continue;
        }
        portrait_slots_used |= 1u << slot;
        return UncachedAddr(portrait_pictures + slot * PORTRAIT_SLOT_BYTES);
    }
    return __real_malloc_uncached(size);
}

void __wrap_free_uncached(void *buffer) {
    if (portrait_pictures && buffer) {
        const uintptr_t offset = (uintptr_t)CachedAddr(buffer) - (uintptr_t)portrait_pictures;
        if (offset < PORTRAIT_SLOTS * PORTRAIT_SLOT_BYTES) {
            const unsigned slot = offset / PORTRAIT_SLOT_BYTES;
            assertf(offset % PORTRAIT_SLOT_BYTES == 0 && (portrait_slots_used & (1u << slot)),
                    "Invalid versus picture release");
            portrait_slots_used &= ~(1u << slot);
            return;
        }
    }
    __real_free_uncached(buffer);
}

void ki_n64_cart64_versus_picture_workspace(KiN64MovieFrames *movie, void *buffer, unsigned bytes) {
    assertf(!portrait_owner && movie && buffer && !((uintptr_t)buffer & 15) &&
                bytes >= PORTRAIT_SLOTS * PORTRAIT_SLOT_BYTES,
            "Invalid versus picture workspace");
    portrait_owner = movie;
    portrait_pictures = buffer;
    data_cache_hit_invalidate(buffer, PORTRAIT_SLOTS * PORTRAIT_SLOT_BYTES);
}

static const CatalogEntry *catalog(void) {
    static CatalogEntry entries[KI_N64_CART_EYEDOL_VICTORY + 1];
    static bool initialized;
    if (!initialized) {
        int file = ki_n64_asset_open("/fmv/index.bin");
        const int bytes = file >= 0 ? ki_n64_asset_size(file) : 0;
        const unsigned legacy = KI_N64_CART_ENDING_FIRST + KI_N64_CART_LEGACY_ENDINGS;
        if (!((bytes == legacy * sizeof *entries ||
               bytes == KI_N64_CART_EYEDOL_VICTORY * sizeof *entries || bytes == sizeof entries) &&
              ki_n64_asset_read_at(file, 0, entries, bytes))) {
            ki_n64_fatal("Invalid cartridge movie catalog");
        }
        ki_n64_asset_close(file);
        video_register_codec(&h264_codec);
        video_register_codec(&mpeg1_codec);
        initialized = true;
    }
    return entries;
}

static const CatalogEntry *movie_entry(unsigned first, unsigned clip) {
    const unsigned index = first == 11 && clip == 10 ? KI_N64_CART_EYEDOL_VICTORY : first + clip;
    return &catalog()[index];
}

static unsigned movie_rate(uint32_t frames) {
    unsigned rate = (frames & CART_MOVIE_RATE_MASK) >> CART_MOVIE_RATE_SHIFT;
    return rate ? rate : 1;
}

unsigned ki_n64_cart64_movie_rate(const KiN64MediaFrames *media, unsigned clip) {
    return movie_rate(movie_entry(media->first, clip)->frames);
}

static void movie_workspace_acquire(void) {
    ki_n64_fighter_movie_workspace(true);
    yuv_init();
}

static void movie_workspace_release(void) {
    yuv_close();
    ki_n64_fighter_movie_workspace(false);
}

static void close_stream(Stream *stream) {
    if (!stream->video) {
        return;
    }
    rspq_wait();
    const unsigned average_us = stream->decoded ? stream->total_us / stream->decoded : 0;
    const unsigned motion_us = TIMER_MICROS(stream->motion_end - stream->motion_start);
    debugf("CART_FMV family=%s clip=%u decoded=%u avg_us=%u max_us=%u skipped=%u motion_us=%u\n",
           stream->family, stream->clip, stream->decoded, average_us, stream->max_us,
           stream->missed, motion_us);
    if (!strcmp(stream->family, "victory")) {
        debugf("CART_VICTORY clip=%u submitted=%u long_submission_intervals=%u "
               "max_submission_interval_us=%u\n",
               stream->clip, stream->submitted_pictures, stream->long_submission_intervals,
               stream->longest_submission_interval_us);
    }
    if (!strcmp(stream->family, "attract")) {
        ki_n64_cart_movie_report(stream->clip, stream->decoded, stream->missed, average_us,
                                 stream->max_us, motion_us);
    } else if (!strcmp(stream->family, "ending")) {
        ki_n64_cart_movie_report(ki_ending_clip(stream->clip)->id, stream->decoded, stream->missed,
                                 average_us, stream->max_us, motion_us);
    }
    yuv_blitter_free(&stream->blitter);
    video_close(stream->video);
    stream->video = NULL;
}

static void open_stream(Stream *stream, const char *family, unsigned base, unsigned clip) {
    const bool release_chroma = stream->video && stream->cropped_attract && clip < 6;
    close_stream(stream);
    if (release_chroma) {
        /* Release the small interleave plane before the decoder allocates a
         * contiguous frame pool for the full-size title at the next cut. */
        yuv_close();
        yuv_init();
    }
    if (base == 0 && clip >= 11) {
        ki_n64_fatal("Unknown cartridge versus portrait %u", clip);
    }
    const CatalogEntry *entry = movie_entry(base, clip);
    if (base == 0 && ki_movie_versus_frames(clip) != (entry->frames & ~CART_MOVIE_MPEG1)) {
        ki_n64_fatal("Unexpected frame count for cartridge versus portrait %u", clip);
    }
    char path[40];
    assertf(memchr(entry->name, 0, sizeof entry->name) && entry->frames,
            "Invalid cartridge movie entry");
    const bool mpeg = entry->frames & CART_MOVIE_MPEG1;
    const bool scaled_victory = base == 11 && mpeg;
    const char *extension = mpeg ? "m1v" : "h264";
    snprintf(path, sizeof path, "rom:/fmv/%s.%s", entry->name, extension);
    unsigned buffered_pics = stream->width == WIDTH || stream->centered || mpeg;
    /* A buffered MPEG decoder needs one slot for the current picture and
     * one for work done ahead of presentation. */
    if (base == 0 && (portrait_decoding || stream->centered) && mpeg) {
        buffered_pics = 2;
    }
    /* MPEG-1 counts the picture we are showing against this limit. Give
     * the attract loop a slot for the next picture during the idle tick when
     * the five pictures and compressed input buffer fit in contiguous heap. */
    if (base == 21 && mpeg) {
        const unsigned picture_bytes = clip >= 6 ? 256 * 176 * 3 / 2 : WIDTH * HEIGHT * 3 / 2;
        const unsigned prefetch_bytes = 5 * picture_bytes + 144 * 1024;
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        if (heap.free - heap.fragmented >= (int)prefetch_bytes) {
            buffered_pics = 2;
        }
    }
    if ((base == 11 || base == 37) && mpeg) {
        /* MPEG-1 counts the displayed picture against its queue limit.
         * Allow another picture to be decoded a slice at a time. */
        const unsigned picture_bytes =
            scaled_victory || movie_rate(entry->frames) > 1 ? 256 * 192 * 3 / 2 : CANVAS * 3 / 4;
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        if (heap.free - heap.fragmented >= (int)(5 * picture_bytes + 144 * 1024)) {
            buffered_pics = 2;
        }
    }
    stream->buffered_ending = base == 37 && (!mpeg || buffered_pics > 1);
    const video_parms_t parameters = {.buffered_pics = buffered_pics};
    stream->video = video_open(path, &parameters);
    assertf(stream->video, "Cannot open cartridge movie %s", path);
    const video_info_t info = video_get_info(stream->video);
    const bool scaled_ending = base == 37 && clip >= 6 && (entry->frames & CART_MOVIE_MPEG1) &&
                               movie_rate(entry->frames) > 1 &&
                               ((info.width == 256 && info.height == 192) ||
                                (clip >= 35 && info.width == 192 && info.height == 144));
    const bool scaled =
        scaled_ending || (scaled_victory && info.width == 256 && info.height == 192);
    /* The cartridge biography streams omit the black border. Their 240px
     * picture is centered in a 256px plane for the RDP YUV blitter. */
    stream->cropped_attract = base == 21 && clip >= 6 && (entry->frames & CART_MOVIE_MPEG1) &&
                              info.width == 256 && info.height == 176;
    /* libdragon reports the width as an int; a decoded width is never negative. */
    assertf(((unsigned)info.width == stream->width && info.height == HEIGHT) || scaled ||
                stream->cropped_attract,
            "Cartridge movie dimensions differ for %s", path);
    const rdpq_blitparms_t mirror = {.flip_x = true};
    const float scale = info.width == 192 ? 5.0f / 3.0f : 1.25f;
    const rdpq_blitparms_t upscale = {.scale_x = scale, .scale_y = scale, .filtering = true};
    const float x = stream->cropped_attract ? ki_attract_scenes[clip].x - 8
                    : stream->mirrored      ? HALF
                    : stream->centered      ? HALF / 2
                                            : 0;
    const float y = stream->cropped_attract ? ki_attract_scenes[clip].y : 0;
    stream->blitter = yuv_blitter_new(info.width, info.height, x, y,
                                      scaled             ? &upscale
                                      : stream->mirrored ? &mirror
                                                         : NULL,
                                      &info.colorspace);
    stream->family = family;
    stream->clip = clip;
    stream->frames = (entry->frames & CART_MOVIE_COUNT_MASK) * movie_rate(entry->frames);
    stream->current = stream->rendered = stream->decoded = stream->max_us = stream->missed = 0;
    stream->ending_poll_us = 0;
    stream->total_us = 0;
    stream->motion_start = stream->motion_end = stream->last_submission = 0;
    stream->last_shown = stream->submitted_pictures = stream->longest_submission_interval_us =
        stream->long_submission_intervals = 0;
}

static void stream_advance(Stream *stream, const char *family, unsigned base, unsigned clip,
                           unsigned frame) {
    if (!stream->video || stream->clip != clip || frame + 1 < stream->current) {
        open_stream(stream, family, base, clip);
    }
    if (frame >= stream->frames) {
        frame = stream->frames - 1;
    }
    if (stream->current == frame + 1) {
        return;
    }
    const uint64_t start = get_ticks();
    const unsigned count = frame + 1 - stream->current;
    if (count > 1 && base != 37) {
        stream->missed += count - 1;
    }
    while (stream->current <= frame) {
        if (!video_next_frame(stream->video)) {
            ki_n64_fatal("Early end of %s clip %u at %u", family, clip, stream->current);
        }
        ++stream->current;
        ki_n64_audio_load_service();
    }
    const unsigned elapsed = TIMER_MICROS(get_ticks() - start) + stream->ending_poll_us;
    stream->ending_poll_us = 0;
    stream->decoded += count;
    stream->total_us += elapsed;
    if (elapsed > stream->max_us) {
        stream->max_us = elapsed;
    }
}

static void blit_picture(video_t *video, yuv_blitter_t *blitter, uint16_t *pixels, unsigned width,
                         bool clear) {
    yuv_frame_t decoded = video_get_frame(video);
    surface_t target = surface_make_linear(pixels, FMT_RGBA16, width, HEIGHT);
    rdpq_attach(&target, NULL);
    if (clear) {
        rdpq_clear(RGBA32(0, 0, 0, 255));
    }
    yuv_blitter_run(blitter, &decoded);
    rdpq_detach_wait();
}

static void stream_blit(Stream *stream, uint16_t *pixels) {
    data_cache_hit_writeback_invalidate(pixels, stream->width * HEIGHT * 2);
    blit_picture(stream->video, &stream->blitter, pixels, stream->width, stream->cropped_attract);
}

static const uint16_t *stream_pixels(Stream *stream) {
    if (stream->rendered != stream->current) {
        stream_blit(stream, stream->pixels);
        stream->rendered = stream->current;
        stream->bgr = false;
    }
    return stream->pixels;
}

KiN64MediaFrames *ki_n64_media_frames_open_buffer(const char *path, const unsigned *counts,
                                                  unsigned clips, void *scratch,
                                                  unsigned capacity) {
    movie_workspace_acquire();
    KiN64MediaFrames *media = calloc(1, sizeof *media);
    assertf(media, "No cartridge movie state");
    if (!strcmp(path, "/victory-frames.bin")) {
        media->first = 11;
    } else if (!strcmp(path, "/attract-frames.bin")) {
        media->first = 21;
    } else if (!strcmp(path, "/ending-frames.bin")) {
        media->first = 37;
    } else {
        ki_n64_fatal("Unknown cartridge movie family: %s", path);
    }
    const unsigned entries = dfs_rom_size("/fmv/index.bin") / sizeof(CatalogEntry);
    const unsigned expected = media->first == 11   ? 10 + (entries > KI_N64_CART_EYEDOL_VICTORY)
                              : media->first == 21 ? 16
                              : entries >= KI_N64_CART_EYEDOL_VICTORY ? KI_ENDING_MOVIE_CLIPS
                                                                      : KI_N64_CART_LEGACY_ENDINGS;
    assertf(clips == expected, "Cartridge movie family count mismatch");
    for (unsigned i = 0; i < clips; ++i) {
        const uint32_t entry = movie_entry(media->first, i)->frames;
        assertf(counts[i] == (entry & CART_MOVIE_COUNT_MASK) &&
                    (movie_rate(entry) == 1 ||
                     (media->first == 37 && i >= 6 && movie_rate(entry) <= 4)),
                "Cartridge movie frame count or cadence mismatch");
    }
    assertf(!scratch || (capacity >= CANVAS && !((uintptr_t)scratch & 15)),
            "Invalid cartridge FMV canvas");
    media->owned = !scratch;
    media->stream.pixels = scratch ? scratch : memalign(16, CANVAS);
    assertf(media->stream.pixels, "No cartridge FMV canvas");
    media->stream.width = WIDTH;
    media->count = clips;
    return media;
}

KiN64MediaFrames *ki_n64_media_frames_open(const char *path, const unsigned *counts,
                                           unsigned clips) {
    return ki_n64_media_frames_open_buffer(path, counts, clips, NULL, 0);
}

KiN64MediaFrames *ki_n64_media_frames_open_workspaces(const char *path, const unsigned *counts,
                                                      unsigned clips, void *scratch,
                                                      unsigned capacity, void *directory,
                                                      unsigned directory_capacity) {
    (void)directory;
    (void)directory_capacity;
    return ki_n64_media_frames_open_buffer(path, counts, clips, scratch, capacity);
}

void ki_n64_media_frames_close(KiN64MediaFrames *media) {
    if (!media) {
        return;
    }
    close_stream(&media->stream);
    if (media->owned) {
        free(media->stream.pixels);
    }
    free(media);
    movie_workspace_release();
}

void ki_n64_media_frames_suspend(KiN64MediaFrames *media) {
    if (media) {
        close_stream(&media->stream);
    }
}

void ki_n64_cart64_movie_workspace(bool on) {
    if (on) {
        catalog(); /* registers the codecs */
        movie_workspace_acquire();
    } else {
        movie_workspace_release();
    }
}

static bool stream_poll(Stream *stream, bool ending) {
    const uint64_t begin = ending ? get_ticks() : 0;
    const bool progress = video_poll(stream->video) > 0;
    if (ending && progress) {
        stream->ending_poll_us += TIMER_MICROS(get_ticks() - begin);
    }
    return progress;
}

bool ki_n64_cart64_movie_prefetch(KiN64MediaFrames *media) {
    Stream *stream = &media->stream;
    if (!stream->video || stream->current >= stream->frames) {
        return false;
    }
    return stream_poll(stream, media->first == 37);
}

bool ki_n64_cart64_ending_prepare(KiN64MediaFrames *media, unsigned clip, unsigned frame,
                                  bool seek) {
    assertf(media && media->first == 37 && clip < media->count, "Unknown cartridge ending %u",
            clip);
    Stream *stream = &media->stream;
    if (!stream->video || stream->clip != clip || (seek && frame + 1 < stream->current)) {
        open_stream(stream, "ending", media->first, clip);
        return false;
    }
    if (frame >= stream->frames) {
        frame = stream->frames - 1;
    }
    if (stream->current == frame + 1) {
        return true;
    }
    assertf(stream->current <= frame, "Cartridge ending moved backwards");

    /* On these ROM streams, poll stops when its output queue is full.
     * Yield after a slice so the next arcade audio tick can run on time. */
    if (stream->buffered_ending && stream_poll(stream, true)) {
        return false;
    }
    stream_advance(stream, "ending", media->first, clip, stream->current);
    return stream->current == frame + 1;
}

static Stream *media_frame(KiN64MediaFrames *media, unsigned clip, unsigned frame) {
    assertf(media && clip < media->count, "Unknown cartridge movie clip %u", clip);
    const char *family = media->first == 11 ? "victory" : media->first == 21 ? "attract" : "ending";
    stream_advance(&media->stream, family, media->first, clip, frame);
    return &media->stream;
}

const uint16_t *ki_n64_media_frames_pixels(KiN64MediaFrames *media, unsigned clip, unsigned frame) {
    Stream *stream = media_frame(media, clip, frame);
    stream_pixels(stream);
    if (!stream->bgr) {
        stage_decode_rsp_to_bgr(stream->pixels, stream->pixels);
        stream->bgr = true;
    }
    return stream->pixels;
}

void ki_n64_media_frames_draw(KiN64MediaFrames *media, unsigned clip, unsigned frame,
                              uint16_t *out) {
    Stream *stream = media_frame(media, clip, frame);
    stream_blit(stream, out);
    stage_decode_rsp_to_bgr(out, out);
}

void ki_n64_media_frames_display(KiN64MediaFrames *media, unsigned clip, unsigned frame,
                                 uint16_t *out) {
    Stream *stream = media_frame(media, clip, frame);
    stream_blit(stream, out);
    if (stream->last_shown != stream->current) {
        if (media->first == 37 && stream->current > stream->last_shown + 1) {
            stream->missed += stream->current - stream->last_shown - 1;
        }
        stream->last_shown = stream->current;
        stream->motion_end = get_ticks();
        if (!stream->motion_start) {
            stream->motion_start = stream->motion_end;
        }
    }
}

void ki_n64_cart64_victory_submitted(KiN64MediaFrames *media, bool new_picture, bool continuous) {
    Stream *stream = &media->stream;
    if (!continuous) {
        stream->last_submission = 0;
    }
    if (!new_picture) {
        return;
    }
    ++stream->submitted_pictures;
    if (continuous) {
        const uint64_t now = get_ticks();
        if (stream->last_submission) {
            const unsigned interval = TIMER_MICROS(now - stream->last_submission);
            if (interval > stream->longest_submission_interval_us) {
                stream->longest_submission_interval_us = interval;
            }
            /* Three NTSC game ticks are about 51 ms. */
            stream->long_submission_intervals += interval > 60000;
        }
        stream->last_submission = now;
    }
}

void ki_n64_media_frames_set_verify(KiN64MediaFrames *media, bool enabled) {
    (void)media;
    (void)enabled;
}

KiN64MovieFrames *ki_n64_movie_frames_open_buffer(void *scratch, unsigned capacity) {
    movie_workspace_acquire();
    KiN64MovieFrames *movie = calloc(1, sizeof *movie);
    assertf(movie && (!scratch || (capacity >= CANVAS && !((uintptr_t)scratch & 15))),
            "Invalid cartridge versus canvas");
    movie->owned = !scratch;
    movie->sides[0].pixels = scratch ? scratch : memalign(16, CANVAS);
    assertf(movie->sides[0].pixels, "No cartridge versus canvas");
    movie->sides[1].pixels = movie->sides[0].pixels + HALF * HEIGHT;
    for (unsigned i = 0; i < 2; ++i) {
        movie->sides[i].width = HALF;
    }
    movie->sides[1].mirrored = true;
    return movie;
}

KiN64MovieFrames *ki_n64_movie_frames_open(void) {
    return ki_n64_movie_frames_open_buffer(NULL, 0);
}

void ki_n64_movie_frames_close(KiN64MovieFrames *movie) {
    if (!movie) {
        return;
    }
    for (unsigned i = 0; i < 2; ++i) {
        close_stream(&movie->sides[i]);
    }
    if (portrait_owner == movie) {
        assertf(!portrait_slots_used, "Versus pictures still in use");
        portrait_owner = NULL;
        portrait_pictures = NULL;
    }
    if (movie->mirror_match.block) {
        yuv_blitter_free(&movie->mirror_match);
    }
    if (movie->owned) {
        free(movie->sides[0].pixels);
    }
    free(movie);
    movie_workspace_release();
}

void ki_n64_movie_frames_set_verify(KiN64MovieFrames *movie, bool enabled) {
    (void)movie;
    (void)enabled;
}

static void advance_portrait(KiN64MovieFrames *movie, unsigned side, unsigned character,
                             unsigned tick) {
    portrait_decoding = portrait_owner == movie;
    stream_advance(&movie->sides[side], "versus", 0, character, tick / 2);
    portrait_decoding = false;
}

void ki_n64_cart64_versus_display(KiN64MovieFrames *movie, const unsigned characters[2],
                                  unsigned tick, uint16_t *out) {
    assertf(movie, "Missing cartridge versus movies");
    Stream *left = &movie->sides[0];
    Stream *right = &movie->sides[1];
    advance_portrait(movie, 0, characters[0], tick);
    yuv_blitter_t *right_blitter = &right->blitter;
    if (characters[0] == characters[1]) {
        right = left;
        right_blitter = &movie->mirror_match;
        if (!right_blitter->block) {
            const rdpq_blitparms_t mirror = {.flip_x = true};
            const video_info_t info = video_get_info(left->video);
            *right_blitter = yuv_blitter_new(HALF, HEIGHT, HALF, 0, &mirror, &info.colorspace);
        }
    } else {
        advance_portrait(movie, 1, characters[1], tick);
    }
    data_cache_hit_writeback_invalidate(out, CANVAS);
    /* libdragon reuses the same UV scratch plane. Finish the left blit
     * before asking the RSP to interleave the right picture. */
    blit_picture(left->video, &left->blitter, out, WIDTH, false);
    blit_picture(right->video, right_blitter, out, WIDTH, false);
}

void ki_n64_cart64_versus_prime(KiN64MovieFrames *movie, const unsigned characters[2]) {
    advance_portrait(movie, 0, characters[0], 0);
    if (characters[0] != characters[1]) {
        advance_portrait(movie, 1, characters[1], 0);
    }
}

bool ki_n64_cart64_versus_prefetch(KiN64MovieFrames *movie, const unsigned characters[2]) {
    bool ready = false;
    const unsigned streams = characters[0] == characters[1] ? 1 : 2;
    for (unsigned i = 0; i < streams; ++i) {
        Stream *stream = &movie->sides[i];
        if (!stream->video && portrait_owner == movie) {
            assertf(characters[i] < 11, "Unknown cartridge versus portrait %u", characters[i]);
            portrait_decoding = true;
            open_stream(stream, "versus", 0, characters[i]);
            portrait_decoding = false;
            return true;
        }
        if (stream->video && stream->current < stream->frames) {
            portrait_decoding = portrait_owner == movie;
            ready |= video_poll(stream->video) > 0;
            portrait_decoding = false;
        }
    }
    return ready;
}

void ki_n64_cart64_portrait_display(KiN64MovieFrames *movie, unsigned character, unsigned tick,
                                    uint16_t *out) {
    assertf(movie, "Missing cartridge versus movies");
    Stream *stream = &movie->sides[0];
    stream->centered = true;
    advance_portrait(movie, 0, character, tick);
    data_cache_hit_writeback_invalidate(out, CANVAS);
    blit_picture(stream->video, &stream->blitter, out, WIDTH, true);
    if (stream->last_shown != stream->current) {
        stream->last_shown = stream->current;
        stream->motion_end = get_ticks();
        if (!stream->motion_start) {
            stream->motion_start = stream->motion_end;
        }
    }
}
