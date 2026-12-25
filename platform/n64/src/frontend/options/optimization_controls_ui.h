#ifndef KI_N64_OPTIMIZATION_CONTROLS_UI_H
#define KI_N64_OPTIMIZATION_CONTROLS_UI_H
#include "optimization_menu.h"
#include "platform/n64/src/arenas/flat/background_controls.h"
#include "platform/n64/src/render/controls/cpu_render_controls.h"
#include "platform/n64/src/audio/audio_memory_policy.h"
#include "platform/n64/src/arenas/playable_stages.h"
#include "platform/n64/src/render/effects/blood_visual_policy.h"
#include "platform/n64/src/render/fighters/fighter_shadow_policy.h"
#include "core/stages.h"
static unsigned options_page, opt_stage_id = 3, opt_audio_quality;
static bool opt_shortcuts_revealed;
static bool opt_stage_pending;
static unsigned opt_pages = 64, opt_slots = 2, opt_catalogue = 80;
static bool opt_audit_pending, opt_raw_pending;
static unsigned opt_raw_target = 1;
static char opt_notice[37];
static bool opt_settings_dirty;
static bool opt_sound_enabled = true;

enum {
    OPT_SOUND_ON = 1u << 0,
    OPT_COMBO_TEXT = 1u << 1,
    OPT_SHOW_FPS = 1u << 2,
    OPT_BLOOD_SHIFT = 3,
    OPT_BATS_ON = 1u << 2,
    OPT_EMBERS_HALF = 1u << 3,
    OPT_SHADOWS_ON = 1u << 4,
    OPT_CANYON_SHADOWS_ON = 1u << 5,
};

_Static_assert(sizeof stage_pages / sizeof *stage_pages ==
                   sizeof((KiN64FightSettings *)0)->stage_layers,
               "Debug Settings save format needs one mask per arena page");

static void opt_settings_load(void) {
    KiN64FightSettings saved;
    if (!ki_n64_fight_settings_read(&saved)) {
        return;
    }
    const unsigned blood = saved.general >> OPT_BLOOD_SHIFT;
    const unsigned frost = saved.fighters & 3u;
    if (blood > 2 || frost > KI_N64_FROST_ORIGINAL) {
        return;
    }
    opt_sound_enabled = audio_enabled = (saved.general & OPT_SOUND_ON) != 0;
    show_combo_announcements = (saved.general & OPT_COMBO_TEXT) != 0;
    ki_n64_hud_set_combo_announcements(show_combo_announcements);
    show_fps = (saved.general & OPT_SHOW_FPS) != 0;
    ki_n64_blood_mode(blood);
    ki_n64_glacius_frost = frost;
    ki_n64_sabrewulf_bats = (saved.fighters & OPT_BATS_ON) != 0;
    cinder_ambient_half = (saved.fighters & OPT_EMBERS_HALF) != 0;
    ki_n64_ember_density_mode(cinder_ambient_half);
    ki_n64_fighter_shadows_set((saved.fighters & OPT_SHADOWS_ON) != 0);
    ki_n64_canyon_ground_shadows = (saved.fighters & OPT_CANYON_SHADOWS_ON) != 0;
    for (unsigned i = 0; i < sizeof stage_pages / sizeof *stage_pages; ++i) {
        *stage_pages[i].mask = saved.stage_layers[i] & ((1u << stage_pages[i].layer_count) - 1);
    }
}

