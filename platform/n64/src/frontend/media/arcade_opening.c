#include <dlfcn.h>
#include <libdragon.h>
#include <malloc.h>
#include "arcade_opening.h"
#include "ki_logo3d.h"
#include "media_frames.h"
#include "nintendo_logo3d.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/audio/audio_memory_policy.h"
#include "rare_logo3d.h"
#include "ultra64hd_logo3d.h"

#define HZ 58.981182643489

enum {
    SCENE_RARE = 1,
    SCENE_NINTENDO = 3,
    SCENE_ULTRA = 4,
    SCENE_KI = 5,
    ULTRA_LEAD = 21, /* the redone Ultra 64 enters its shot this many ticks in */
};

typedef void DrawFn(surface_t *, unsigned);
typedef void ReleaseFn(void);

static void *logo;
static DrawFn *logo_draw;
static ReleaseFn *logo_release;
static int loaded_scene = -1;
/* The logo on screen, for the same per-clip record the movies leave. */
static unsigned drawn, skipped_pictures, total_us, peak_us, last_picture;
static unsigned first_picture, audio_gaps_at_start;
static uint64_t first_draw, last_draw, longest_interval;

void *__real_scratch_memalign(size_t alignment, size_t size);
void __real_scratch_free(void *ptr);

static bool loading_dso;
static void *dso_scratch;

void *__wrap_scratch_memalign(size_t alignment, size_t size) {
    void *ptr = __real_scratch_memalign(alignment, size);
    /* The SDK scratch heap grows from the top of RAM. During attract,
     * the space reclaimed from the fighter cache is in the normal heap. */
    if (!ptr && loading_dso) {
        assertf(!dso_scratch, "Opening module scratch already in use");
        ptr = dso_scratch = memalign(alignment, size);
    }
    return ptr;
}

void __wrap_scratch_free(void *ptr) {
    if (ptr && ptr == dso_scratch) {
        dso_scratch = NULL;
        free(ptr);
    } else {
        __real_scratch_free(ptr);
    }
}

/* The logos use the video chip's edge anti-aliasing; everything else in
 * Keep its unfiltered picture. */
static void video_smooth(bool on) {
    vi_write_begin();
    vi_set_aa_mode(on ? VI_AA_MODE_RESAMPLE_FETCH_NEEDED : VI_AA_MODE_NONE);
    vi_set_divot(on);
    vi_write_end();
}

void ki_n64_opening_early(void) {
    dlsym(RTLD_DEFAULT, "malloc");
}

bool ki_n64_opening_scene(unsigned scene) {
    return scene == SCENE_RARE || scene == SCENE_NINTENDO || scene == SCENE_ULTRA ||
           scene == SCENE_KI;
}

unsigned ki_n64_opening_picture(unsigned scene, unsigned tick) {
    unsigned picture, last;
    switch (scene) {
    case SCENE_RARE:
        picture = tick / 2;
        last = KI_RARE_PICTURES - 1;
        break;
    case SCENE_NINTENDO:
        picture = tick / 2;
        last = KI_LOGO3D_FRAMES - 1;
        break;
    case SCENE_ULTRA:
        picture = (unsigned)((tick + ULTRA_LEAD) * 30.0 / HZ);
        last = KI_ULTRA64HD_PICTURES - 1;
        break;
    default:
        picture = tick / 2;
        last = KI_LOGO_PICTURES - 1;
        break;
    }
    return picture < last ? picture : last;
}

void ki_n64_opening_release(void) {
    if (loaded_scene < 0) {
        return;
    }
    rspq_wait();
    logo_release();
    dlclose(logo);
    logo = NULL;
    logo_draw = NULL;
    logo_release = NULL;
    ki_n64_cart_movie_report(loaded_scene, drawn, skipped_pictures, drawn ? total_us / drawn : 0,
                             peak_us, 0);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("ARCADE_OPENING release scene=%d heap_free=%d fragmented=%d "
           "first=%u last=%u drawn=%u skipped=%u elapsed_us=%d max_interval_us=%d "
           "avg_draw_us=%u peak_draw_us=%u audio_gaps=%u\n",
           loaded_scene, heap.free, heap.fragmented, first_picture, last_picture, drawn,
           skipped_pictures, TIMER_MICROS(last_draw - first_draw), TIMER_MICROS(longest_interval),
           drawn ? total_us / drawn : 0, peak_us, ki_n64_audio_gap_count() - audio_gaps_at_start);
    loaded_scene = -1;
    video_smooth(false);
}

