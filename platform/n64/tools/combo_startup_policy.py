"""One private benchmark snapshot before the audio/frame epoch; no menu hook."""

from build_real_combo_baseline import once

# Read the effective state, not the manifest's requested values.
EXPRESSIONS = dict(
    fps="show_fps",
    sound="audio_enabled",
    blood="ki_n64_blood_mode_get()",
    shadows="ki_n64_fighter_shadows_get()",
    half_decoder="ki_n64_bg_controls_get(KI_BG_HALF_MODE)",
    pipeline="ki_n64_bg_controls_get(KI_BG_PIPELINE)",
    raw_selected="opt_raw_target",
    raw_actual="ki_n64_bg_controls_get(KI_BG_RAW)",
    raw_pending="opt_raw_pending",
    glacius_reuse="ki_n64_bg_controls_get(KI_BG_DIRECT)",
    skull_chamber_exact="ki_n64_bg_controls_get(KI_BG_SKULL_CHAMBER)",
    hud="ki_n64_cpu_hud_fast_get()",
    cache_read="ki_n64_cpu_cache_read_get()",
    cache_write="ki_n64_cpu_cache_write_get()",
    audio_pages="ki_n64_audio_cache_pages_get()",
    audio_pages_selected="opt_pages",
    fighter_slots="ki_n64_fighter_group_slots_get()",
    fighter_slots_selected="opt_slots",
    catalogue="ki_n64_audio_catalogue_get()",
    catalogue_selected="opt_catalogue",
    memory_pending="opt_memory_pending()",
    bg_sampling="bg_sample_fast",
    glow="glacius_glow_on",
    embers="cinder_ambient_half",
    combo_text="show_combo_announcements",
    freeze_bg="freeze_background",
    stage="arena",
    stage_selected="opt_stage_pending?opt_stage_id:arena",
    stage_pending="opt_stage_pending",
)
ENUMS = dict(
    blood=["FULL", "HALF", "OFF"],
    half_decoder=["ORIGINAL27", "DIRECT19", "DOMAIN7"],
    hud=["BASE", "FAST"],
    cache_read=["RANGE", "INDEX"],
    cache_write=["RANGE", "BATCH"],
    bg_sampling=["ORIG", "FAST"],
    embers=["FULL", "HALF"],
)


def numeric(settings):
    assert settings.keys() == EXPRESSIONS.keys(), "Unaccounted startup setting"
    return {k: str(ENUMS[k].index(v)) if k in ENUMS else v for k, v in settings.items()}


def instrument(source, settings):
    numeric(settings)
    fmt = "CB_STARTUP_SETTINGS " + " ".join(k + "=%u" for k in EXPRESSIONS)
    statement = 'debugf("' + fmt + '\\n",' + ",".join(EXPRESSIONS.values()) + ");"
    # A single snapshot at match creation. The menu remains closed throughout.
    return once(source, 'debugf("CB_AUDIO_BEGIN ', statement + 'debugf("CB_AUDIO_BEGIN ')
