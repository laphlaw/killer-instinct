"""Resolve shared core files for tools, including retained flat-layout fixtures."""

from pathlib import Path

COMPONENTS = ("ai", "audio", "combat", "effects", "game", "render", "simulation")
OWNERS = {
    **dict.fromkeys(
        (
            "sound.h",
            "character_sound.c",
            "character_sound.h",
            "character_sound_data.c",
            "character_sound_data.h",
            "character_sound_call.c",
            "character_sound_call.h",
        ),
        "audio",
    ),
    **dict.fromkeys(
        ("combat.c", "combat.h", "commands.c", "commands.h", "crash_context.h", "damage.h"),
        "combat",
    ),
    **dict.fromkeys(
        (
            "effect_config.c",
            "effect_config.h",
            "effects.c",
            "effects.h",
            "hit_effects.c",
            "hit_effects.h",
            "hit_effects_policy.h",
            "hit_effects_render.h",
            "glow_draw.h",
            "shadow_draw.h",
        ),
        "effects",
    ),
    **dict.fromkeys(
        ("game.c", "game.h", "game_policy.h", "state.c", "state_fields.inc", "demo.h"), "game"
    ),
    **dict.fromkeys(
        (
            "simulation.c",
            "simulation.h",
            "animation.c",
            "animation.h",
            "stage_world.h",
            "planar_world.h",
            "flat_effect_projection.h",
            "layered_effect_projection.h",
            "layered_policy.h",
        ),
        "simulation",
    ),
}


def core_path(root, name):
    relative = Path(name)
    base = Path(root) / "core"
    if len(relative.parts) > 1 or (base / relative).is_file():
        return base / relative
    component = "ai" if relative.name.startswith("cpu_ai") else OWNERS.get(relative.name, "render")
    return base / component / relative


def core_files(root, pattern):
    base = Path(root) / "core"
    return sorted(
        [
            *base.glob(pattern),
            *(
                p
                for component in COMPONENTS
                for p in (base / component).glob(pattern)
                if core_path(root, p.name) == p
            ),
        ],
        key=lambda p: p.name,
    )
