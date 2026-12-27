/* Production N64 frontend with fake media, using the ACTUAL shared session.
 * Synthetic outcomes isolate routing, never claim natural combat/device proof. */
#include "platform/n64/src/frontend/frontend.h"
#include "platform/n64/src/frontend/records_frontend.h"
#include "platform/n64/src/io/assets.h"
#include "platform/n64/src/io/cold_assets.h"
#include "platform/n64/src/audio/audio.h"
#include "platform/n64/src/audio/boxing_gym_native_audio.h"
#include "platform/n64/src/frontend/media/arcade_opening.h"
#include "platform/n64/src/arenas/flat/stage_decode_rsp.h"
#include "platform/n64/src/render/fighters/fighter_runtime.h"
#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_adapter.h"
#include "runtime/cabinet_ui.h"
#include "runtime/records_ui.h"
#include "build/generated/records_ui_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct KiStagePreload {
    bool stopped;
};

unsigned ki_n64_stage_preload_stop(KiStagePreload *p) {
    assert(!p->stopped);
    p->stopped = true;
    return 0;
}

static KiN64Frontend f;
static KiGame game;
static const uint8_t *bound_palettes;
static unsigned bound_count;
static bool selected_colors[2];
static const char *asset_root;
static FILE *files[4];
static unsigned movie_catalog_bytes;
static unsigned asset_opens, metadata_opens, movie_calls, scene_calls, steps, saves, event_count;
static KiSoundEvent events[4096];

/* The credits canvas needs one row beyond a frame. */
static struct {
    uint32_t before[8];
    _Alignas(16) uint16_t pixels[320 * 241];
    uint32_t after[8];
} display, image, media;

static uint32_t pixel_hash = 2166136261u;

void sys_get_heap_stats(heap_stats_t *h) {
    *h = (heap_stats_t){.free = 1000000};
}

uint64_t get_ticks(void) {
    static uint64_t t;
    return ++t;
}

void ki_n64_audio_pump(void) {}

FILE *ki_n64_asset_fopen(const char *name) {
    (void)name;
    return NULL;
}

void ki_n64_audio_event(void *ctx, const KiSoundEvent *e) {
    (void)ctx;
    assert(event_count < 4096);
    events[event_count++] = *e;
}

unsigned ki_n64_audio_name_ticks(unsigned command, unsigned side) {
    assert(command == ki_selection_name_cue(f.session.characters[1], side));
    return 98; /* TJ Combo, the longest name. */
}

int ki_n64_asset_open(const char *name) {
    if (!strcmp(name, "/title-storm.bin")) {
        return -1;
    }
    assert(!strcmp(name, "/selection-ui.bin") || !strcmp(name, "/selection-art.bin") ||
           !strcmp(name, "/ending-metadata.bin") || !strcmp(name, "/records-attract.bin") ||
           !strcmp(name, "/cabinet-title.bin"));
    char path[2048];
    snprintf(path, sizeof path, "%s%s", asset_root, name);
    for (unsigned i = 0; i < 4; ++i) {
        if (!files[i]) {
            files[i] = fopen(path, "rb");
            assert(files[i]);
            ++asset_opens;
            if (!strcmp(name, "/ending-metadata.bin")) {
                ++metadata_opens;
            }
            return (int)i;
        }
    }
    abort();
}

int ki_n64_asset_size(int h) {
    assert(!fseek(files[h], 0, SEEK_END));
    long n = ftell(files[h]);
    assert(n > 0);
    rewind(files[h]);
    return (int)n;
}

bool ki_n64_asset_read_at(int h, uint32_t at, void *out, size_t n) {
    return !fseek(files[h], at, SEEK_SET) && fread(out, 1, n, files[h]) == n;
}

void ki_n64_asset_close(int h) {
    assert(!fclose(files[h]));
    files[h] = NULL;
}

static unsigned opens, closes, cues, services, movie_audio_flushes;
static unsigned discarded_pcm;
static char movie_handle, media_handle;
static uint16_t media_picture[320 * 240];

static KiN64MovieFrames *open_movie(void) {
    ++opens;
    ++movie_calls;
    return (KiN64MovieFrames *)&movie_handle;
}

static KiN64MediaFrames *open_media(void) {
    ++opens;
    ++movie_calls;
    return (KiN64MediaFrames *)&media_handle;
}

KiN64MovieFrames *ki_n64_movie_frames_open(void) {
    return open_movie();
}

KiN64MovieFrames *ki_n64_movie_frames_open_buffer(void *p, unsigned n) {
    assert(p && n);
    return open_movie();
}

void ki_n64_movie_frames_close(KiN64MovieFrames *p) {
    if (p) {
        assert((char *)p == &movie_handle);
        ++closes;
    }
}

void ki_n64_movie_frames_set_verify(KiN64MovieFrames *p, bool on) {
    assert(p);
    (void)on;
}

void ki_n64_movie_frames_draw(KiN64MovieFrames *p, const unsigned c[2], unsigned tick,
                              uint16_t *out) {
    assert(p && c && out);
    (void)tick;
    ++movie_calls;
}

KiN64MediaFrames *ki_n64_media_frames_open(const char *p, const unsigned *c, unsigned n) {
    assert(p && c && n);
    return open_media();
}

KiN64MediaFrames *ki_n64_media_frames_open_buffer(const char *p, const unsigned *c, unsigned n,
                                                  void *s, unsigned cap) {
    assert(s && cap);
    return ki_n64_media_frames_open(p, c, n);
}

KiN64MediaFrames *ki_n64_media_frames_open_workspaces(const char *p, const unsigned *c, unsigned n,
                                                      void *s, unsigned cap, void *d, unsigned dc) {
    assert(s && cap);
    (void)d;
    (void)dc;
    return ki_n64_media_frames_open(p, c, n);
}

void ki_n64_media_frames_close(KiN64MediaFrames *p) {
    if (p) {
        assert((char *)p == &media_handle);
        ++closes;
    }
}

void ki_n64_media_frames_suspend(KiN64MediaFrames *p) {
    assert(p);
}

void ki_n64_media_frames_set_verify(KiN64MediaFrames *p, bool on) {
    assert(p);
    (void)on;
}

const uint16_t *ki_n64_media_frames_pixels(KiN64MediaFrames *p, unsigned c, unsigned tick) {
    assert(p);
    (void)c;
    (void)tick;
    ++movie_calls;
    return media_picture;
}

void ki_n64_media_frames_draw(KiN64MediaFrames *p, unsigned c, unsigned tick, uint16_t *out) {
    assert(p && out);
    (void)c;
    (void)tick;
    ++movie_calls;
}

void ki_n64_media_frames_display(KiN64MediaFrames *p, unsigned c, unsigned tick, uint16_t *out) {
    assert(p && out);
    (void)c;
    (void)tick;
    ++movie_calls;
}

void ki_fighters_source_palettes(const uint8_t *p, unsigned n) {
    bound_palettes = p;
    bound_count = n;
}

void ki_fighters_palette(unsigned p, const uint16_t c[128], const uint16_t g[32]) {
    assert(p < 2);
    selected_colors[p] = c && g;
}

void ki_n64_selection_background_release(void) {}

void stage_decode_rsp_to_rgba(const uint16_t *src, uint16_t *dst) {
    for (unsigned i = 0; i < 320 * 240; ++i) {
        unsigned c = src[i];
        dst[i] = ((c & 31) << 11) | ((c & 0x3e0) << 1) | ((c >> 9) & 62) | 1;
    }
}

KiN64RecordsSaveState ki_n64_records_load(KiN64RecordsStore *s, KiRecords *r) {
    memset(r, 0, sizeof *r);
    return s->state = KI_N64_RECORDS_EMPTY;
}