static void load_scene(unsigned scene) {
    const char *path, *draw, *release;
    switch (scene) {
    case SCENE_RARE:
        path = "rom:/opening/rare.dso";
        draw = "ki_n64_rare_draw";
        release = "ki_n64_rare_release";
        break;
    case SCENE_NINTENDO:
        path = "rom:/opening/nintendo.dso";
        draw = "ki_n64_logo3d_draw";
        release = "ki_n64_logo3d_release";
        break;
    case SCENE_ULTRA:
        path = "rom:/opening/ultra.dso";
        draw = "ki_n64_ultra64hd_draw";
        release = "ki_n64_ultra64hd_release";
        break;
    default:
        path = "rom:/opening/ki.dso";
        draw = "ki_n64_kilogo_draw";
        release = "ki_n64_kilogo_release";
        break;
    }
    loading_dso = true;
    logo = dlopen(path, RTLD_LOCAL);
    assertf(logo, "Cannot load %s: %s", path, dlerror());
    loading_dso = false;
    logo_draw = dlsym(logo, draw);
    logo_release = dlsym(logo, release);
    assertf(logo_draw && logo_release, "Incomplete logo %s", path);
    loaded_scene = scene;
    drawn = skipped_pictures = total_us = peak_us = 0;
    first_picture = last_picture = ~0u;
    first_draw = last_draw = longest_interval = 0;
    audio_gaps_at_start = ki_n64_audio_gap_count();
    video_smooth(true);
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("ARCADE_OPENING load scene=%u heap_free=%d fragmented=%d\n", scene, heap.free,
           heap.fragmented);
}

void ki_n64_opening_draw(surface_t *target, unsigned scene, unsigned tick) {
    if (loaded_scene != (int)scene) {
        ki_n64_opening_release();
        load_scene(scene);
        ki_n64_audio_pump();
    }
    const unsigned picture = ki_n64_opening_picture(scene, tick);
    const uint64_t start = get_ticks();
    logo_draw(target, picture);
    const uint64_t done = get_ticks();
    const unsigned us = TIMER_MICROS(done - start);
    /* Count intervals between completed pictures, excluding the offscreen
     * warmup and the intentional hold while the next logo loads. */
    if (!drawn) {
        first_draw = done;
        first_picture = picture;
    } else if (done - last_draw > longest_interval) {
        longest_interval = done - last_draw;
    }
    last_draw = done;
    if (last_picture != ~0u && picture > last_picture + 1) {
        skipped_pictures += picture - last_picture - 1;
    }
    last_picture = picture;
    ++drawn;
    total_us += us;
    if (us > peak_us) {
        peak_us = us;
    }
}

void ki_n64_opening_prepare(unsigned scene, KiN64MediaFrames *media) {
    if (loaded_scene == (int)scene) {
        return;
    }
    ki_n64_media_frames_suspend(media);
    ki_n64_opening_release();
    load_scene(scene);
    ki_n64_audio_pump();
    surface_t warm = surface_alloc(FMT_RGBA16, 320, 240);
    if (warm.buffer) {
        logo_draw(&warm, ki_n64_opening_picture(scene, 0));
        rspq_wait();
        surface_free(&warm);
    }
    ki_n64_audio_pump();
}

/* The Rare badge turning in the lower-left corner while a stage loads.
 * While the stage unpacks, the fighter cache is lent out and the real 3D
 * badge draws over a copy of the picture that was on screen. Its first turn
 * is also recorded, corner and all, into a spare framebuffer. Once the cache
 * is back and memory is short, that recording plays until the stage opens. */
typedef void SpinFn(surface_t *, float, int, int, int, int, float, bool);

enum {
    BADGE_FRAME_US = 33333,
    BADGE_BYTES = 320 * 240 * sizeof(uint16_t),
    BADGE_STEPS = 60, /* pictures per turn, one turn in two seconds */
};

#define BADGE_TURN_US 2000000.0f

/* Over the arcade's small badge on the attract load screen, x 21-45, y 188-219. */
enum { BADGE_X = 3, BADGE_Y = 182, BADGE_W = 60, BADGE_H = 45, BADGE_FULL_FRAMES = 3 };

/* The recorded corner: every turned pose of the badge fits inside it. */
enum { FLIP_X = 17, FLIP_Y = 185, FLIP_W = 32, FLIP_H = 40, FLIP_BYTES = FLIP_W * FLIP_H * 2 };

_Static_assert(BADGE_STEPS *FLIP_BYTES <= BADGE_BYTES, "Recording must fit in a framebuffer");

#define BADGE_HEIGHT 33.0f