static void opt_settings_poll(void) {
    if (!opt_settings_dirty) {
        return;
    }
    KiN64FightSettings saved = {
        .general = (opt_sound_enabled ? OPT_SOUND_ON : 0) |
                   (show_combo_announcements ? OPT_COMBO_TEXT : 0) | (show_fps ? OPT_SHOW_FPS : 0) |
                   (ki_n64_blood_mode_get() << OPT_BLOOD_SHIFT),
        .fighters = ki_n64_glacius_frost | (ki_n64_sabrewulf_bats ? OPT_BATS_ON : 0) |
                    (cinder_ambient_half ? OPT_EMBERS_HALF : 0) |
                    (ki_n64_fighter_shadows_get() ? OPT_SHADOWS_ON : 0) |
                    (ki_n64_canyon_ground_shadows ? OPT_CANYON_SHADOWS_ON : 0),
    };
    for (unsigned i = 0; i < sizeof stage_pages / sizeof *stage_pages; ++i) {
        saved.stage_layers[i] = *stage_pages[i].mask;
    }
    opt_settings_dirty = !ki_n64_fight_settings_write(&saved);
}

static void opt_memory_sync(void) {
    opt_audio_quality = ki_n64_audio_quality_get();
    opt_pages = ki_n64_audio_cache_pages_get();
    opt_slots = ki_n64_fighter_group_slots_get();
    opt_catalogue = ki_n64_audio_catalogue_get();
    if (!opt_raw_pending) {
        opt_raw_target = ki_n64_bg_controls_get(KI_BG_RAW);
    }
}

static bool opt_memory_pending(void) {
    return opt_pages != ki_n64_audio_cache_pages_get() ||
           opt_slots != ki_n64_fighter_group_slots_get() ||
           opt_catalogue != ki_n64_audio_catalogue_get();
}

static void opt_note(const char *s) {
    snprintf(opt_notice, sizeof opt_notice, "%s", s);
}

static unsigned opt_fighter_shadows_get(void) {
    return arena == KI1_STAGE_CANYON ? ki_n64_canyon_ground_shadows : ki_n64_fighter_shadows_get();
}

static void opt_fighter_shadows_set(bool enabled) {
    if (arena == KI1_STAGE_CANYON) {
        ki_n64_canyon_ground_shadows = enabled;
    } else {
        ki_n64_fighter_shadows_set(enabled);
    }
}

static const KiN64StageEffectPage *opt_layer_page(KiN64OptimizationAction action) {
    const KiN64StageEffectPage *stage = ki_opt_stage_page();
    if (stage && action - stage->first_action < stage->layer_count) {
        return stage;
    }
    return NULL;
}

static const char *opt_general_value(KiN64OptimizationAction a) {
    switch (a) {
    case KI_OPT_FPS:
        return show_fps ? "ON" : "OFF";
    case KI_OPT_SHADOWS:
        return opt_fighter_shadows_get() ? "ON" : "OFF";
    case KI_OPT_SOUND:
        return audio_enabled ? "ON" : "OFF";
    case KI_OPT_BLOOD: {
        static const char *names[] = {"FULL", "HALF", "OFF"};
        return names[ki_n64_blood_mode_get()];
    }
    case KI_OPT_SABREWULF_BATS:
        return ki_n64_sabrewulf_bats ? "ON" : "OFF";
    case KI_OPT_GLACIUS_FROST:
        return ki_n64_glacius_frost == KI_N64_FROST_FILTERED   ? "FILTERED"
               : ki_n64_glacius_frost == KI_N64_FROST_ORIGINAL ? "ORIGINAL"
                                                               : "OFF";
    case KI_OPT_EMBERS:
        return cinder_ambient_half ? "HALF" : "FULL";
    case KI_OPT_COMBO:
        return show_combo_announcements ? "ON" : "OFF";
    case KI_OPT_CLOCK_5S:
    case KI_OPT_EYEDOL:
        return "GO";
    case KI_OPT_UNLOCK_FIGHTER_FMVS:
        return frontend.extras_debug_unlock ? "ON" : "OFF";
    default:
        return "";
    }
}

static void opt_value(KiN64OptimizationAction a, char *out, unsigned n) {
    const KiN64StageEffectPage *stage = opt_layer_page(a);
    const char *value = stage ? ((*stage->mask & (1u << (a - stage->first_action))) ? "ON" : "OFF")
                              : opt_general_value(a);
    snprintf(out, n, "%s", value);
}

