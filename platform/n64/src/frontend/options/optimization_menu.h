#ifndef KI_N64_OPTIMIZATION_MENU_H
#define KI_N64_OPTIMIZATION_MENU_H
#include <libdragon.h>
#include <stdio.h>
#include "core/stages.h"
#include "platform/n64/src/arenas/canyon/canyon_layers.h"
#include "platform/n64/src/arenas/canyon/canyon_direct.h"
#include "platform/n64/src/arenas/canyon/canyon_quality.h"
#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_layers.h"
#include "platform/n64/src/arenas/castle_rooftop/castle_rooftop_layers.h"
#include "platform/n64/src/arenas/desert_rooftop/desert_rooftop_layers.h"
#include "platform/n64/src/arenas/projected/projected_rdp.h"

/* Keep action numbers stable in USB captures. */
typedef enum {
    KI_OPT_FPS = 3,
    KI_OPT_SOUND = 4,
    KI_OPT_EMBERS = 19,
    KI_OPT_COMBO = 20,
    KI_OPT_BLOOD = 23,
    KI_OPT_SHADOWS = 24,
    KI_OPT_CANYON_FIRST_LAYER = 31,
    KI_OPT_COLISEUM_FIRST_LAYER = 43,
    KI_OPT_SKY_PLATFORM_FIRST_LAYER = 52,
    KI_OPT_DESERT_ROOFTOP_FIRST_LAYER = 58,
    KI_OPT_CASTLE_ROOFTOP_FIRST_LAYER = 66,
    KI_OPT_CHICAGO_ROOFTOP_FIRST_LAYER = 76,
    KI_OPT_EYEDOL = 86,
    KI_OPT_UNLOCK_FIGHTER_FMVS = 88,
    KI_OPT_GLACIUS_FROST = 90,
    KI_OPT_SABREWULF_BATS = 91,
    KI_OPT_CLOCK_5S = 92,
} KiN64OptimizationAction;

typedef struct {
    KiN64OptimizationAction action;
    const char *label;
} KiN64OptimizationRow;

enum { KI_OPT_GENERAL_PUBLIC_ROWS = 5 };

static const KiN64OptimizationRow general_rows[] = {
    {KI_OPT_SOUND, "SOUND"},
    {KI_OPT_BLOOD, "BLOOD"},
    {KI_OPT_COMBO, "COMBO TEXT"},
    {KI_OPT_FPS, "SHOW FPS"},
    {KI_OPT_CLOCK_5S, "SET CLOCK TO 5S"},
    [KI_OPT_GENERAL_PUBLIC_ROWS] = {KI_OPT_EYEDOL, "JUMP TO EYEDOL"},
    {KI_OPT_UNLOCK_FIGHTER_FMVS, "UNLOCK ALL MOVIES"},
};
static const KiN64OptimizationRow fighter_rows[] = {
    {KI_OPT_GLACIUS_FROST, "GLACIUS BODY FROST"},
    {KI_OPT_SABREWULF_BATS, "SABREWULF ORBITING BATS"},
    {KI_OPT_EMBERS, "CINDER EMBERS"},
    {KI_OPT_SHADOWS, "FIGHTER SHADOWS"},
};

enum { KI_OPT_STAGE_PAGE = 2, KI_OPT_MAX_LAYER_ROWS = 8 };

typedef struct {
    unsigned arena;
    const char *heading;
    const char *log_tag;
    unsigned *mask;
    KiN64OptimizationAction first_action;
    unsigned layer_count;
    const char *labels[KI_OPT_MAX_LAYER_ROWS];
} KiN64StageEffectPage;

