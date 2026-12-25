"""Modern-only stage pack validation and byte-preserving packaging.

Stage availability is independent of the Original/Enhanced presentation preset.
N64 does not import this packaging step or the modern stage catalog.
"""

from pathlib import Path
import hashlib
import json
import re
import shutil
from .content import ContentError, _inside, _json, _keys, identifier

# Current source adapter has stable serialized catalog identities. Changing
# order needs an explicit save-format migration, not a manifest-only reorder.
KI2_ORDER = (0, 1, 3, 4, 5, 11, 12, 15, 6, 7, 8, 9, 10)


def stage_pack(content_root, pack_id="ki2", payloads=True):
    root = Path(content_root)
    identifier(pack_id, "stage pack")
    directory = _inside(root, f"packs/stages/{pack_id}")
    data = _json(directory / "pack.json")
    _keys(data, ("schema_version", "id", "kind", "name", "version", "stages", "companions"))
    if data["id"] != pack_id or data["kind"] != "stages" or pack_id != "ki2":
        raise ContentError("Unsupported or mismatched stage pack ID/kind")
    if (
        not isinstance(data["name"], str)
        or not data["name"].strip()
        or not isinstance(data["version"], str)
        or not re.fullmatch(r"\d+\.\d+\.\d+", data["version"])
    ):
        raise ContentError("Stage pack requires a name and semantic version")
    if not isinstance(data["stages"], list) or len(data["stages"]) != len(KI2_ORDER):
        raise ContentError("KI2 stage pack requires all13 stable catalog entries")
    if not isinstance(data["companions"], list) or len(data["companions"]) != 7:
        raise ContentError(
            "KI2 stage pack requires bridge, projected, particle, prop, weather, debris and stage-audio companions"
        )
    expected_paths = []
    for row, slot in zip(data["stages"], KI2_ORDER):
        _keys(row, ("source_slot", "key", "name", "renderer", "file", "runtime_path", "sha256"))
        renderer = "projected" if 6 <= slot <= 10 else "layered" if slot == 5 else "scanline"
        if (
            type(row["source_slot"]) is not int
            or row["source_slot"] != slot
            or row["key"] != f"ki2-{slot}"
            or row["renderer"] != renderer
        ):
            raise ContentError(
                "Stage order/key/renderer differs from the serialized native adapter"
            )
        if not isinstance(row["name"], str) or not row["name"].strip():
            raise ContentError("Stage name must be nonempty")
        expected_paths.append(f"stage{slot:02d}/cache.bin")
    expected_paths += [
        "stage05/bridge.bin",
        "projected-constants.bin",
        "scenery-particles.bin",
        "scenery-props.bin",
        "scenery-weather-v2.bin",
        "scenery-debris.bin",
        "stage-audio.bin",
    ]
    for row, relative in zip(data["stages"] + data["companions"], expected_paths):
        if row in data["companions"]:
            _keys(row, ("file", "runtime_path", "sha256"))
        if row["file"] != "assets/" + relative or row["runtime_path"] != "/ki2/" + (
            "scenery-weather.bin" if relative == "scenery-weather-v2.bin" else relative
        ):
            raise ContentError("Stage asset path differs from its stable runtime binding")
        path = _inside(directory, row["file"])
        if not isinstance(row["sha256"], str) or not re.fullmatch(r"[0-9a-f]{64}", row["sha256"]):
            raise ContentError("Stage asset requires SHA256 identity")
        if payloads and (
            not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != row["sha256"]
        ):
            raise ContentError(f"Missing or changed stage asset: {path}")
    return directory, data


def stage_pack_installed(content_root, pack_id="ki2"):
    """Return whether any of a stage pack's files are present.

    The KI2 pack is made from Killer Instinct 2 files, so a checkout may have
    only its manifest. Then the game is built without the KI2 stages.
    """
    identifier(pack_id, "stage pack")
    directory = _inside(Path(content_root), f"packs/stages/{pack_id}")
    data = _json(directory / "pack.json")
    rows = data.get("stages", []) + data.get("companions", [])
    return any((directory / row["file"]).exists() for row in rows if isinstance(row, dict))


def package_stages(content_root, destination=None, catalog=None):
    installed = stage_pack_installed(content_root)
    # Without the files the catalog still lists the stages, so stage numbers
    # keep their meaning; the game leaves them out when their files are absent.
    directory, data = stage_pack(content_root, payloads=installed)
    # Validate every input before creating/replacing any output.
    if destination is not None and installed:
        destination = Path(destination)
        for row in data["stages"] + data["companions"]:
            target = destination / row["runtime_path"].lstrip("/")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(directory / row["file"], target)
    if catalog is not None:
        lines = [
            "/* Generated from content/packs/stages/ki2/pack.json; do not edit. */",
            "#pragma once",
            "#define KI2_STAGE_PACK_CATALOG(X) \\",
        ]
        for i, row in enumerate(data["stages"]):
            fields = (row["runtime_path"], "KI2: " + row["name"], row["name"], row["key"])
            lines.append(
                " X("
                + ",".join(json.dumps(field) for field in fields)
                + ")"
                + (" \\" if i + 1 < len(data["stages"]) else "")
            )
        text = "\n".join(lines) + "\n"
        catalog = Path(catalog)
        if not catalog.exists() or catalog.read_text() != text:
            catalog.parent.mkdir(parents=True, exist_ok=True)
            catalog.write_text(text)
    return data if installed else None