bool ki_n64_records_save(KiN64RecordsStore *s, const KiRecords *r) {
    assert(r->dirty);
    ++saves;
    s->state = KI_N64_RECORDS_SAVING;
    return true;
}

KiN64RecordsSaveState ki_n64_records_poll(KiN64RecordsStore *s, KiRecords *r) {
    if (s->state == KI_N64_RECORDS_SAVING) {
        r->dirty = false;
        s->state = KI_N64_RECORDS_READY;
    }
    return s->state;
}

void ki_n64_movie_frames_set_interpolation_buffer(KiN64MovieFrames *p, unsigned side, void *b,
                                                  unsigned n) {
    assert(p && side < 2 && b && n);
}

void ki_n64_cart64_versus_picture_workspace(KiN64MovieFrames *p, void *b, unsigned n) {
    assert(p && b && n);
}

void ki_n64_cart64_versus_display(KiN64MovieFrames *p, const unsigned c[2], unsigned tick,
                                  uint16_t *out) {
    assert(p && c && out);
    (void)tick;
    ++movie_calls;
}

void ki_n64_cart64_portrait_display(KiN64MovieFrames *p, unsigned c, unsigned tick, uint16_t *out) {
    assert(p && out);
    (void)c;
    (void)tick;
    ++movie_calls;
}

void ki_n64_cart64_versus_prime(KiN64MovieFrames *p, const unsigned c[2]) {
    assert(p && c);
}

bool ki_n64_cart64_versus_prefetch(KiN64MovieFrames *p, const unsigned c[2]) {
    assert(p && c);
    return false;
}

bool ki_n64_cart64_movie_prefetch(KiN64MediaFrames *p) {
    assert(p);
    return false;
}

bool ki_n64_cart64_ending_prepare(KiN64MediaFrames *p, unsigned c, unsigned frame, bool seek) {
    assert(p);
    (void)c;
    (void)frame;
    (void)seek;
    return true;
}

unsigned ki_n64_cart64_movie_rate(const KiN64MediaFrames *p, unsigned clip) {
    assert(p);
    (void)clip;
    return 1;
}

void ki_n64_cart64_movie_workspace(bool on) {
    (void)on;
}

void ki_n64_opening_release(void) {}

void ki_n64_opening_prepare(unsigned scene, KiN64MediaFrames *p) {
    (void)scene;
    (void)p;
}

bool ki_n64_opening_scene(unsigned scene) {
    (void)scene;
    return false;
}

unsigned ki_n64_opening_picture(unsigned scene, unsigned tick) {
    (void)scene;
    return tick;
}

void ki_n64_opening_draw(surface_t *s, unsigned scene, unsigned tick) {
    (void)s;
    (void)scene;
    (void)tick;
}

void ki_n64_audio_handoff_cue(unsigned command, unsigned tick) {
    (void)command;
    (void)tick;
    ++cues;
}

static bool load_clock_active;

bool ki_n64_audio_load_active(void) {
    return load_clock_active;
}

void ki_n64_audio_load_service(void) {
    ++services;
}

void ki_n64_audio_report(unsigned frame, unsigned tick) {
    (void)frame;
    (void)tick;
}

void ki_n64_audio_tick_flat(void) {}

void ki_n64_audio_switch_movie(void) {
    ++movie_audio_flushes;
}

void ki_n64_audio_discard_pending_pcm(void) {
    ++discarded_pcm;
}

void ki_n64_boxing_gym_audio_leave(void) {}

void ki_n64_ultra64_stop(void) {}

void ki_n64_ultra64_event(void *ctx, const KiSoundEvent *e) {
    ki_n64_audio_event(ctx, e);
}

static uint16_t flash[4][320 * 240];
static unsigned flash_owned;

void ki_n64_fighter_selection_acquire(uint16_t *b[4]) {
    assert(!flash_owned++);
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = flash[i];
    }
}

void ki_n64_fighter_selection_release(void) {
    assert(flash_owned == 1);
    flash_owned = 0;
}

bool ki_n64_bgr555_to_rgba5551(const uint16_t *a, uint16_t *b) {
    (void)a;
    (void)b;
    return false;
}

void ki_n64_title_break_prepare(KiN64TitleBreak *e, const uint16_t *title, uint16_t *tex) {
    (void)e;
    (void)title;
    (void)tex;
}

void ki_n64_title_break_draw(const KiN64TitleBreak *effect, surface_t *display, uint16_t *canvas,
                             uint16_t *textures, unsigned tick) {
    (void)effect;
    (void)display;
    (void)canvas;
    (void)textures;
    (void)tick;
}

int ki_n64_media_lz4(const uint8_t *a, size_t n, uint8_t *b, size_t m) {
    (void)a;
    (void)n;
    (void)b;
    (void)m;
    abort();
}

int dfs_rom_size(const char *p) {
    assert(!strcmp(p, "/fmv/index.bin"));
    return movie_catalog_bytes;
}

void data_cache_hit_writeback(const volatile void *p, unsigned long n) {
    (void)p;
    (void)n;
}

void data_cache_hit_invalidate(volatile void *p, unsigned long n) {
    (void)p;
    (void)n;
}

void data_cache_hit_writeback_invalidate(volatile void *p, unsigned long n) {
    (void)p;
    (void)n;
}

void data_cache_writeback_invalidate_all(void) {}

void sys_hw_memset16(void *p, uint16_t v, size_t n) {
    uint16_t *q = p;
    for (size_t i = 0; i < n / 2; ++i) {
        q[i] = v;
    }
}

static const surface_t *attached;

void rdpq_attach(const surface_t *a, const surface_t *z) {
    assert(a && !z && !attached);
    attached = a;
}

void rdpq_set_mode_copy(bool t) {
    (void)t;
}

void rdpq_set_mode_standard(void) {}

void rdpq_mode_filter(int mode) {
    assert(mode == FILTER_BILINEAR);
}

void rdpq_mode_dithering(int mode) {
    assert(mode == DITHER_BAYER_NONE);
}

void rdpq_tex_blit(const surface_t *surface, float x, float y, const rdpq_blitparms_t *parms) {
    assert(attached && !x && !y);
    if (!parms) {
        memcpy(attached->buffer, surface->buffer, 320 * 240 * 2);
        return;
    }
    assert(parms->filtering && surface->width * parms->scale_x == 320 &&
           surface->height * parms->scale_y == 240);
    const uint16_t *source = surface->buffer;
    uint16_t *target = attached->buffer;
    for (int row = 0; row < 240; ++row) {
        for (int col = 0; col < 320; ++col) {
            const int sy = (int)(row / parms->scale_y), sx = (int)(col / parms->scale_x);
            target[row * 320 + col] = source[sy * surface->width + sx];
        }
    }
}

void rdpq_detach_wait(void) {
    assert(attached);
    attached = NULL;
}

int stage_decode_rsp_copy_frame(const uint16_t *a, uint16_t *b) {
    memcpy(b, a, 320 * 240 * 2);
    return 1;
}

int stage_decode_rsp_copy_canvas(const uint16_t *a, uint16_t *b) {
    memcpy(b, a, 320 * 240 * 2);
    return 1;
}

void stage_decode_rsp_credits_half(const uint16_t *a, uint16_t *b) {
    memcpy(b, a, 320 * 240 * 2);
}

bool ki_n64_asset_load_into(const char *name, void *out, unsigned cap, int *bytes) {
    int h = ki_n64_asset_open(name);
    int n = ki_n64_asset_size(h);
    assert((unsigned)n <= cap);
    bool ok = ki_n64_asset_read_at(h, 0, out, (size_t)n);
    ki_n64_asset_close(h);
    *bytes = n;
    return ok;
}