/* Keep the page order stable for the EEPROM stage masks. */
static const KiN64StageEffectPage stage_pages[] = {
    {KI1_STAGE_CANYON,
     "CANYON",
     "CANYON_LAYER",
     &ki_n64_canyon_layers,
     KI_OPT_CANYON_FIRST_LAYER,
     KI_CANYON_LAYER_COUNT,
     {[KI_CANYON_SKY] = "SKY",
      [KI_CANYON_PANORAMA] = "CANYON PANORAMA",
      [KI_CANYON_HORIZON] = "HORIZON BLEND",
      [KI_CANYON_SCENERY] = "MOVING SCENERY",
      [KI_CANYON_BIRDS] = "FLYING BIRDS",
      [KI_CANYON_DECK] = "WOODEN DECK",
      [KI_CANYON_ANCHORS] = "ROCKS / REAR ROPES",
      [KI_CANYON_FRONT_ROPES] = "FRONT ROPES"}},
    {KI1_STAGE_COLISEUM,
     "LAVA BRIDGE",
     "REACTOR_LAYER",
     &ki_n64_coliseum_layers,
     KI_OPT_COLISEUM_FIRST_LAYER,
     KI_CANYON_LAYER_COUNT,
     {[KI_CANYON_SKY] = "SKY",
      [KI_CANYON_PANORAMA] = "PANORAMA",
      [KI_CANYON_HORIZON] = "HORIZON BLEND",
      [KI_CANYON_SCENERY] = "MOVING SCENERY",
      [KI_COLISEUM_PLASMA] = "PLASMA",
      [KI_CANYON_DECK] = "BRIDGE DECK",
      [KI_CANYON_ANCHORS] = "REAR RAIL / SUPPORTS",
      [KI_CANYON_FRONT_ROPES] = "FRONT RAIL"}},
    {KI1_STAGE_SKY_PLATFORM,
     "SKY PLATFORM",
     "SKY_LAYER",
     &ki_sky_platform_layers,
     KI_OPT_SKY_PLATFORM_FIRST_LAYER,
     KI_SKY_PLATFORM_LAYER_COUNT,
     {[KI_SKY_PLATFORM_IMAGE] = "SKY IMAGE",
      [KI_SKY_PLATFORM_GEOMETRY] = "ARENA GEOMETRY",
      [KI_SKY_PLATFORM_SMOOTHING] = "EDGE SMOOTHING",
      [KI_SKY_PLATFORM_FALL_BACKGROUND] = "FALL BACKDROP",
      [KI_SKY_PLATFORM_FALL_OVERLAY] = "FALL OVERLAY"}},
    {KI1_STAGE_DESERT_ROOFTOP,
     "DESERT ROOFTOP",
     "SUNSET_LAYER",
     &ki_desert_rooftop_layers,
     KI_OPT_DESERT_ROOFTOP_FIRST_LAYER,
     KI_DESERT_ROOFTOP_LAYER_COUNT,
     {[KI_DESERT_ROOFTOP_BACKDROP] = "PANORAMA",
      [KI_DESERT_ROOFTOP_SCREEN_EFFECTS] = "SCREEN EFFECTS",
      [KI_DESERT_ROOFTOP_GEOMETRY] = "ARENA GEOMETRY",
      [KI_DESERT_ROOFTOP_FLYING_OBJECTS] = "FLYING OBJECTS",
      [KI_DESERT_ROOFTOP_FALL_BACKGROUND] = "FALL BACKDROP",
      [KI_DESERT_ROOFTOP_FALL_OVERLAY] = "FALL OVERLAY"}},
    {KI1_STAGE_CASTLE_ROOFTOP,
     "CASTLE ROOFTOP",
     "STORM_LAYER",
     &ki_castle_rooftop_layers,
     KI_OPT_CASTLE_ROOFTOP_FIRST_LAYER,
     KI_CASTLE_ROOFTOP_LAYER_COUNT,
     {[KI_CASTLE_ROOFTOP_BACKDROP] = "SKY AND TREES",
      [KI_CASTLE_ROOFTOP_SCREEN_EFFECTS] = "LIGHTNING BOLTS",
      [KI_CASTLE_ROOFTOP_GEOMETRY] = "ROOFTOP AND TOWERS",
      [KI_CASTLE_ROOFTOP_STAGE_SPRITES] = "TOWER SPIRES",
      [KI_CASTLE_ROOFTOP_WORLD_OBJECTS] = "BATS AND SHADOWS",
      [KI_CASTLE_ROOFTOP_LIGHTNING] = "LIGHTNING FLASH",
      [KI_CASTLE_ROOFTOP_FALL_BACKGROUND] = "FALL BACKGROUND",
      [KI_CASTLE_ROOFTOP_FALL_OVERLAY] = "FALL FOREGROUND"}},
    {KI1_STAGE_CHICAGO_ROOFTOP,
     "CHICAGO ROOFTOP",
     "MOONLIT_LAYER",
     &ki_chicago_rooftop_layers,
     KI_OPT_CHICAGO_ROOFTOP_FIRST_LAYER,
     KI_CHICAGO_ROOFTOP_LAYER_COUNT,
     {[KI_CHICAGO_ROOFTOP_BACKDROP] = "PANORAMA",
      [KI_CHICAGO_ROOFTOP_MONITOR] = "FULL MONITOR FEEDBACK",
      [KI_CHICAGO_ROOFTOP_SCREEN_EFFECTS] = "FLYING LIGHTS",
      [KI_CHICAGO_ROOFTOP_SKY_GLOWS] = "SKY GLOWS",
      [KI_CHICAGO_ROOFTOP_GEOMETRY] = "ROOFTOP AND WALLS",
      [KI_CHICAGO_ROOFTOP_FALL_BACKGROUND] = "FALL BACKDROP",
      [KI_CHICAGO_ROOFTOP_FALL_OVERLAY] = "FALL OVERLAY"}},
};