static uint64_t canyon_renderer_notice_until;
static const char *canyon_renderer_notice;

static void opt_toggle_rock_quality(void) {
    ki_n64_canyon_rock_half = !ki_n64_canyon_rock_half;
    ki_n64_canyon_anchors_rdp = true;
    canyon_renderer_notice = ki_n64_canyon_rock_half ? "ROCK RDP HALF" : "ROCK RDP FULL";
    canyon_renderer_notice_until = get_ticks() + TICKS_PER_SECOND;
}

static void opt_toggle_canyon_renderer(bool deck, const char *source) {
    bool *rdp = deck ? &ki_n64_canyon_deck_rdp : &ki_n64_canyon_anchors_rdp;
    *rdp = !*rdp;
    canyon_renderer_notice =
        deck ? (*rdp ? "DECK RDP" : "DECK CPU") : (*rdp ? "ROCK RDP" : "ROCK CPU");
    canyon_renderer_notice_until = get_ticks() + TICKS_PER_SECOND;
    debugf("CANYON_%s_RENDERER rdp=%u tick=%u source=%s\n", deck ? "DECK" : "ROCK", *rdp,
           (unsigned)simulation->tick, source);
}

static bool opt_layer_action(KiN64OptimizationAction action) {
    const KiN64StageEffectPage *stage = opt_layer_page(action);
    if (!stage) {
        return false;
    }
    const unsigned layer = action - stage->first_action;
    *stage->mask ^= 1u << layer;
    opt_settings_dirty = true;
    debugf("%s layer=%u on=%u mask=%u tick=%u\n", stage->log_tag, layer,
           (*stage->mask >> layer) & 1u, *stage->mask, (unsigned)simulation->tick);
    return true;
}

static void opt_action(KiN64OptimizationAction a) {
    opt_note("");
    if (opt_layer_action(a)) {
        return;
    }
    switch (a) {
    case KI_OPT_FPS:
        show_fps = !show_fps;
        fps.window = get_ticks();
        fps.frames = fps.tenths = 0;
        break;
    case KI_OPT_SHADOWS:
        opt_fighter_shadows_set(!opt_fighter_shadows_get());
        debugf("FIGHTER_SHADOWS enabled=%u tick=%u source=menu\n", opt_fighter_shadows_get(),
               (unsigned)simulation->tick);
        break;
    case KI_OPT_BLOOD: {
        unsigned mode = (ki_n64_blood_mode_get() + 1) % 3;
        ki_n64_blood_mode(mode);
        debugf("BLOOD_MODE mode=%u tick=%u source=menu\n", mode, (unsigned)simulation->tick);
        break;
    }
    case KI_OPT_SABREWULF_BATS:
        ki_n64_sabrewulf_bats = !ki_n64_sabrewulf_bats;
        break;
    case KI_OPT_GLACIUS_FROST:
        ki_n64_glacius_frost = (ki_n64_glacius_frost + 1) % (KI_N64_FROST_ORIGINAL + 1);
        break;
    case KI_OPT_EMBERS:
        cinder_ambient_half = !cinder_ambient_half;
        ki_n64_ember_density_mode(cinder_ambient_half);
        break;
    case KI_OPT_COMBO:
        show_combo_announcements = !show_combo_announcements;
        ki_n64_hud_set_combo_announcements(show_combo_announcements);
        break;
    case KI_OPT_UNLOCK_FIGHTER_FMVS:
        frontend.extras_debug_unlock = !frontend.extras_debug_unlock;
        debugf("FMV_DEBUG_UNLOCK enabled=%u\n", frontend.extras_debug_unlock);
        return;
    default:
        return;
    }
    opt_settings_dirty = true;
    ki_n64_cpu_render_commit();
    debugf("OPT_CHANGE action=%u page=%u row=%u tick=%u pending_memory=%u\n", a, options_page,
           options_row, (unsigned)simulation->tick, opt_memory_pending());
}

#endif