static void guards(void) {
    for (unsigned i = 0; i < 8; ++i) {
        assert(display.before[i] == 0x13572468 && display.after[i] == 0x24681357 &&
               image.before[i] == 0x13572468 && image.after[i] == 0x24681357 &&
               media.before[i] == 0x13572468 && media.after[i] == 0x24681357);
    }
}

static void draw(void) {
    surface_t fb = {.buffer = display.pixels};
    ki_n64_frontend_draw(&f, &fb, false);
    guards();
    for (unsigned i = 0; i < 320 * 240; ++i) {
        pixel_hash = (pixel_hash ^ display.pixels[i]) * 16777619u;
    }
}

static uint32_t display_region_hash(unsigned left, unsigned top, unsigned right, unsigned bottom) {
    uint32_t hash = 2166136261u;
    for (unsigned y = top; y < bottom; ++y) {
        for (unsigned x = left; x < right; ++x) {
            hash = (hash ^ display.pixels[y * 320 + x]) * 16777619u;
        }
    }
    return hash;
}

static bool scene(surface_t *fb, const KiGame *g, void *ctx) {
    assert(g == &game && ctx == &scene_calls);
    ++scene_calls;
    uint16_t *p = fb->buffer;
    for (unsigned i = 0; i < 320 * 240; ++i) {
        p[i] = (uint16_t)(i * 139u) | 1;
    }
    return true;
}

static bool step(unsigned h0, unsigned h1, unsigned p0, unsigned p1, bool confirm, bool back) {
    const unsigned held[2] = {h0, h1}, pressed[2] = {p0, p1};
    unsigned out[2];
    unsigned tick = f.session.ticks, game_tick = (unsigned)game.simulation.tick;
    KiSessionPhase old = f.session.phase;
    unsigned old_ticks = f.session.phase_ticks;
    bool advance = ki_n64_frontend_step(&f, &game, held, pressed, confirm, back, out);
    ++steps;
    assert(f.session.ticks == tick + 1 && (unsigned)game.simulation.tick == game_tick);
    bool old_backdrop = ki_n64_frontend_backdrop_screen(&f.session, old);
    bool use_backdrop = ki_n64_frontend_backdrop_screen(&f.session, f.session.phase);
    if (!old_backdrop && use_backdrop) {
        KiSessionPhase capture = old;
        f.records_capture = capture == KI_SESSION_VICTORY_MOVIE || capture == KI_SESSION_CREDITS
                                ? NULL
                                : display.pixels;
        assert(ki_n64_records_frontend_capture(&f, capture, old_ticks, &game,
                                               capture == KI_SESSION_CREDITS ? NULL : scene,
                                               &scene_calls));
        f.records_capture = NULL;
        assert(f.records_backdrop == image.pixels && !f.records_backdrop_owned);
    }
    if (old_backdrop && !use_backdrop) {
        ki_n64_records_frontend_release(&f);
    }
    ki_n64_frontend_sync(&f);
    guards();
    return advance;
}

static bool neutral(void) {
    return step(0, 0, 0, 0, false, false);
}

/* Play a movie phase to its end. The fake backends must have been opened. */
static void play(KiSessionPhase movie) {
    const unsigned before = movie_calls;
    unsigned ticks = 0;
    assert(f.session.phase == movie);
    while (f.session.phase == movie) {
        assert(ki_n64_frontend_ui(&f));
        draw();
        assert(!neutral());
        assert(++ticks < 4000);
    }
    assert(movie_calls > before);
}

enum { INPUT_LEFT = 1, INPUT_LP = 16 };

static void check_eyedol_portrait(unsigned side) {
    static uint16_t expected[320 * 240];
    const int y = side ? 191 : 4;
    assert(f.session.characters[side] == KI_CHARACTER_EYEDOL);
    ki_selection_backdrop_draw(&f.selection, expected, 0);
    ki_selection_art_portrait(&f.selection.art, expected, 11, 1, 138, y);
    ki_selection_widget(&f.selection, expected, 0x38, side, 139, y + 2);
    stage_decode_rsp_to_rgba(expected, expected);
    draw();
    for (int row = y; row < y + 46; ++row) {
        assert(!memcmp(display.pixels + row * 320 + 138, expected + row * 320 + 138,
                       44 * sizeof(uint16_t)));
    }
}

static void reset_result(unsigned mode, unsigned winner, unsigned bout, unsigned display_code) {
    memset(&game, 0, sizeof game);
    game.simulation.tick = 77;
    const unsigned human_side = mode == KI_SESSION_ARCADE ? f.session.input_player : 0;
    const unsigned loser = winner ^ human_side ^ 1;
    game.combat.vitals[loser].defeated = 1;
    game.combat.finishing.result_owner = 8 + loser;
    game.combat.finishing.result_ticks = 60;
    game.combat.finishing.display = display_code;
    game.combat.vitals[human_side].score = 12345;
    f.session.mode = mode;
    f.session.phase = KI_SESSION_RESULT;
    f.session.phase_ticks = 177;
    f.session.winner = winner;
    f.session.bout = bout;
    f.session.ladder_initials[0] = 0; /* Each result fixture starts an independent run. */
    f.session.record_flags = 0;
    f.session.records_checked = false;
    f.session.draw_rematch = false;
    f.session.fight_ticks = 0;
}