static void *badge;
static SpinFn *badge_spin;
static ReleaseFn *badge_release;
static uint16_t *badge_backdrop;
static uint16_t *flip;               /* uncached spare framebuffer, or NULL */
static uint64_t flip_filled;         /* one bit per recorded step */
static const uint16_t *flip_pending; /* last 3D picture, recorded once drawn */
static unsigned flip_pending_step;
static bool badge_active, badge_playing;
static uint64_t badge_start, badge_last;
static unsigned badge_frames, badge_skips, badge_gap_us, badge_draw_us, flip_frames;

/* Where the picture holds the arcade's still badge on black, blank it so
 * the turning badge replaces it. Any other picture is left alone. */
static void erase_still_badge(uint16_t *pixels) {
    enum { X0 = 19, X1 = 47, Y0 = 186, Y1 = 221, RING = 3 };

    for (int y = Y0 - RING; y <= Y1 + RING; ++y) {
        for (int x = X0 - RING; x <= X1 + RING; ++x) {
            if (x >= X0 && x <= X1 && y >= Y0 && y <= Y1) {
                continue;
            }
            const unsigned c = pixels[y * 320 + x];
            if ((c >> 11) > 3 || ((c >> 6) & 31) > 3 || ((c >> 1) & 31) > 3) {
                debugf("LOAD_BADGE still=0\n");
                return;
            }
        }
    }
    for (int y = Y0; y <= Y1; ++y) {
        for (int x = X0; x <= X1; ++x) {
            pixels[y * 320 + x] = 1;
        }
    }
    debugf("LOAD_BADGE still=1\n");
}

static unsigned badge_step(uint64_t now) {
    const unsigned us = TIMER_MICROS(now - badge_start);
    /* Steps count down: the badge turns the other way from the opening. */
    const unsigned step = (unsigned)(us / (BADGE_TURN_US / BADGE_STEPS)) % BADGE_STEPS;
    return (BADGE_STEPS - step) % BADGE_STEPS;
}

/* Copy the last 3D picture's corner into the recording; the RDP is done
 * with it once the queue is idle. */
static void record_pending(void) {
    if (!flip || !flip_pending) {
        return;
    }
    rspq_wait();
    /* Until the video chip leaves the spare buffer, writing it would show. */
    const bool spare_shown =
        PhysicalAddr(display_get_current_framebuffer().buffer) == PhysicalAddr(flip);
    if (!spare_shown && !(flip_filled >> flip_pending_step & 1)) {
        const uint16_t *from = UncachedAddr(flip_pending);
        uint16_t *to = flip + flip_pending_step * (FLIP_BYTES / 2);
        for (unsigned y = 0; y < FLIP_H; ++y) {
            memcpy(to + y * FLIP_W, from + (FLIP_Y + y) * 320 + FLIP_X, FLIP_W * 2);
        }
        flip_filled |= 1ull << flip_pending_step;
    }
    flip_pending = NULL;
}

static void draw_3d(surface_t *fb, unsigned step) {
    /* Each buffer in the ring takes the whole picture once; after that only
     * the badge's corner changes. */
    surface_t backdrop = surface_make(badge_backdrop, FMT_RGBA16, 320, 240, 640);
    rdpq_attach(fb, NULL);
    rdpq_set_mode_copy(false);
    if (badge_frames < BADGE_FULL_FRAMES) {
        rdpq_tex_blit(&backdrop, 0, 0, NULL);
    } else {
        rdpq_tex_blit(
            &backdrop, BADGE_X, BADGE_Y,
            &(rdpq_blitparms_t){.s0 = BADGE_X, .t0 = BADGE_Y, .width = BADGE_W, .height = BADGE_H});
    }
    rdpq_detach();
    badge_spin(fb, step * (6.2831853f / BADGE_STEPS), BADGE_X, BADGE_Y, BADGE_W, BADGE_H,
               BADGE_HEIGHT, flip != NULL);
    flip_pending = fb->buffer;
    flip_pending_step = step;
}

/* The recorded step, or the one shown before it if that one was missed. */
static void draw_recorded(surface_t *fb, unsigned step) {
    for (unsigned back = 0; back < BADGE_STEPS; ++back) {
        const unsigned s = (step + back) % BADGE_STEPS; /* steps count down */
        if (flip_filled >> s & 1) {
            const uint16_t *from = flip + s * (FLIP_BYTES / 2);
            uint16_t *to = UncachedAddr(fb->buffer);
            for (unsigned y = 0; y < FLIP_H; ++y) {
                memcpy(to + (FLIP_Y + y) * 320 + FLIP_X, from + y * FLIP_W, FLIP_W * 2);
            }
            break;
        }
    }
    display_show(fb);
    ++flip_frames;
}

