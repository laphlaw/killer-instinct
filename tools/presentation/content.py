"""Resolve independent presentation selections into validated audio plans.

This is build-time tooling, not a playback engine. Packaging rejects currently
unsupported replacement cues and formats. Plans
contain portable content-relative paths.
"""

from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import re
import struct
import wave


class ContentError(ValueError):
    """An explicit selection or declared replacement cannot be resolved."""


SELECTION_DEFAULTS = {
    "music": "original",
    "sfx": "original",
    "voices": "original",
    "graphics": "original",
    "fmvs": "original",
    "viewport": "original-4:3",
    "stages": "ki1",
    "gameplay": "original",
}
STAGE_SETS = ("ki1", "ki2", "random")
GAMEPLAY = ("original", "enhanced")
IDENTIFIER = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*\Z")


def identifier(value, label):
    if not isinstance(value, str) or not IDENTIFIER.fullmatch(value):
        raise ContentError(f"{label}: expected a lowercase, hyphen-separated ID")
    return value


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ContentError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def _keys(value, required, optional=()):
    if not isinstance(value, dict):
        raise ContentError("expected a JSON object")
    missing = set(required) - value.keys()
    extra = value.keys() - set(required) - set(optional)
    if missing or extra:
        raise ContentError(f"missing keys: {sorted(missing)}; unknown keys: {sorted(extra)}")


def _json(path):
    try:
        value = json.loads(path.read_text(), object_pairs_hook=_unique_object)
    except (OSError, ValueError) as error:
        raise ContentError(f"{path}: {error}") from error
    if (
        not isinstance(value, dict)
        or type(value.get("schema_version")) is not int
        or value["schema_version"] != 1
    ):
        raise ContentError(f"{path}: expected schema_version 1")
    return value


def _inside(root, relative):
    if not isinstance(relative, str) or not relative or "\\" in relative:
        raise ContentError("asset paths must be nonempty POSIX relative paths")
    part = PurePosixPath(relative)
    if part.is_absolute() or ".." in part.parts:
        raise ContentError(f"asset path escapes its pack: {relative}")
    path = (root / relative).resolve()
    if not path.is_relative_to(root.resolve()):
        raise ContentError(f"symlink escapes content root/pack: {relative}")
    return path