static void check_attract_story_hold(void) {
    /* The v1.5d story holds run 676–786 vblanks from full text to the next
     * scene. The synthetic decoder still draws the original text and font. */
    static const unsigned hold_ticks[] = {758, 774, 756, 786, 772, 764, 748, 692, 676, 740};
    for (unsigned character = 0; character < KI_REGULAR_CHARACTER_COUNT; ++character) {
        const unsigned scene = ki_fmv_story_scene[character];
        const unsigned duration = ki_fmv_duration(EXTRA_STORY, character);
        const unsigned start = ki_fmv_story_tick(character, 0);
        const unsigned full = duration - hold_ticks[scene - 6];
        assert(duration == ki_attract_arcade_scene_ticks(1, scene) && full > 0 && full < duration);

        memset(display.pixels, 0, sizeof display.pixels);
        memset(image.pixels, 0, sizeof image.pixels);
        ki_attract_home_overlay(&f.selection, display.pixels, 1, start + duration - 1);
        ki_attract_home_overlay(&f.selection, image.pixels, 1, start + full);
        assert(!memcmp(display.pixels, image.pixels, sizeof display.pixels));

        memset(image.pixels, 0, sizeof image.pixels);
        ki_attract_home_overlay(&f.selection, image.pixels, 1, start + full - 1);
        assert(memcmp(display.pixels, image.pixels, sizeof display.pixels));
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    asset_root = argv[1];
    for (unsigned i = 0; i < 8; ++i) {
        display.before[i] = image.before[i] = media.before[i] = 0x13572468;
        display.after[i] = image.after[i] = media.after[i] = 0x24681357;
    }
    f.bank_bytes = 2400000;
    f.bank = malloc(f.bank_bytes);
    assert(f.bank);
    f.records_scratch = image.pixels;
    f.media_scratch = media.pixels;
    f.media_scratch_bytes = sizeof media.pixels;
#if !KI_RECORDS_BACKDROP_EXTERNAL
    char record_path[2048];
    snprintf(record_path, sizeof record_path, "%s/records-attract.bin", asset_root);
    FILE *record = fopen(record_path, "rb");
    assert(record);
    assert(!fseek(record, 0, SEEK_END));
    long record_bytes = ftell(record);
    rewind(record);
    void *packet = malloc(record_bytes);
    assert(packet && fread(packet, 1, record_bytes, record) == (size_t)record_bytes);
    fclose(record);
    assert(ki_records_attract_init(packet, record_bytes));
    free(packet);
#endif
    const unsigned characters[2] = {0, 6};
    ki_n64_frontend_boot(&f, characters);
    assert(f.session.phase == KI_SESSION_ATTRACT_MOVIE && f.ui && !metadata_opens);
    draw();
    check_attract_story_hold();
    /* Same frontend_stop called by Z+direction character/stage shortcuts.
     * Exercise both direct boot exit and selected-match exit; poison the
     * arena/menu bank to catch a pointer into its released selection storage. */
    uint8_t original_palettes[67 * 256];
    memcpy(original_palettes, f.selection.palettes, sizeof original_palettes);
    assert(bound_palettes == f.source_palettes && bound_count == 67);
    ki_n64_frontend_stop(&f);
    memset(f.bank, 0xa5, f.bank_bytes);
    assert(bound_palettes == f.source_palettes && bound_count == 67);
    assert(!memcmp(bound_palettes, original_palettes, sizeof original_palettes));
    assert(!selected_colors[0] && !selected_colors[1]);
    ki_n64_frontend_boot(&f, characters);
    ki_n64_frontend_capture_palettes(&f);
    ki_n64_frontend_apply_palettes(&f, &game);
    assert(selected_colors[0] && selected_colors[1]);
    ki_n64_frontend_stop(&f);
    memset(f.bank, 0x5a, f.bank_bytes);
    assert(bound_palettes == f.source_palettes && bound_count == 67);
    assert(!memcmp(bound_palettes, original_palettes, sizeof original_palettes));
    assert(!selected_colors[0] && !selected_colors[1]);
    ki_n64_frontend_boot(&f, characters);
    assert(event_count >= 2 && events[event_count - 1].tick == 0 &&
           events[event_count - 1].source == 0x88029f48 && events[event_count - 1].value == 35);
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_TITLE);
    draw();
    f.title_row = KI_N64_TITLE_HIGH_SCORES;
    draw();
    const uint32_t title = display_region_hash(0, 0, 320, 240);
    const unsigned before_scores = asset_opens;
    const unsigned no_input[2] = {0};
    unsigned sound_output[2];
    assert(!ki_n64_frontend_step(&f, &game, no_input, no_input, true, false, sound_output) &&
           f.title_scores_open && f.title_scores_page == 0);
    const unsigned before_score_audio = services;
    load_clock_active = true;
    ki_n64_frontend_sync(&f);
    load_clock_active = false;
    /* Service pending audio after the read and after each of the 15 decode rows. */
    assert(services == before_score_audio + 16);
    assert(asset_opens == before_scores + 1 && flash_owned);
    memset(display.pixels, 0, sizeof display.pixels);
    ki_records_attract_overlay(&f.selection, display.pixels, &f.records, 32);
    const uint32_t speed_heading = display_region_hash(0, 0, 320, 47);
    memset(display.pixels, 0, sizeof display.pixels);
    ki_selection_widget(&f.selection, display.pixels, 0x40, 0, 160, 30);
    assert(display_region_hash(0, 0, 320, 47) == speed_heading);
    draw();
    const uint32_t speed = display_region_hash(0, 0, 320, 240);
    const uint32_t empty_first_row = display_region_hash(75, 51, 235, 67);
    const uint32_t empty_last_row = display_region_hash(75, 204, 235, 220);
    f.records.speed[0] = (KiSpeedRecord){.centiseconds = 1234, .initials = "ACE"};
    draw();
    assert(display_region_hash(75, 51, 235, 67) != empty_first_row);
    assert(display_region_hash(75, 204, 235, 220) == empty_last_row);
    f.records.speed[0] = (KiSpeedRecord){0};
    assert(!step(0, 0, KI_FMV_HOLD_RIGHT, 0, false, false) && f.title_scores_page == 1);
    draw();
    const uint32_t scores = display_region_hash(0, 0, 320, 240);
    assert(scores != speed);
    assert(!step(0, 0, KI_FMV_HOLD_RIGHT, 0, false, false) && f.title_scores_page == 2);
    draw();
    const uint32_t combos = display_region_hash(0, 0, 320, 240);
    assert(combos != scores);
    assert(!step(0, 0, KI_FMV_HOLD_LEFT, 0, false, false) && f.title_scores_page == 1);
    draw();
    assert(display_region_hash(0, 0, 320, 240) == scores);
    assert(!step(0, 0, KI_FMV_HOLD_LEFT, 0, false, false) && f.title_scores_page == 0);
    draw();
    assert(display_region_hash(0, 0, 320, 240) == speed);
    assert(!step(0, 0, KI_FMV_HOLD_LEFT, 0, false, false) &&
           f.title_scores_page == KI_RECORD_TABLE_PAGES - 1);
    draw();
    assert(display_region_hash(0, 0, 320, 240) != speed);
    assert(!step(0, 0, KI_FMV_HOLD_RIGHT, 0, false, false) && f.title_scores_page == 0);
    assert(!step(0, 0, KI_FMV_HOLD_RIGHT, 0, false, false) && f.title_scores_page == 1);
    draw();
    assert(display_region_hash(0, 0, 320, 240) == scores);
    assert(!step(0, 0, 0, 0, false, true) && !f.title_scores_open && !flash_owned);
    draw();
    assert(asset_opens == before_scores + 1 && display_region_hash(0, 0, 320, 240) == title);
    /* The Extras soundtrack uses the existing DCS commands and restores title music on Back. */
    f.title_row = KI_N64_TITLE_EXTRAS;
    assert(!ki_n64_frontend_step(&f, &game, no_input, no_input, true, false, sound_output) &&
           f.extras_open);
    draw();
    assert(display.pixels[106 * 320 + 76] == 0xfd01);
    assert(!step(0, 0, 8, 0, false, false) && f.extras_menu.row == 1);
    draw();
    assert(display.pixels[106 * 320 + 76] != 0xfd01);
    assert(display.pixels[125 * 320 + 76] == 0xfd01);
    unsigned sound = event_count;
    assert(!step(0, 0, 0, 0, true, false) && f.extras_menu.page == FMV_SOUND_TEST);
    assert(event_count == sound + 1 && events[sound].direct && events[sound].value == 0);
    draw();
    const uint32_t idle_meter = display_region_hash(80, 130, 240, 190);
    const uint32_t idle_clouds = display_region_hash(245, 8, 312, 50);
    assert(!step(0, 0, 0, 0, true, false) && f.extras_menu.sound_playing);
    assert(events[sound + 1].value == 9);
    draw();
    const uint32_t playing_meter = display_region_hash(80, 130, 240, 190);
    const uint32_t playing_clouds = display_region_hash(245, 8, 312, 50);
    assert(playing_meter != idle_meter);
    for (unsigned tick = 0; tick < 6; ++tick) {
        assert(!neutral());
    }
    draw();
    assert(display_region_hash(80, 130, 240, 190) != playing_meter);
    assert(display_region_hash(245, 8, 312, 50) != playing_clouds);
    assert(!step(0, 0, 2, 0, false, false) && !f.extras_menu.sound_playing);
    assert(events[sound + 2].value == 0);
    draw();
    assert(display_region_hash(80, 130, 240, 190) == idle_meter);
    assert(display_region_hash(245, 8, 312, 50) == idle_clouds);
    assert(!step(0, 0, 0, 0, true, false) && f.extras_menu.sound_playing);
    assert(events[sound + 3].value == 14);
    assert(!step(0, 0, 0, 0, false, true) && f.extras_menu.page == FMV_EXTRAS);
    assert(event_count == sound + 6 && events[sound + 4].value == 0 &&
           events[sound + 5].value == 9);
    assert(!step(0, 0, 4, 0, false, false) && f.extras_menu.row == 0);
    assert(!step(0, 0, 0, 0, true, false) && f.extras_menu.page == FMV_CATEGORIES);
    assert(!step(0, 0, 0, 0, true, false) && f.extras_menu.page == FMV_FIGHTER);
    /* The fighter carousel wraps to Eyedol, who requires his own Arcade clear. */
    assert(!step(0, 0, 1, 0, false, false) && f.extras_menu.character == KI_CHARACTER_EYEDOL);
    assert(!ki_fmv_fighter_unlocked(&f.extras_menu, f.records.arcade_clears));
    f.records.arcade_clears |= 1u << KI_CHARACTER_EYEDOL;
    assert(ki_fmv_fighter_unlocked(&f.extras_menu, f.records.arcade_clears));
    assert(ki_fmv_has_clip(EXTRA_VERSUS, &f.extras_menu, false));
    assert(!ki_fmv_has_clip(EXTRA_VICTORY, &f.extras_menu, false));
    f.records.arcade_clears &= ~(1u << KI_CHARACTER_EYEDOL);
    assert(!step(0, 0, 2, 0, false, false) && f.extras_menu.character == KI_CHARACTER_COMBO);
    f.extras_debug_unlock = true;
    sound = event_count;
    for (unsigned clip = EXTRA_STORY; clip <= EXTRA_VERSUS; ++clip) {
        assert(ki_fmv_menu_clip(&f.extras_menu) == clip);
        assert(!step(0, 0, 0, 0, true, false) && f.extras_playing);
        assert(!neutral());
        assert(event_count == sound);
        const unsigned discard_before = discarded_pcm, flush_before = movie_audio_flushes;
        const bool pause_button = clip == EXTRA_STORY;
        assert(!step(0, 0, pause_button ? 0 : 2, 0, pause_button, false) &&
               f.extras_transport.paused);
        assert(event_count == sound + 1 && events[sound].source == 0x8802bdd8 &&
               events[sound].value == 0 && discarded_pcm == discard_before + 1);
        assert(!step(0, 0, 1, 0, false, false) && f.extras_transport.paused);
        assert(!step(0, 0, 0, 0, true, false) && !f.extras_transport.paused);
        assert(!neutral());
        assert(!step(0, 0, 0, 0, true, false) && f.extras_transport.paused);
        assert(event_count == sound + 1 && discarded_pcm == discard_before + 1 &&
               movie_audio_flushes == flush_before);
        assert(!step(0, 0, 0, 0, false, true) && !f.extras_playing);
        assert(event_count == sound + 2 && events[sound + 1].source == 0x88022e6c &&
               events[sound + 1].value == 9 && movie_audio_flushes == flush_before + 1);
        sound = event_count;

        assert(!step(0, 0, 0, 0, true, false) && f.extras_playing);
        const unsigned duration = ki_fmv_duration(clip, f.extras_menu.character);
        for (unsigned tick = 0; tick < duration; ++tick) {
            assert(!neutral() && f.extras_playing);
        }
        assert(!neutral() && !f.extras_playing);
        assert(event_count == sound);
        if (clip == EXTRA_STORY) {
            assert(!step(0, 0, 8, 0, false, false));
        }
    }
    f.extras_debug_unlock = false;
    assert(!step(0, 0, 0, 0, false, true) && f.extras_menu.page == FMV_CATEGORIES);
    assert(!step(0, 0, 0, 0, false, true) && f.extras_menu.page == FMV_EXTRAS);
    assert(!step(0, 0, 0, 0, false, true) && !f.extras_open);
    f.title_row = KI_N64_TITLE_ARCADE;
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_SELECT);
    draw();
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_CONFIRM);
    for (unsigned i = 0; i < KI_SESSION_CONFIRM_TICKS; ++i) {
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_LADDER);
    /* Simulate a speculative load that the match cannot use. */
    KiStagePreload preload = {0};
    assert(ki_selection_flash_offset(&f.selection) > 0);
    /* Joining on an unsupported archive keeps both selection assets resident.
     * A partial directory read can borrow flash frames without a live handle. */
    KiSession ladder = f.session;
    const unsigned before_join = asset_opens;
    f.stage_preload_attempted = true;
    ki_session_join(&f.session, 0, (unsigned[2]){0});
    ki_n64_frontend_sync(&f);
    assert(f.session.phase == KI_SESSION_SELECT && asset_opens == before_join);
    f.selection_flash_borrowed = true;
    ki_n64_frontend_sync(&f);
    assert(asset_opens == before_join + 2 && !f.selection_flash_borrowed &&
           !f.stage_preload_attempted);
    f.session = ladder;
    ki_n64_frontend_sync(&f);
    f.stage_preload_attempted = f.selection_flash_borrowed = true;
    f.stage_preload = &preload;
    draw();
    unsigned wait = 0;
    const unsigned before_name = event_count;
    while (f.session.phase == KI_SESSION_LADDER) {
        assert(!neutral());
        assert(++wait < 300);
    }
    assert(f.session.phase == KI_SESSION_VERSUS_MOVIE);
    assert(event_count == before_name + 1 && events[before_name].source == 0x880242f8);
    assert(f.session.ticks - events[before_name].tick == 98);
    draw();
    assert(event_count > before_name + 1 && events[before_name + 1].value == 231);
    play(KI_SESSION_VERSUS_MOVIE);
    assert(f.session.phase == KI_SESSION_MATCH_LOAD && !f.session.phase_ticks);
    draw();
    for (unsigned i = 0; i < KI_SESSION_LOAD_TICKS; ++i) {
        assert(neutral() == (i + 1 == KI_SESSION_LOAD_TICKS));
    }
    assert(f.session.phase == KI_SESSION_READY && f.session.reset_match);
    assert(preload.stopped && !f.stage_preload && !f.stage_preload_attempted);
    for (unsigned i = 0; i < KI_SESSION_READY_TICKS; ++i) {
        assert(neutral());
    }
    assert(f.session.phase == KI_SESSION_FIGHT);
    /* The cartridge follows the arcade clock, including moves at expiry. */
    f.session.clock_ticks = 99 * KI_SESSION_SECOND;
    game.match_clock = 1;
    assert(neutral() && f.session.phase == KI_SESSION_FIGHT);
    game.match_clock = 0;
    game.simulation.fighters[0].action_visual = true;
    game.simulation.fighters[0].action_group = 23;
    assert(neutral() && f.session.phase == KI_SESSION_FIGHT);
    assert(ki_session_timeout_banner_visible(&f.session, &game));
    game.simulation.fighters[0].action_visual = false;
    assert(!neutral() && f.session.phase == KI_SESSION_RESULT && f.session.timed_out);
    /* Neutral scoring updates finish before the victory movie. */
    reset_result(KI_SESSION_ARCADE, 0, 0, 1);
    f.session.fight_ticks = 2 * KI_SESSION_SECOND + 15;
    game.combat.finishing.result_ticks = 61;
    assert(neutral() && f.session.phase == KI_SESSION_RESULT);
    game.combat.finishing.result_ticks = 60;
    assert(!neutral() && f.session.phase == KI_SESSION_VICTORY_MOVIE && f.session.score[0] == 0 &&
           f.session.pending_record.score == 12345 && f.session.bout == 0);
    assert(f.session.pending_record.centiseconds == 225 &&
           (f.session.record_flags & KI_RECORD_SPEED));
    play(KI_SESSION_VICTORY_MOVIE);
    assert(f.session.phase == KI_SESSION_INITIALS && !scene_calls);
    assert(ki_n64_records_frontend_draw(&f, display.pixels));
    const int speed_y = 55 + 9 * !!(f.session.record_flags & KI_RECORD_SCORE) +
                        9 * !!(f.session.record_flags & KI_RECORD_COMBO);
    const uint32_t speed_qualify = display_region_hash(0, 0, 320, 240);
    /* A repeat qualification keeps the labels and leaves the grid area untouched. */
    const uint32_t labels = display_region_hash(0, 0, 320, 85);
    memcpy(f.session.ladder_initials, "ABC", 4);
    assert(ki_n64_records_frontend_draw(&f, display.pixels));
    assert(display_region_hash(0, 0, 320, 85) == labels);
    assert(!memcmp(display.pixels + 320 * 90, f.records_backdrop + 320 * 90,
                   320 * 150 * sizeof(uint16_t)));
    f.session.ladder_initials[0] = 0;
    f.session.record_flags &= ~KI_RECORD_SPEED;
    assert(ki_n64_records_frontend_draw(&f, display.pixels));
    assert(display_region_hash(0, 0, 320, 240) != speed_qualify);
    f.session.record_flags |= KI_RECORD_SPEED;
    ki_selection_qualify(&f.selection, display.pixels, 1, ki_record_qualify_palette, 125, speed_y);
    ki_selection_qualify(&f.selection, display.pixels, 5, ki_record_qualify_palette, 160, speed_y);
    assert(display_region_hash(0, 0, 320, 240) == speed_qualify);
    draw();
    unsigned before_initials = event_count - 1;
    assert(events[before_initials].source == 0x88027d10 && events[before_initials].value == 14 &&
           events[before_initials].direct);
    /* Original attack-release initials completion and score submission remain. */
    neutral();
    step(16, 0, 16, 0, false, false);
    neutral();
    assert(f.session.initial_completion == 30);
    assert(event_count == before_initials + 1);
    for (unsigned i = 0; i < 29; ++i) {
        neutral();
    }
    assert(f.session.phase == KI_SESSION_LADDER && f.session.bout == 1 && f.session.score[0] == 0 &&
           f.records.scores[0].score == 12345 && f.records.dirty);
    assert(f.records.speed[0].centiseconds == 225 &&
           !strcmp(f.records.speed[0].initials, f.records.scores[0].initials));
    ki_n64_frontend_records_poll(&f);
    ki_n64_frontend_records_poll(&f);
    assert(saves == 1 && !f.records.dirty && f.records_store.state == KI_N64_RECORDS_READY);
    /* A qualifying versus winner enters initials (MAME), then the victory
     * hands off to the losing port's countdown. Later checks expect the
     * arcade table, so this record is undone afterwards. */
    const KiRecords arcade_records = f.records;
    reset_result(KI_SESSION_VERSUS, 0, 0, 1);
    game.combat.vitals[0].score = 54321;
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_VICTORY_MOVIE);
    play(KI_SESSION_VICTORY_MOVIE);
    assert(f.session.phase == KI_SESSION_INITIALS && f.session.pending_record.score == 54321);
    draw();
    neutral();
    step(0, 16, 0, 16, false, false);
    neutral();
    assert(!f.session.initial_completion);
    step(16, 0, 16, 0, false, false);
    neutral();
    assert(f.session.initial_completion == 30);
    for (unsigned i = 0; i < 29; ++i) {
        neutral();
    }
    assert(f.session.phase == KI_SESSION_VERSUS_CONTINUE && f.records_backdrop == image.pixels &&
           f.records.scores[0].score == 54321);
    f.records = arcade_records;
    draw();
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_VERSUS_CONTINUE);
    ki_session_cabinet_input(&f.session, 0, 2);
    /* The winner may choose again too. */
    assert(!neutral() && f.session.phase == KI_SESSION_SELECT && !f.session.confirmed[0] &&
           !f.session.confirmed[1] && !f.records_backdrop);
    reset_result(KI_SESSION_VERSUS, 1, 0, 1);
    assert(!neutral() && f.session.phase == KI_SESSION_VICTORY_MOVIE);
    play(KI_SESSION_VICTORY_MOVIE);
    assert(f.session.phase == KI_SESSION_VERSUS_CONTINUE && !scene_calls);
    draw();
    unsigned before_beats = event_count;
    f.session.phase_ticks = 241;
    assert(!step(16, 0, 16, 0, false, false) && f.session.phase_ticks == 246);
    assert(event_count == before_beats + 1 && events[before_beats].source == 0x88028794 &&
           events[before_beats].value == 1322 && events[before_beats].direct);
    assert(!neutral() && event_count == before_beats + 1);
    f.session.phase_ticks = KI_SESSION_CABINET_CONTINUE_TICKS - 1;
    assert(!neutral() && f.session.phase == KI_SESSION_LADDER && f.session.input_player == 1 &&
           !f.records_backdrop);
    /* The native countdown uses a retained, dim scene and a coin-free prompt. */
    reset_result(KI_SESSION_ARCADE, 1, 2, 1);
    f.session.records = NULL;
    unsigned before_continue = event_count;
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_CONTINUE);
    assert(event_count == before_continue + 2 && events[before_continue].source == 0x880276e4 &&
           events[before_continue].value == 14 && events[before_continue].direct);
    assert(events[before_continue + 1].source == 0x88028614 &&
           events[before_continue + 1].value == 1394 &&
           events[before_continue + 1].tick == events[before_continue].tick);
    assert(ki_n64_frontend_ui(&f) && f.records_backdrop == image.pixels && scene_calls == 1);
    static uint16_t expected[320 * 240];
    memcpy(expected, image.pixels, sizeof expected);
    ki_cabinet_continue_draw(&f.selection, expected, 9, 1, 1, 0, -1);
    memcpy(expected + 90 * 320, image.pixels + 90 * 320, 18 * 320 * sizeof *expected);
    stage_decode_rsp_to_rgba(expected, expected);
    draw();
    assert(!memcmp(display.pixels, expected, sizeof expected));
    before_beats = event_count;
    for (unsigned i = 0; i < 153; ++i) {
        assert(!neutral());
    }
    assert(event_count == before_beats);
    assert(!neutral() && event_count == before_beats + 1 && events[before_beats].value == 1322);
    assert(ki_cabinet_continue_counter(f.session.phase_ticks) == 9);
    assert(!neutral() && ki_cabinet_continue_counter(f.session.phase_ticks) == 8);
    const unsigned before_hold = f.session.phase_ticks;
    assert(!step(16, 0, 16, 0, false, false) && f.session.phase == KI_SESSION_CONTINUE);
    assert(!step(16, 0, 0, 0, false, false) && f.session.phase_ticks == before_hold + 10);
    assert(!neutral() && f.session.phase_ticks == before_hold + 11);
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_SELECT &&
           f.session.continuing && f.session.bout == 2 && !f.session.reset_match &&
           !f.records_backdrop);
    /* A qualifying loss starts the loop on initials and carries it into Continue. */
    reset_result(KI_SESSION_ARCADE, 1, 2, 1);
    f.session.fight_ticks = KI_SESSION_SECOND;
    f.session.records = &f.records;
    game.combat.vitals[1].score = 22222;
    before_initials = event_count;
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_INITIALS &&
           scene_calls == 2);
    assert(!(f.session.record_flags & KI_RECORD_SPEED));
    assert(event_count == before_initials + 1 && events[before_initials].source == 0x88027d10 &&
           events[before_initials].value == 14);
    f.session.initial_completion = 2;
    assert(!neutral() && f.session.phase == KI_SESSION_CONTINUE &&
           event_count == before_initials + 2);
    assert(events[before_initials + 1].source == 0x88028614 &&
           events[before_initials + 1].value == 1394);
    before_beats = event_count;
    for (unsigned i = 0; i < KI_SESSION_CABINET_CONTINUE_TICKS - 1; ++i) {
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_CONTINUE &&
           ki_cabinet_continue_counter(f.session.phase_ticks) == 0);
    assert(event_count == before_beats + 8);
    for (unsigned i = 0; i < 8; ++i) {
        assert(events[before_beats + i].source == 0x88028794 &&
               events[before_beats + i].value == 1322 &&
               events[before_beats + i].tick == events[before_beats].tick + 90 * i);
    }
    assert(!neutral() && f.session.phase == KI_SESSION_GAME_OVER &&
           f.records_backdrop == image.pixels && scene_calls == 2);
    assert(event_count == before_beats + 9 && events[before_beats + 8].direct &&
           events[before_beats + 8].value == 0);
    draw();
    assert(event_count == before_beats + 9);
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_SELECT &&
           !f.session.continuing && !f.records_backdrop);
    /* Final boss completion keeps score/ending branch and text-only credits. */
    reset_result(KI_SESSION_ARCADE, 0, KI_SESSION_LADDER_BOUTS - 1, 1);
    f.session.records = NULL;
    assert(!neutral() && f.session.phase == KI_SESSION_BOSS_MOVIE &&
           f.session.bout == KI_SESSION_LADDER_BOUTS);
    draw();
    play(KI_SESSION_BOSS_MOVIE);
    assert(f.session.phase == KI_SESSION_ENDING_MOVIE);
    play(KI_SESSION_ENDING_MOVIE);
    unsigned before = event_count - 1;
    assert(f.session.phase == KI_SESSION_CREDITS && f.endings && metadata_opens == 1);
    assert(event_count == before + 1 && events[before].value == 0);
    draw();
    ki_n64_frontend_sync(&f);
    assert(event_count == before + 1);
    for (unsigned i = 0; i < KI_CREDITS_TICKS; ++i) {
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_TITLE && !f.endings);
    assert(event_count == before + 5 && events[before + 1].value == 77 &&
           events[before + 1].tick == events[before].tick + 1 && events[before + 2].value == 78 &&
           events[before + 2].source == 0x8802a5f8 && events[before + 3].value == 0 &&
           events[before + 3].source == 0x8802bdd8 && events[before + 4].value == 9 &&
           events[before + 4].source == 0x88022e6c &&
           events[before + 4].tick == events[before + 3].tick);
    ki_n64_frontend_sync(&f);
    assert(event_count == before + 5);
    assert(ki_n64_frontend_ui(&f));
    draw();
    /* A qualifying final win keeps its record through the entire credits.
     * The stage has already closed, and the original starts initials on black. */
    reset_result(KI_SESSION_ARCADE, 0, KI_SESSION_LADDER_BOUTS - 1, 1);
    f.session.records = &f.records;
    game.combat.vitals[1].score = 23456;
    assert(!neutral() && f.session.phase == KI_SESSION_BOSS_MOVIE);
    play(KI_SESSION_BOSS_MOVIE);
    play(KI_SESSION_ENDING_MOVIE);
    assert(f.session.phase == KI_SESSION_CREDITS);
    assert(f.session.record_flags & KI_RECORD_SCORE);
    memset(image.pixels, 0xff, sizeof image.pixels);
    for (unsigned i = 0; i < KI_CREDITS_TICKS; ++i) {
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_INITIALS && !f.endings && scene_calls == 2);
    for (unsigned i = 0; i < 320 * 240; ++i) {
        assert(f.records_backdrop[i] == 0);
    }
    draw();
    neutral();
    step(16, 0, 16, 0, false, false);
    neutral();
    assert(f.session.initial_completion == 30);
    before = event_count;
    for (unsigned i = 0; i < 29; ++i) {
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_TITLE && !f.records_backdrop &&
           f.records.scores[0].score == 23456);
    assert(event_count == before + 1 && events[before].source == 0x88022e6c &&
           events[before].value == 9);
    /* A fresh second-pad press leaves rolling credits and saves a qualifying score. */
    reset_result(KI_SESSION_ARCADE, 0, KI_SESSION_LADDER_BOUTS - 1, 1);
    f.session.records = &f.records;
    game.combat.vitals[1].score = 34567;
    f.session.fight_ticks = KI_SESSION_SECOND;
    game.combat.result_mode = KI_RESULT_TIMEOUT;
    assert(!neutral() && f.session.phase == KI_SESSION_BOSS_MOVIE);
    play(KI_SESSION_BOSS_MOVIE);
    play(KI_SESSION_ENDING_MOVIE);
    assert(f.session.phase == KI_SESSION_CREDITS && (f.session.record_flags & KI_RECORD_SCORE));
    assert(!(f.session.record_flags & KI_RECORD_SPEED));
    assert(!step(0, INPUT_LP, 0, 0, false, false) && f.session.phase == KI_SESSION_CREDITS);
    before = event_count;
    assert(!step(0, INPUT_LP, 0, INPUT_LP, false, false) && f.session.phase == KI_SESSION_TITLE);
    assert(!f.endings && !f.records_backdrop && f.session.submitted_record_flags & KI_RECORD_SCORE);
    assert(f.records.scores[0].score == 34567 && !memcmp(f.records.scores[0].initials, "   ", 4));
    assert(event_count == before + 2 && events[before].value == 0 && events[before + 1].value == 9);
    ki_n64_frontend_records_poll(&f);
    ki_n64_frontend_records_poll(&f);
    assert(saves == 2 && !f.records.dirty && f.records_store.state == KI_N64_RECORDS_READY);
    /* Attract interrupts its movie for recovered-CPU demos, then shows all records pages. */
    ki_n64_frontend_boot(&f, characters);
    event_count = 0;
    memset(&game, 0, sizeof game);
    assert(f.session.phase == KI_SESSION_ATTRACT_MOVIE);
    unsigned demos = 0;
    for (unsigned ticks = 0; f.session.phase != KI_SESSION_ATTRACT_RECORDS; ++ticks) {
        assert(ticks < 60000);
        if (f.session.phase == KI_SESSION_ATTRACT_MOVIE && ticks % 64 == 0) {
            draw();
        }
        const KiSessionPhase old = f.session.phase;
        neutral();
        event_count = 0;
        if (old != KI_SESSION_ATTRACT_DEMO && f.session.phase == KI_SESSION_ATTRACT_DEMO) {
            ++demos;
            assert(f.session.reset_match);
        }
    }
    assert(demos == 1); /* ki_attract_arcade_demo_tick: cycle 0 has no second demo. */
    draw();
    assert(!step(16, 0, 16, 0, false, false) && f.session.phase == KI_SESSION_ATTRACT_RECORDS);
    uint32_t speed_page = 0, score_page = 0;
    for (unsigned i = 1; i < KI_RECORD_ATTRACT_TICKS; ++i) {
        if (i == 32) {
            draw();
            speed_page = display_region_hash(0, 0, 320, 240);
        } else if (i == KI_RECORD_SCORE_PAGE_START + 32) {
            draw();
            score_page = display_region_hash(0, 0, 320, 240);
            assert(score_page != speed_page);
        } else if (i == KI_RECORD_COMBO_PAGE_START + 32) {
            draw();
            assert(display_region_hash(0, 0, 320, 240) != score_page);
        }
        assert(!neutral());
    }
    assert(f.session.phase == KI_SESSION_ATTRACT_MOVIE && f.session.attract_cycle == 1);
    for (unsigned ticks = 0; f.session.phase != KI_SESSION_ATTRACT_DEMO; ++ticks) {
        assert(ticks < 60000);
        neutral();
        event_count = 0;
    }
    assert(f.session.reset_match);
    assert(!step(16, 0, 16, 0, true, false) && f.session.phase == KI_SESSION_TITLE &&
           f.session.wake_held[0] == 16);
    /* Start stops attract audio and starts both "Welcome" and music on the wake tick. */
    assert(event_count == 3 && events[0].source == 0x8802af74 && events[0].value == 0 &&
           events[1].source == 0x8802afa0 && events[1].value == 1360 &&
           events[2].source == 0x88022e6c && events[2].value == 9);
    for (unsigned i = 0; i < event_count; ++i) {
        assert(events[i].tick == f.session.ticks);
    }
    assert(!step(16, 0, 0, 0, false, false) && f.session.phase == KI_SESSION_TITLE);
    assert(!neutral() && !f.session.wake_held[0]);
    assert(!step(16, 0, 16, 0, false, false) && f.session.phase == KI_SESSION_TITLE);
    /* The old delay must expire without restarting the track. */
    for (unsigned i = 3; i < 60; ++i) {
        assert(!neutral() && event_count == 3);
    }
    assert(!step(0, 0, 0, 0, true, false) && f.session.phase == KI_SESSION_SELECT);
    {
        unsigned start = 0;
        while (start + 1 < event_count &&
               !(events[start].value == 1417 && events[start + 1].value == 3135)) {
            ++start;
        }
        assert(start + 1 < event_count && events[start].source == 0x8802352c &&
               events[start + 1].source == 0x88022c68);
    }
    assert(!step(16, 0, 16, 0, false, false) && f.session.phase == KI_SESSION_CONFIRM);
    /* Practice uses the expanded carousel for both picks and on re-entry. */
    const unsigned practice_picks[2] = {KI_CHARACTER_COMBO, KI_CHARACTER_COMBO};
    const unsigned eyedol_picks[2] = {KI_CHARACTER_EYEDOL, KI_CHARACTER_EYEDOL};
    ki_n64_frontend_start_practice(&f, practice_picks);
    assert(!step(INPUT_LEFT, 0, INPUT_LEFT, 0, false, false));
    for (unsigned i = 0; i < 12; ++i) {
        assert(!neutral());
    }
    check_eyedol_portrait(0);
    assert(!step(INPUT_LP, 0, INPUT_LP, 0, false, false) && f.session.confirmed[0]);
    assert(!step(INPUT_LEFT, 0, INPUT_LEFT, 0, false, false));
    for (unsigned i = 0; i < 12; ++i) {
        assert(!neutral());
    }
    check_eyedol_portrait(1);
    ki_n64_frontend_start_practice(&f, eyedol_picks);
    check_eyedol_portrait(0);
    assert(!step(INPUT_LP, 0, INPUT_LP, 0, false, false) && f.session.confirmed[0]);
    check_eyedol_portrait(1);
    /* Arcade has the same eleven fighters: Left from Combo reaches Eyedol. */
    ki_n64_frontend_start(&f, practice_picks);
    assert(!step(INPUT_LEFT, 0, INPUT_LEFT, 0, false, false));
    assert(f.session.characters[0] == KI_CHARACTER_EYEDOL);
    ki_n64_frontend_title(&f, practice_picks);
    f.extras_open = f.extras_debug_unlock = true;
    f.extras_available = 1u << EXTRA_ENDING;
    f.extras_menu =
        (KiFmvMenu){.page = FMV_FIGHTER, .row = EXTRA_ENDING, .character = KI_CHARACTER_CINDER};
    const unsigned before_ending_flushes = movie_audio_flushes;
    assert(!step(0, 0, 0, 0, true, false) && f.extras_playing);
    assert(movie_audio_flushes == before_ending_flushes + 1);
    const unsigned before_ending_sound = event_count;
    for (unsigned tick = 0; tick < 240; ++tick) {
        assert(!neutral() && f.extras_playing && movie_audio_flushes == before_ending_flushes + 1);
    }
    assert(event_count > before_ending_sound);
    const unsigned before_exit = event_count;
    assert(!step(0, 0, 0, 0, false, true) && !f.extras_playing && !f.endings && !f.media);
    assert(movie_audio_flushes == before_ending_flushes + 2 && event_count == before_exit + 1 &&
           events[before_exit].value == 9);
    assert(!neutral() && movie_audio_flushes == before_ending_flushes + 2);
    assert(!step(0, 0, 0, 0, true, false) && f.extras_playing &&
           movie_audio_flushes == before_ending_flushes + 3);
    const unsigned duration = ki_fmv_duration(EXTRA_ENDING, KI_CHARACTER_CINDER);
    for (unsigned tick = 0; tick < duration; ++tick) {
        assert(!neutral() && f.extras_playing && movie_audio_flushes == before_ending_flushes + 3);
    }
    assert(!neutral() && !f.extras_playing && movie_audio_flushes == before_ending_flushes + 4);
    assert(events[event_count - 1].value == 9);

    /* The expanded cartridge enables the gallery entry and the result transition. */
    movie_catalog_bytes = (KI_N64_CART_EYEDOL_VICTORY + 1) * KI_N64_CART_MOVIE_ENTRY_BYTES;
    ki_n64_frontend_title(&f, eyedol_picks);
    assert(f.session.eyedol_victory_available);
    f.title_row = KI_N64_TITLE_EXTRAS;
    assert(!ki_n64_frontend_step(&f, &game, no_input, no_input, true, false, sound_output));
    assert(f.extras_open && f.extras_menu.eyedol_victory);
    f.extras_menu.page = FMV_FIGHTER;
    f.extras_menu.character = KI_CHARACTER_EYEDOL;
    f.extras_menu.row = EXTRA_VICTORY;
    f.records.arcade_clears |= 1u << KI_CHARACTER_EYEDOL;
    assert(!step(0, 0, 0, 0, true, false) && f.extras_playing);
    const unsigned eyedol_audio = event_count;
    for (unsigned tick = 0; tick <= 28 * KI_MOVIE_VICTORY_FRAME_TICKS; ++tick) {
        assert(!neutral() && f.extras_playing);
    }
    assert(event_count == eyedol_audio + 2);
    assert(events[eyedol_audio].value == 3214 && events[eyedol_audio + 1].value == 1314);
    assert(!step(0, 0, 0, 0, false, true) && !f.extras_playing);

    ki_n64_frontend_start(&f, eyedol_picks);
    reset_result(KI_SESSION_VERSUS, 0, 0, 1);
    game.combat.vitals[0].score = 54321;
    assert(!neutral() && f.session.phase == KI_SESSION_VICTORY_MOVIE && f.media);
    play(KI_SESSION_VICTORY_MOVIE);
    assert(f.session.phase == KI_SESSION_INITIALS && f.records_backdrop == image.pixels);
    draw();

    ki_n64_frontend_stop(&f);
    assert(!f.active && !f.ui && !f.media && !f.frames && !f.endings && opens == closes);
    for (unsigned i = 0; i < 4; ++i) {
        assert(!files[i]);
    }
    free(f.bank);
    guards();
    printf("FRONTEND_GAME passed=1 steps=%u movie_calls=%u asset_opens=%u metadata_opens=%u "
           "records_captures=%u saves=%u shared_session=1 cadence_one_call=1 "
           "conditioned_outcomes=1 hotkey_palette_lifetimes=2 palette_bytes=17152 pixel_hash=%u\n",
           steps, movie_calls, asset_opens, metadata_opens, scene_calls, saves, pixel_hash);
}
