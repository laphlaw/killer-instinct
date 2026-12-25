#ifndef KI_N64_OPTIMIZATION_TELEMETRY_H
#define KI_N64_OPTIMIZATION_TELEMETRY_H

/* Read-only menu snapshot. Included after optimization_controls_ui.h.
 * Called only while the menu is open: no collection, comparison or printing
 * during gameplay. Emit immediately on opening, then on changes/every five
 * seconds while open so a newly attached USB listener can read the settings.
 * Presets are action buttons, not mutually exclusive persistent settings.
 */
static void opt_settings_report(const KiN64ArenaRenderer *stage, bool loaded, unsigned frame,
                                uint32_t now, bool opened) {
    typedef struct {
        unsigned open, page, row, loaded, arena, stage_selected, stage_pending;
        unsigned quality, quality_selected;
        unsigned fps, fps_cache, bg_coarse, fighter_draw, fighter_draw_available, sound, blood,
            shadows, half, pipeline, raw_selected, raw_actual, raw_pending;
        unsigned reuse, skull_chamber, hud, cache_read, cache_write;
        unsigned pages, pages_selected, slots, slots_selected, catalogue, catalogue_selected,
            memory_pending;
        unsigned sampling, sampling_available, glow, embers_half, combo, freeze;
        unsigned frost, bats;
        unsigned canyon_layers, rock_rdp, rock_half, deck_rdp, resolution, tile_fit;
    } Settings;

    Settings current = {.quality = ki_n64_audio_quality_get(),
                        .quality_selected = opt_audio_quality,
                        .open = options_open,
                        .page = options_page,
                        .row = options_row,
                        .loaded = loaded,
                        .arena = arena,
                        .stage_selected = opt_stage_pending ? opt_stage_id : arena,
                        .stage_pending = opt_stage_pending,
                        .fps = show_fps,
                        .fps_cache = fps_cache_fast,
                        .bg_coarse = background_coarse,
                        .fighter_draw = fighter_draw_mode,
                        .fighter_draw_available = loaded && ki_arena_spec(arena) != NULL,
                        .sound = audio_enabled,
                        .blood = ki_n64_blood_mode_get(),
                        .shadows = opt_fighter_shadows_get(),
                        .half = ki_n64_bg_controls_get(KI_BG_HALF_MODE),
                        .pipeline = ki_n64_bg_controls_get(KI_BG_PIPELINE),
                        .raw_selected = opt_raw_target,
                        .raw_actual = ki_n64_bg_controls_get(KI_BG_RAW),
                        .raw_pending = opt_raw_pending,
                        .reuse = ki_n64_bg_controls_get(KI_BG_DIRECT),
                        .skull_chamber = ki_n64_bg_controls_get(KI_BG_SKULL_CHAMBER),
                        .hud = ki_n64_cpu_hud_fast_get(),
                        .cache_read = ki_n64_cpu_cache_read_get(),
                        .cache_write = ki_n64_cpu_cache_write_get(),
                        .pages = ki_n64_audio_cache_pages_get(),
                        .pages_selected = opt_pages,
                        .slots = ki_n64_fighter_group_slots_get(),
                        .slots_selected = opt_slots,
                        .catalogue = ki_n64_audio_catalogue_get(),
                        .catalogue_selected = opt_catalogue,
                        .memory_pending = opt_memory_pending(),
                        .sampling = bg_sample_fast,
                        .sampling_available = loaded && bg_sample_available(stage),
                        .glow = glacius_glow_on,
                        .embers_half = cinder_ambient_half,
                        .combo = show_combo_announcements,
                        .frost = ki_n64_glacius_frost,
                        .bats = ki_n64_sabrewulf_bats,
                        .freeze = freeze_background,
                        .canyon_layers = ki_n64_canyon_layers,
                        .rock_rdp = ki_n64_canyon_anchors_rdp,
                        .rock_half = ki_n64_canyon_rock_half,
                        .deck_rdp = ki_n64_canyon_deck_rdp,
                        .resolution = ki_n64_canyon_quality * 25,
                        .tile_fit = ki_n64_canyon_deck_tile_fit};
    static Settings previous;
    static uint32_t last;
    static unsigned sequence;
    bool changed = opened || !sequence || memcmp(&current, &previous, sizeof current) != 0;
    if (!changed && TIMER_MICROS((uint32_t)(now - last)) < 5000000) {
        return;
    }
    previous = current;
    last = now;
    ++sequence;
    const Settings *s = &current;
    static const char *blood[] = {"FULL", "HALF", "OFF"};
    static const char *half[] = {"ORIGINAL27", "DIRECT19", "DOMAIN7"};
    debugf("OPT_SETTINGS version=5 seq=%u frame=%u tick=%u changed=%u open=%u page=%u row=%u "
           "stage_loaded=%u stage=%u stage_selected=%u stage_pending=%u preset_buttons=APPLY "
           "fps=%u fps_cache=%u bg_coarse=%u fighter_draw=%u fighter_draw_available=%u sound=%u "
           "blood=%s shadows=%u half_decoder=%s pipeline=%u "
           "raw_selected=%u raw_actual=%u raw_pending=%u glacius_reuse=%u skull_exact=%u "
           "hud=%s cache_read=%s cache_write=%s audio_pages=%u audio_pages_selected=%u "
           "fighter_slots=%u fighter_slots_selected=%u catalogue=%u catalogue_selected=%u "
           "memory_pending=%u "
           "bg_sampling=%s bg_sampling_available=%u glow=%u embers=%s combo_text=%u freeze_bg=%u "
           "audio_quality=%u audio_quality_selected=%u frost=%u bats=%u\n",
           sequence, frame, (unsigned)simulation->tick, changed, s->open, s->page, s->row,
           s->loaded, s->arena, s->stage_selected, s->stage_pending, s->fps, s->fps_cache,
           s->bg_coarse, s->fighter_draw, s->fighter_draw_available, s->sound, blood[s->blood],
           s->shadows, half[s->half], s->pipeline, s->raw_selected, s->raw_actual, s->raw_pending,
           s->reuse, s->skull_chamber, s->hud ? "FAST" : "BASE", s->cache_read ? "INDEX" : "RANGE",
           s->cache_write ? "BATCH" : "RANGE", s->pages, s->pages_selected, s->slots,
           s->slots_selected, s->catalogue, s->catalogue_selected, s->memory_pending,
           s->sampling ? "FAST" : "ORIG", s->sampling_available, s->glow,
           s->embers_half ? "HALF" : "FULL", s->combo, s->freeze, s->quality, s->quality_selected,
           s->frost, s->bats);
    if (s->arena == KI1_STAGE_CANYON) {
        debugf("CANYON_SETTINGS layers=%u rock_rdp=%u rock_half=%u deck_rdp=%u "
               "resolution=%u tile_fit=%u shadows=%u\n",
               s->canyon_layers, s->rock_rdp, s->rock_half, s->deck_rdp, s->resolution, s->tile_fit,
               s->shadows);
    }
}
#endif