static const KiN64StageEffectPage *ki_opt_stage_page(void) {
    for (unsigned i = 0; i < sizeof stage_pages / sizeof *stage_pages; ++i) {
        if (stage_pages[i].arena == arena) {
            return &stage_pages[i];
        }
    }
    return NULL;
}

static unsigned ki_opt_pages(void) {
    return KI_OPT_STAGE_PAGE + (ki_opt_stage_page() != NULL);
}

static const KiN64OptimizationRow *ki_opt_effect_rows(unsigned page) {
    return page == 0 ? general_rows : fighter_rows;
}

static unsigned ki_opt_row_count(unsigned page, bool shortcuts_revealed) {
    if (page == KI_OPT_STAGE_PAGE) {
        return ki_opt_stage_page()->layer_count;
    }
    if (page == 0) {
        return shortcuts_revealed ? sizeof general_rows / sizeof *general_rows
                                  : KI_OPT_GENERAL_PUBLIC_ROWS;
    }
    return sizeof fighter_rows / sizeof *fighter_rows;
}

static KiN64OptimizationAction ki_n64_optimization_action(unsigned page, unsigned row) {
    if (page == KI_OPT_STAGE_PAGE) {
        return ki_opt_stage_page()->first_action + row;
    }
    return ki_opt_effect_rows(page)[row].action;
}

static inline void
ki_n64_optimization_menu_draw(surface_t *fb, unsigned page, unsigned row, bool shortcuts_revealed,
                              void (*value)(KiN64OptimizationAction, char *, unsigned),
                              const char *notice) {
    char text[40], v[32];
    unsigned rows = ki_opt_row_count(page, shortcuts_revealed);
    data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
    graphics_set_color(graphics_make_color(255, 255, 255, 255), graphics_make_color(0, 0, 0, 255));
    graphics_draw_box(fb, 16, 34, 288, 198, graphics_make_color(0, 0, 0, 255));
    snprintf(text, sizeof text, "DEBUG SETTINGS %u/%u", page + 1, ki_opt_pages());
    graphics_draw_text(fb, 80, 42, text);
    const KiN64StageEffectPage *stage = page == KI_OPT_STAGE_PAGE ? ki_opt_stage_page() : NULL;
    const KiN64OptimizationRow *effects = ki_opt_effect_rows(page);
    graphics_draw_text(fb, 48, 58,
                       stage ? stage->heading : (page == 0 ? "GENERAL" : "FIGHTER EFFECTS"));
    const unsigned row_spacing = rows > 6 ? 14 : 17;
    for (unsigned i = 0; i < rows; ++i) {
        unsigned y = 78 + i * row_spacing;
        graphics_draw_text(fb, 24, y, i == row ? ">" : " ");
        graphics_draw_text(fb, 40, y, stage ? stage->labels[i] : effects[i].label);
        v[0] = 0;
        value(ki_n64_optimization_action(page, i), v, sizeof v);
        graphics_draw_text(fb, 232, y, v);
    }
    if (notice && *notice) {
        graphics_draw_text(fb, 24, 190, notice);
    }
    graphics_draw_text(fb, 24, 207, "UP/DOWN SELECT   LEFT/RIGHT PAGE");
    graphics_draw_text(fb, 24, 221, "A SELECT         START RESUME");
}
#endif
