#pragma once
#include <libdragon.h>
#include "runtime/session.h"
#include "runtime/selection.h"
#include "runtime/movie.h"
#include "runtime/attract.h"
#include "runtime/ending.h"
#include "runtime/fmv_viewer.h"
#include "platform/n64/src/frontend/media/movie_frames.h"
#include "platform/n64/src/frontend/media/media_frames.h"
#include "platform/n64/src/frontend/title_break.h"
#include "platform/n64/src/io/records_store.h"

/* N64 owns file/device lifetimes; session, presentation and codec remain shared.
 * Stage and UI residency are mutually exclusive, managed by main at phase edges. */
typedef struct {
    bool records_art_loaded, selection_backdrop_cached;
    KiSession session;
    KiSelection selection;
    void *art, *ui, *bank;
    KiSelection selection_template;
    KiSelectionBackdrop selection_lightning;
    uint16_t *selection_flash_frames[4];
    unsigned selection_flash_ready;
    unsigned selection_file, selection_file_bytes, selection_payload;
    unsigned selection_asset, selection_received;
    int selection_sizes[2];
    bool selection_paged_unavailable;
    bool stage_preload_attempted, selection_flash_borrowed;
    unsigned preload_arena;
    struct KiStagePreload *stage_preload;
    unsigned bank_bytes;
    /* Arena half-plane is idle throughout UI residency; records use image. */
    void *media_scratch;
    unsigned media_scratch_bytes;
    KiN64MovieFrames *frames;
    KiN64MediaFrames *media;
    KiEndingsView *endings;
    void *ending_metadata;
    KiEndingsView ending_view;
    unsigned credits_base_tick;
    /* Borrow the retained interpolation plane after the arena closes. */
    void *ending_metadata_scratch;
    unsigned ending_event_tick, ending_event_local;
    KiSessionPhase ending_event_phase;
    bool ending_event_valid, ending_exit_pending;
    uint8_t source_palettes[67 * 256];
    uint16_t colors[2][128], gradients[2][32];
    unsigned palette_ids[2], media_kind, media_characters[2];
    KiRecords records;
    KiN64RecordsStore records_store;
    uint16_t *records_backdrop, *records_scratch;
    /* Main leases a disjoint display for outgoing nonmovie capture only. */
    uint16_t *records_capture;
    bool records_backdrop_owned;
    bool records_initialized;
    bool active, practice_selecting;
    bool extras_open, extras_playing, extras_eyedol_ending;
    bool extras_menu_music_stopped;
    bool title_scores_open, extras_debug_unlock;
    bool title_storm_loaded;
    unsigned title_storm_start;
    const uint16_t *title_presented;
    unsigned title_break_ticks, title_break_pose;
    KiN64TitleBreak title_break;
    uint8_t title_row, title_scores_page;
    const char *title_version;
    int title_scroll_from;
    unsigned title_scroll_start;
    uint8_t extras_available;
    KiFmvMenu extras_menu;
    KiFmvTransport extras_transport;
    unsigned extras_revision;
    bool ui_audio_allowed;
    bool versus_cue_pending;
    unsigned versus_frames, versus_last_frame, versus_max_interval_us;
    uint64_t versus_started, versus_presented, versus_requested;
} KiN64Frontend;

static inline bool ki_n64_sound_test_playing(const KiN64Frontend *f) {
    return f->extras_open && f->extras_menu.page == FMV_SOUND_TEST && f->extras_menu.sound_playing;
}

bool ki_n64_frontend_draw_storm(KiN64Frontend *, surface_t *);
void ki_n64_frontend_start(KiN64Frontend *, const unsigned characters[2]);
void ki_n64_frontend_start_practice(KiN64Frontend *, const unsigned characters[2]);
void ki_n64_frontend_boot(KiN64Frontend *, const unsigned characters[2]);

enum {
    KI_N64_TITLE_ARCADE,
    KI_N64_TITLE_PRACTICE,
    KI_N64_TITLE_OPTIONS,
    KI_N64_TITLE_EXTRAS,
    KI_N64_TITLE_HIGH_SCORES
};

void ki_n64_frontend_title(KiN64Frontend *, const unsigned characters[2]);
/* A on Arcade uses the same local-player entry as Start. */
bool ki_n64_frontend_title_arcade_press(const KiN64Frontend *, unsigned pressed);
bool ki_n64_frontend_title_submenu(const KiN64Frontend *);
void ki_n64_frontend_debug_eyedol(KiN64Frontend *, unsigned human, unsigned palette);
void ki_n64_frontend_records_poll(KiN64Frontend *);
void ki_n64_frontend_stop(KiN64Frontend *);
bool ki_n64_frontend_ui(const KiN64Frontend *);
/* Call after each session step: owns residency and ending events after metadata
 * loading, including frame-zero cues. Repeated sync at one tick is harmless. */
void ki_n64_frontend_sync(KiN64Frontend *);
void ki_n64_frontend_capture_palettes(KiN64Frontend *);
void ki_n64_frontend_apply_palettes(KiN64Frontend *, KiGame *);
void ki_n64_frontend_clear_palettes(void);
bool ki_n64_frontend_step(KiN64Frontend *, KiGame *, const unsigned held[2],
                          const unsigned pressed[2], bool confirm, bool back, unsigned output[2]);
void ki_n64_frontend_draw(KiN64Frontend *, surface_t *, bool hash);
bool ki_n64_frontend_preload_after_victory(KiN64Frontend *);
const KiEndingSceneInfo *ki_n64_frontend_ending_scene(const KiN64Frontend *, unsigned *local);
bool ki_n64_frontend_credits_tick(const KiN64Frontend *, unsigned *tick);
/* Continue into black after the camera passes through the Nintendo logo.
 * Use the source hold for loading Ultra 64 without moving its audio cue. */
static inline bool ki_n64_nintendo_hold(unsigned scene, unsigned tick) {
    const KiAttractScene *clip = &ki_attract_scenes[scene];
    return clip->id == 76 && tick >= ki_attract_scene_frame_tick(scene, clip->frames);
}

bool ki_n64_frontend_extras_attract(const KiN64Frontend *, unsigned *cycle, unsigned *tick);
bool ki_n64_frontend_extras_portrait(const KiN64Frontend *, unsigned *character, unsigned *tick);
bool ki_n64_frontend_extras_victory(const KiN64Frontend *, unsigned *character, unsigned *frame);