void ki_n64_load_badge_service(void) {
    if (!badge_active) {
        return;
    }
    const uint64_t now = get_ticks();
    const unsigned since = TIMER_MICROS(now - badge_last);
    if (since < BADGE_FRAME_US) {
        return;
    }
    surface_t *fb = display_try_get();
    if (!fb) {
        ++badge_skips;
        return;
    }
    if (badge_frames && since > badge_gap_us) {
        badge_gap_us = since;
    }
    badge_last = now;
    record_pending();
    const unsigned step = badge_step(now);
    /* Once every buffer has its backdrop, reuse exact poses as they become
     * available. Keep drawing missing steps in 3D until unpacking ends. */
    if (badge_playing || (badge_frames >= BADGE_FULL_FRAMES && (flip_filled >> step & 1))) {
        draw_recorded(fb, step);
    } else {
        draw_3d(fb, step);
    }
    ++badge_frames;
    badge_draw_us += TIMER_MICROS(get_ticks() - now);
}

void ki_n64_load_badge_begin(const void *picture, void *(*spare_frame)(void)) {
    /* Only inside the lent fighter cache: freed again before the cache
     * returns, the badge cannot split the memory the fight needs. */
    if (badge_active || loaded_scene >= 0 || !ki_n64_fighter_movie_workspace_lent()) {
        return;
    }
    badge_backdrop = memalign(64, BADGE_BYTES);
    if (!badge_backdrop) {
        debugf("LOAD_BADGE skip=no_memory\n");
        return;
    }
    rspq_wait();
    const void *from = CachedAddr(picture ? picture : display_get_current_framebuffer().buffer);
    data_cache_hit_invalidate((void *)from, BADGE_BYTES);
    memcpy(badge_backdrop, from, BADGE_BYTES);
    erase_still_badge(badge_backdrop);
    data_cache_hit_writeback(badge_backdrop, BADGE_BYTES);
    loading_dso = true;
    badge = dlopen("rom:/opening/rare.dso", RTLD_LOCAL);
    loading_dso = false;
    assertf(badge, "Cannot load the Rare badge: %s", dlerror());
    badge_spin = dlsym(badge, "ki_n64_rare_draw_spin");
    badge_release = dlsym(badge, "ki_n64_rare_release");
    assertf(badge_spin && badge_release, "Incomplete Rare badge");
    void *spare = spare_frame ? spare_frame() : NULL;
    flip = spare ? UncachedAddr(spare) : NULL;
    flip_filled = 0;
    flip_pending = NULL;
    badge_start = get_ticks();
    badge_last = badge_start - TICKS_FROM_US(BADGE_FRAME_US);
    badge_frames = badge_skips = badge_gap_us = badge_draw_us = flip_frames = 0;
    badge_active = true;
    badge_playing = false;
    debugf("LOAD_BADGE begin spare=%u\n", flip != NULL);
    ki_n64_load_badge_service();
    ki_n64_audio_load_idle = ki_n64_load_badge_service;
}

void ki_n64_load_badge_unpacked(void) {
    if (!badge) {
        return;
    }
    rspq_wait();
    record_pending();
    badge_release();
    dlclose(badge);
    badge = NULL;
    badge_spin = NULL;
    badge_release = NULL;
    free(badge_backdrop);
    badge_backdrop = NULL;
    unsigned recorded = 0;
    for (unsigned s = 0; s < BADGE_STEPS; ++s) {
        recorded += flip_filled >> s & 1;
    }
    const unsigned total = TIMER_MICROS(get_ticks() - badge_start);
    debugf("LOAD_BADGE unpacked frames=%u skips=%u ms=%u max_gap_us=%u draw_us=%u recorded=%u\n",
           badge_frames, badge_skips, total / 1000, badge_gap_us,
           badge_frames ? badge_draw_us / badge_frames : 0, recorded);
    badge_playing = recorded > 0;
    if (!badge_playing) {
        ki_n64_audio_load_idle = NULL;
        badge_active = false;
    }
    badge_frames = badge_gap_us = 0;
}

void ki_n64_load_badge_end(void) {
    if (!badge_active) {
        return;
    }
    ki_n64_load_badge_unpacked();
    ki_n64_audio_load_idle = NULL;
    badge_active = badge_playing = false;
    if (flip) {
        /* Leave the spare buffer holding the picture on screen, not the
         * recording, for anything that reads it as the last picture. */
        rspq_wait();
        memcpy(flip, UncachedAddr(display_get_current_framebuffer().buffer), BADGE_BYTES);
    }
    flip = NULL;
    debugf("LOAD_BADGE frames=%u max_gap_us=%u\n", flip_frames, badge_gap_us);
}
