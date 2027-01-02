#pragma once
#include <stdint.h>
#include "core/game/game.h"
#include "core/audio/sound.h"
#include "core/stages.h"
#include "runtime/layered_stage.h"
void ki_stage_sound_sink(KiSoundSink, void *);
void ki_stage_init(void);
int ki_stage_is_ki2(void);
int ki_stage_is_ki2_projected(void);
int ki_stage_is_ki2_bridge(void);
/* Bridge visual projection uses a read-only native game/camera context. */
void ki_stage_bridge_project_point(void *, int32_t, int32_t, int32_t, int32_t[3]);
/* KI2 projected stages retain KI1 combat with their original planar movement limits. */
void ki_stage_project_point(void *, int32_t, int32_t, int32_t, int32_t[3]);
/* Flat KI2 actors share the scenery camera and a rigid host-world translation. */
void ki_stage_flat_project_point(void *, int32_t, int32_t, int32_t, int32_t[3]);
void ki_stage_tick(const KiGame *);
/* Bind derived optional movement limits after the completed scene tick. */
void ki_stage_bind_physics(KiGame *);
/* KI1 files retain canonical Game72 bytes; KI2 adds an explicit host scene
 * envelope containing visual identity, animation state and retained pixels. */
size_t ki_stage_save(const KiGame *, void *, size_t);
int ki_stage_load(KiGame *, const void *, size_t);
/* Flat arenas retain original identity/camera limits; Canyon/Coliseum and projected scenes
 * also own their geometry. Unrepresented flat physics remain separately provisional. */
/* Call once the asset root is set: drops the KI2 stages if their pack is absent. */
void ki_stage_find_packs(void);
unsigned ki_stage_count(void);
/* The older name that logs and diagnostics print. */
const char *ki_stage_name_at(unsigned stage);
/* The menu label from core/stages.h or the KI2 list, such as "Jago: Tiger Shrine". */
const char *ki_stage_label_at(unsigned stage);
int ki_stage_index(const char *key);
int ki_stage_index_original(unsigned original);
unsigned ki_stage_original(void);
/* Borrow only while this KI1 layered stage remains selected. */
const KiLayeredAsset *ki_stage_layered_asset(unsigned original);
/* Borrow the current flat-stage displacement maps until the next selection. */
const uint8_t *ki_stage_motion_maps(unsigned original, unsigned *count);

/* Original01314..0136c clears columns313..319 after fight/HUD drawing.
 * Canyon5 and Storm6 bypass it. This is separate from background sampling;
 * menus/movies do not use the ordinary fight-frame caller. */
static inline void ki_stage_finish_frame(uint16_t *pixels, unsigned original_stage) {
    if (original_stage == KI1_STAGE_CANYON || original_stage == KI1_STAGE_CASTLE_ROOFTOP) {
        return;
    }
    for (unsigned y = 0; y < 240; ++y) {
        for (unsigned x = 313; x < 320; ++x) {
            pixels[y * 320 + x] = 1; /* Opaque black in the native RGBA5551 surface. */
        }
    }
}

unsigned ki_stage_selected(void);
void ki_stage_select(unsigned stage);
int ki_stage_is_coliseum(void);
int ki_stage_is_canyon(void);
int ki_stage_is_layered(void);
int ki_stage_is_projected(void);
void ki_stage_reset(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask,
                    const uint8_t *effect_bank);
void ki_stage_reset_scene(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask,
                          const uint8_t *effect_bank, bool snap_camera);
int ki_stage_restore(const KiGame *);
const char *ki_stage_name(void);
const char *ki_stage_key(void);
const uint8_t *ki_stage_music(void);
unsigned ki_stage_scroll(int camera_x_q8);
void ki_stage_render(uint16_t *pixels, unsigned scroll, int vertical_offset);
/* Presentation-only flat-stage experiment: 54 native pixels on each side.
 * Neighboring pre-rendered views are motion-registered; unavailable edge art
 * is reflected. This is an approximation, not a wider original camera. */
int ki_stage_supports_wide(void);
#define KI_WIDE_WIDTH 428
#define KI_WIDE_MARGIN 54
int ki_stage_wide_background(uint16_t *pixels, unsigned scroll, int vertical_offset);
int ki_stage_wide_center(uint16_t *pixels, unsigned scroll, int vertical_offset);
void ki_stage_back(uint16_t *, const KiGame *);
void ki_stage_front(uint16_t *, const KiGame *);
void ki_stage_check(void);

/* The BGR flag retains all source packed bits for a mixed graph.
 * Stage-specific flags select additional passes, such as the Chicago Rooftop victim. */
typedef int (*KiStageActorsDraw)(uint16_t *, const KiGame *, unsigned flags, void *);
int ki_stage_compose(uint16_t *, const KiGame *, KiStageActorsDraw, void *);

/* Imported wet-ground stages need a separate ground pass before prop bodies.
 * Actor flags retain BGR in bit0; bit1 omits the already drawn fighter ground. */
enum {
    KI_STAGE_ACTORS_BGR = 1,
    KI_STAGE_ACTORS_NO_GROUND = 2,
    KI_STAGE_ACTORS_NO_TINT = 4,
    KI_STAGE_ACTORS_TINT_ONLY = 8
};

int ki_stage_compose_ground(uint16_t *, const KiGame *, KiStageActorsDraw actors,
                            KiStageActorsDraw ground, void *);

typedef struct {
    const KiGame *game;
    unsigned bgr;
} KiStageFighterGroundContext;

int ki_stage_fighter_ground(void *, uint16_t *, const struct KiFighter *, const uint8_t *, size_t,
                            const uint16_t *);

int ki_stage_compose_wide(uint16_t *, const KiGame *, KiStageActorsDraw, void *);