def _digest(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _wave_info(path):
    try:
        with wave.open(str(path), "rb") as source:
            channels, width, rate, frames = source.getparams()[:4]
            if (
                channels not in (1, 2)
                or width != 2
                or not 8000 <= rate <= 192000
                or not frames
                or source.getcomptype() != "NONE"
            ):
                raise ContentError(f"{path}: expected nonempty mono/stereo PCM16 WAV, 8–192 kHz")
            remaining = frames * channels * width
            while remaining:
                block = source.readframes(min(65536, remaining // (channels * width)))
                if not block:
                    raise ContentError(f"{path}: truncated PCM data")
                remaining -= len(block)
    except (OSError, EOFError, wave.Error) as error:
        raise ContentError(f"{path}: invalid WAV: {error}") from error
    return dict(channels=channels, sample_rate=rate, frames=frames, sha256=_digest(path))


def music_catalog(root):
    """Known native selection/stage bindings, not the complete arcade soundtrack.

    Quartet slots retain existing source identities; do not invent semantic names
    or infer runtime context from command alone (different stages share commands).
    """
    data = _json(_inside(root, "music-cues.json"))
    _keys(
        data,
        ("schema_version", "selection_command", "credits_command", "stage_quartets"),
        ("ki2_stages", "humiliation_command"),
    )
    if not isinstance(data["stage_quartets"], dict):
        raise ContentError("stage_quartets must be an object")
    cues = {"music.selection": data["selection_command"], "music.credits": data["credits_command"]}
    if "humiliation_command" in data:
        cues["music.humiliation"] = data["humiliation_command"]
    for stage, quartet in data["stage_quartets"].items():
        identifier(stage, "stage")
        if not isinstance(quartet, list) or len(quartet) != 4:
            raise ContentError(f"{stage}: expected four original music commands")
        for slot, command in enumerate(quartet):
            cues[f"music.stage.{stage}.slot{slot}"] = command
    if any(type(command) is not int or not 0 < command <= 65535 for command in cues.values()):
        raise ContentError("original music commands must be positive U16 integers")
    return cues


def ki2_stage_music_cues(root):
    """Stage cues of the KI2 stages, which a music pack may replace.

    Their original music comes from the user's KI2 sound files when the game runs,
    not from a known command, so these cues have no original route: without a
    replacement the game plays the KI2 music itself.
    """
    stages = _json(_inside(root, "music-cues.json")).get("ki2_stages", [])
    if not isinstance(stages, list) or len(set(map(str, stages))) != len(stages):
        raise ContentError("ki2_stages must be a list of distinct stage IDs")
    return {
        f"music.stage.{identifier(stage, 'KI2 stage')}.slot{slot}"
        for stage in stages
        for slot in range(4)
    }


VOICE_CUES = dict(
    zip(
        [
            "voice.announcer." + name
            for name in (
                "triple",
                "super",
                "hyper",
                "brutal",
                "master",
                "awesome",
                "blaster",
                "monster",
                "king",
                "killer",
                "crazy",
                "godlike",
                "ultra",
                "ultimate",
                "combo-breaker",
            )
        ],
        (5334, 5337, 5338, 5344, 5340, 5350, 5348, 5341, 5346, 5352, 5352, 5352, 5354, 5524, 5358),
    )
)  # Original B760 queue, six writes eight ticks apart.


LOCAL_TRACKS = "pack.local.json"


def _audio_pack(root, pack_id, cues, kind="music"):
    directory = _inside(root, f"packs/{kind}/{pack_id}")
    data = _json(_inside(directory, "pack.json"))
    _keys(data, ("schema_version", "id", "kind", "version", "name", "tracks"))
    if data["id"] != pack_id or data["kind"] != kind:
        raise ContentError(f"{pack_id}: pack ID/kind must match its directory/category")
    if not isinstance(data["version"], str) or not re.fullmatch(r"\d+\.\d+\.\d+", data["version"]):
        raise ContentError(f"{pack_id}: expected a major.minor.patch pack version")
    if not isinstance(data["name"], str) or not data["name"].strip():
        raise ContentError(f"{pack_id}: name must be nonempty")
    if not isinstance(data["tracks"], dict):
        raise ContentError(f"{pack_id}: tracks must be an object")
    # Music is made from many album tracks, and a player may not have them all:
    # a cue whose files are missing plays the original, as long as some of the
    # pack's files are in place.
    if kind == "music" and _any_installed(directory, data["tracks"]):
        data = dict(
            data,
            tracks={
                cue: track
                for cue, track in data["tracks"].items()
                if not isinstance(track, dict)
                or all((directory / name).exists() for name in _declared_files(track))
            },
        )
    # A pack.local.json beside pack.json adds or replaces tracks on one machine,
    # for recordings that are not published. Git ignores it. When none of the
    # pack's own files are installed, the local tracks play on their own.
    local_path = directory / LOCAL_TRACKS
    local = None
    if local_path.is_file():
        local = _json(_inside(directory, LOCAL_TRACKS))
        _keys(local, ("schema_version", "tracks"))
        if not isinstance(local["tracks"], dict):
            raise ContentError(f"{pack_id}: {LOCAL_TRACKS} tracks must be an object")
        base = data["tracks"] if _any_installed(directory, data["tracks"]) else {}
        data = dict(data, tracks={**base, **local["tracks"]})
    if data["tracks"].keys() - cues.keys():
        raise ContentError(
            f"{pack_id}: unknown {kind} cues: {sorted(data['tracks'].keys() - cues.keys())}"
        )
    tracks, files = {}, {}

    def resolve_track(cue, track):
        _keys(track, ("file",), ("loop", "gain_db"))
        path = _inside(directory, track["file"])
        if path not in files:
            files[path] = _wave_info(path)
        info = files[path]
        loop = track.get("loop")
        if kind == "voices" and loop is not None:
            raise ContentError(f"{cue}: voices must be one-shot")
        if loop is not None:
            _keys(loop, ("start_frame", "end_frame"))
            start, end = loop["start_frame"], loop["end_frame"]
            if (
                type(start) is not int
                or type(end) is not int
                or not 0 <= start < end <= info["frames"]
            ):
                raise ContentError(
                    f"{cue}: loop must satisfy 0 <= start_frame < end_frame <= WAV frames"
                )
        gain = track.get("gain_db", 0)
        if type(gain) not in (int, float) or not math.isfinite(gain) or not -60 <= gain <= 12:
            raise ContentError(f"{cue}: gain_db must be finite and within -60..12")
        return dict(
            provider="replacement",
            pack=pack_id,
            version=data["version"],
            file=path.relative_to(root).as_posix(),
            **info,
            loop=loop,
            gain_db=gain,
        )

    for cue, track in data["tracks"].items():
        if isinstance(track, dict) and "variants" in track:
            _keys(track, ("variants",))
            if (
                kind != "voices"
                or not isinstance(track["variants"], list)
                or not 1 <= len(track["variants"]) <= 32
            ):
                raise ContentError(f"{cue}: expected 1..32 voice variants")
            tracks[cue] = dict(
                provider="replacement",
                pack=pack_id,
                version=data["version"],
                variants=[resolve_track(cue, variant) for variant in track["variants"]],
            )
        else:
            tracks[cue] = resolve_track(cue, track)
    identity = {key: data[key] for key in ("id", "kind", "version", "name")}
    identity["manifest_sha256"] = _digest(directory / "pack.json")
    if local is not None:
        identity["local_sha256"] = _digest(local_path)
    return identity, tracks


def _declared_files(value):
    if isinstance(value, dict):
        if isinstance(value.get("file"), str):
            yield value["file"]
        for item in value.values():
            yield from _declared_files(item)
    elif isinstance(value, list):
        for item in value:
            yield from _declared_files(item)


def pack_installed(content_root, kind, pack_id):
    """Return whether any file a pack declares is present.

    The music, announcer and label packs hold recordings and pictures that are
    not part of the arcade game, so a checkout may have only their manifests.
    """
    directory = _inside(Path(content_root).resolve(), f"packs/{kind}/{pack_id}")
    data = _json(_inside(directory, "pack.json"))
    entries = data.get("labels") if kind == "graphics" else data.get("tracks")
    if _any_installed(directory, entries):
        return True
    local = directory / LOCAL_TRACKS
    return kind != "graphics" and local.is_file() and _any_installed(directory, _json(local))


def _any_installed(directory, entries):
    return any((directory / name).exists() for name in _declared_files(entries))


def resolve_presentation(content_root, preset="original", *, music=None, absent_packs=False):
    """Return a portable, content-pinned plan; no device, core or retail assets.

    Explicitly selected missing/broken packs fail. Only undeclared cues fall back.
    With absent_packs, a selected pack none of whose files are installed falls
    back to the original instead. A music pack with some files missing plays
    the original for those cues; any other pack with files missing fails.
    The original preset is immutable: use remastered/custom presets for overrides.
    Music, announcer voices, the native flat-stage viewport, the stage set
    (KI1, KI2 or random) and gameplay (original or enhanced) are supported.
    """
    root = Path(content_root).resolve()
    identifier(preset, "preset")
    if preset in ("remix", "enhanced"):
        preset = "remastered"
    data = _json(_inside(root, f"presets/{preset}.json"))
    _keys(data, ("schema_version", "id", "selections"))
    if data["id"] != preset:
        raise ContentError("preset ID must match its filename")
    _keys(data["selections"], SELECTION_DEFAULTS)
    selections = dict(data["selections"])
    if preset == "original" and selections != SELECTION_DEFAULTS:
        raise ContentError("original preset must retain every original selection")
    if music is not None:
        if preset == "original" and music != "original":
            raise ContentError("select remastered/custom preset before overriding original music")
        selections["music"] = music
    for category, selection in selections.items():
        if category in ("music", "voices", "graphics"):
            identifier(selection, f"{category} pack")
        elif category == "viewport" and selection == "flat-16:9-poc" and preset != "original":
            continue
        elif category == "stages" and selection in STAGE_SETS and preset != "original":
            continue
        elif category == "gameplay" and selection in GAMEPLAY and preset != "original":
            continue
        elif selection != SELECTION_DEFAULTS[category]:
            raise ContentError(f"{category}: replacement support is reserved, not implemented")
    if absent_packs:
        for category in ("music", "voices", "graphics"):
            selection = selections[category]
            if selection != "original" and not pack_installed(root, category, selection):
                selections[category] = "original"
    cues = music_catalog(root)
    ki2_cues = ki2_stage_music_cues(root)
    pack, overrides = None, {}
    if selections["music"] != "original":
        pack, overrides = _audio_pack(
            root, selections["music"], {**cues, **dict.fromkeys(ki2_cues)}
        )
    routes = {cue: dict(provider="original", command=command) for cue, command in cues.items()}
    for cue, track in overrides.items():
        # A KI2 stage has no original command to record.
        routes[cue] = dict(track) if cue in ki2_cues else dict(track, original_command=cues[cue])
    voice_pack, voice_overrides = None, {}
    if selections["voices"] != "original":
        voice_pack, voice_overrides = _audio_pack(root, selections["voices"], VOICE_CUES, "voices")
    voices = {
        cue: dict(provider="original", command=command) for cue, command in VOICE_CUES.items()
    }
    for cue, track in voice_overrides.items():
        voices[cue] = dict(track, original_command=VOICE_CUES[cue])
    graphics_pack, graphics = None, {}
    if selections["graphics"] != "original":
        graphics_pack, graphics = _graphics_pack(root, selections["graphics"])
    plan = dict(
        schema_version=1,
        preset=preset,
        selections=selections,
        music_pack=pack,
        music=routes,
        voices_pack=voice_pack,
        voices=voices,
        graphics_pack=graphics_pack,
        graphics=graphics,
        playback_integration="music-pack-v1",
    )
    canonical = json.dumps(plan, sort_keys=True, separators=(",", ":"), allow_nan=False)
    plan["plan_sha256"] = hashlib.sha256(canonical.encode()).hexdigest()
    return plan


def _graphics_pack(root, pack_id):
    directory = _inside(root, f"packs/graphics/{pack_id}")
    data = _json(_inside(directory, "pack.json"))
    _keys(data, ("schema_version", "id", "kind", "version", "name", "labels"))
    if (
        data["id"] != pack_id
        or data["kind"] != "graphics"
        or not isinstance(data["version"], str)
        or not re.fullmatch(r"\d+\.\d+\.\d+", data["version"])
        or not isinstance(data["name"], str)
        or not data["name"].strip()
        or not isinstance(data["labels"], dict)
        or set(data["labels"]) != {"combo.crazy", "combo.godlike"}
    ):
        raise ContentError("Expected a complete Enhanced combo-label graphics pack")
    labels = {}
    for cue, entry in data["labels"].items():
        _keys(entry, ("file",))
        path = _inside(directory, entry["file"])
        try:
            raw = path.read_bytes()
        except OSError as error:
            raise ContentError(str(error)) from error
        if len(raw) < 8 or raw[:4] != b"KICL":
            raise ContentError("Invalid combo-label header")
        width, height = struct.unpack_from(">HH", raw, 4)
        if not 1 <= width <= 150 or not 1 <= height <= 32 or len(raw) != 8 + width * height * 3:
            raise ContentError("Invalid combo-label dimensions/length")
        if any(raw[i] > 4 for i in range(10, len(raw), 3)) or any(
            raw[i] & 128 for i in range(8, len(raw), 3)
        ):
            raise ContentError("Invalid combo-label pixels")
        labels[cue] = dict(
            file=path.relative_to(root).as_posix(),
            sha256=_digest(path),
            width=width,
            height=height,
            pack=pack_id,
        )
    identity = {key: data[key] for key in ("id", "kind", "version", "name")}
    identity["manifest_sha256"] = _digest(directory / "pack.json")
    return identity, labels
