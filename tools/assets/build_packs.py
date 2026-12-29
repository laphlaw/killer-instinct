#!/usr/bin/env python3
"""Make the optional music and announcer packs from recordings you supply.

    python3 tools/assets/build_packs.py [--source DIR ...]
    python3 tools/assets/build_packs.py --list

Each pack folder under content/packs that has a sources.json can be made this
way. The manifest names every recording the pack needs by SHA-256, so the names
of your files, their folders and any .zip around them do not matter. Each
recording is converted with FFmpeg to the mono 31,250 Hz WAV the game plays and
checked against the sample hash in the manifest. An entry with "trim" keeps
only part of its recording, so one album track can make several files.

A pack may also have a fingerprints.json that describes how some of its album
tracks sound. Those tracks are also recognized in any other rip, in any format
(see audio_match.py): the parts are cut where they fall in that rip, and the
result is checked by its length and loudness instead of its hash. An optional
ordered list of "parts" also lets the pack join separate recordings when
the complete edit is unavailable.

Without --source, the tool looks in the drop folders under sources/ (see
SOURCE_FOLDERS). A pack is made only when every recording it needs is found,
because the game refuses a pack with files missing, unless its manifest says
"partial": true, as the music pack does: then it is made from the recordings
found, and the game plays the original for the rest. Files already in place are
left alone. A manifest's "copies" are copied where other builds read them,
even if only one N64 announcer call is available. --list prints the recordings
each pack needs. See docs/content-packs.md.
"""

import argparse
import hashlib
from itertools import groupby
import json
import lzma
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
CONTENT = ROOT / "content"
MANIFEST = "sources.json"
# The git-ignored folders where users put their recordings, by product.
SOURCE_FOLDERS = {
    "ki2013": ROOT / "sources/ki2013",
    "soundtrack": ROOT / "sources/soundtrack",
}
# Recordings made for this port, committed and always searched.
COMMITTED_SOURCES = ROOT / "content/audio/announcer"
# Members larger than this are not recordings; skip them without reading.
LARGEST_SOURCE = 1 << 28
MAX_VOICE_BYTES = 8 << 20
FINGERPRINTS = "fingerprints.json"
# Verified outputs whose file hashes differ from the reference WAVs.
RECEIPT = "made-by-sound.json"
AUDIO_SUFFIXES = {".mp3", ".m4a", ".aac", ".flac", ".wav", ".ogg", ".opus", ".aif", ".aiff", ".wma"}
MATCHER = ROOT / "tools/assets/audio_match.py"
ASSET_PYTHON = ROOT / "build/asset-python/bin/python3"
# How far a file made from another rip may stray from the reference.
LOUDNESS_TOLERANCE_DB = 1.5
FRAME_TOLERANCE = 64


class PackError(Exception):
    pass


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def wav_samples(data):
    """Return the bytes of a WAV file's data chunk."""
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise PackError("not a WAV file")
    at = 12
    while at + 8 <= len(data):
        kind, size = data[at : at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if kind == b"data":
            return data[at + 8 : at + 8 + size]
        at += 8 + size + (size & 1)
    raise PackError("WAV file has no data chunk")


def load_manifests(content_root, *, n64_only=False):
    """Return [(pack folder, manifest)] for every pack with a sources.json."""
    found = []
    category = "voices" if n64_only else "*"
    for path in sorted((content_root / "packs").glob(f"{category}/*/{MANIFEST}")):
        manifest = json.loads(path.read_text())
        if manifest.get("schema_version") != 1:
            raise PackError(f"{path}: unknown schema_version")
        if n64_only:
            copied = {copy["file"] for copy in manifest.get("copies", ())}
            manifest["files"] = [entry for entry in manifest["files"] if entry["file"] in copied]
            if not manifest["files"]:
                continue
        found.append((path.parent, manifest))
    return found


class Source:
    """One recording found in a folder: a file, or a member of a .zip.

    offset is set for a rip found by how it sounds: how many seconds later the
    music starts in it than in the reference recording, whose rate is rate and
    whose loudness is lufs. seconds is set when the reference is part of a
    longer track: the rip is that track, and the part lasts seconds.
    """

    def __init__(self, label, path, member=None, offset=None, rate=None, lufs=None, seconds=None):
        self.label, self.path, self.member = label, path, member
        self.offset, self.rate, self.lufs = offset, rate, lufs
        self.seconds = seconds
        self.gain = None

    def read(self):
        if self.member is None:
            return self.path.read_bytes()
        with zipfile.ZipFile(self.path) as archive:
            return archive.read(self.member)


class JoinedSource:
    """An ordered set of sound matches that together make one complete entry."""

    def __init__(self, parts):
        self.parts = parts
        self.label = " + ".join(part.label for part in parts)


def zip_members(path):
    """Skip damaged ZIP directories during discovery, keeping other folders usable."""
    try:
        archive = zipfile.ZipFile(path)
    except (zipfile.BadZipFile, UnicodeDecodeError, NotImplementedError) as exc:
        print(f"Skipping {path}: {exc}", file=sys.stderr)
        return
    with archive:
        for info in archive.infolist():
            yield archive, info


def read_candidate(archive, member):
    """One damaged, encrypted or unsupported member need not hide other assets."""
    try:
        return archive.read(member)
    except (zipfile.BadZipFile, EOFError, RuntimeError, OSError, zlib.error, lzma.LZMAError) as exc:
        name = member.filename if isinstance(member, zipfile.ZipInfo) else member
        print(f"Skipping {archive.filename}:{name}: {exc}", file=sys.stderr)
        return None


def scan(folders, wanted, candidates):
    """Find the wanted recordings in folders and in any .zip there.

    Collect small unmatched files for a second pass unless candidates is None.
    Returns {sha256: Source}.
    """
    sizes = set(wanted.values())
    found = {}

    def consider(size, read, source):
        if size in sizes:
            data = read()
            if data is None:
                return
            digest = sha256_bytes(data)
            if digest in wanted:
                found.setdefault(digest, source)
                return
        if candidates is not None and folder != COMMITTED_SOURCES and size <= MAX_VOICE_BYTES:
            candidates.append(source)

    for folder in folders:
        for path in sorted(p for p in folder.rglob("*") if p.is_file()):
            label = str(path.relative_to(folder))
            if zipfile.is_zipfile(path):
                for archive, info in zip_members(path):
                    if info.is_dir() or info.file_size > LARGEST_SOURCE:
                        continue
                    consider(
                        info.file_size,
                        lambda: read_candidate(archive, info),
                        Source(f"{label}:{info.filename}", path, info.filename),
                    )
                continue
            consider(path.stat().st_size, path.read_bytes, Source(label, path))
    return found


def voice_inputs(candidates):
    """Scan each ZIP once even when it contains many short clips."""
    for path, sources in groupby(candidates, key=lambda source: source.path):
        if zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as archive:
                for source in sources:
                    data = read_candidate(archive, source.member)
                    if data is not None:
                        yield source, data
        else:
            for source in sources:
                yield source, source.read()


def match_voices(manifests, candidates, found, ffmpeg):
    """Accept lossless rewraps only when the entire converted call matches."""
    for folder, manifest in manifests:
        if not manifest["pack"].startswith("voices/"):
            continue
        wanted = {
            (entry["frames"], entry["pcm_sha256"]): entry["source"]["sha256"]
            for entry in manifest["files"]
            if entry["source"]["sha256"] not in found
            and not entry.get("trim")
            and not installed(folder, entry)
        }
        if not wanted:
            continue
        # Stop after one extra frame so a longer recording cannot match a prefix.
        limit = 2 * (max(frames for frames, _ in wanted) + 1)
        for source, data in voice_inputs(candidates):
            if data[:4] not in (b"RIFF", b"fLaC", b"FORM"):
                continue
            decoded = subprocess.run(
                [ffmpeg, "-v", "error", "-xerror", "-protocol_whitelist", "pipe", "-i", "pipe:0"]
                + manifest["conversion"]
                + ["-fs", str(limit), "-f", "s16le", "pipe:1"],
                input=data,
                capture_output=True,
            )
            if decoded.returncode:
                continue
            pcm = decoded.stdout
            digest = wanted.pop((len(pcm) // 2, sha256_bytes(pcm)), None)
            if digest:
                found[digest] = source
                if not wanted:
                    break


def load_fingerprints(manifests):
    """Return {sha256: fingerprint} from every pack's fingerprints.json."""
    found = {}
    for folder, _ in manifests:
        path = folder / FINGERPRINTS
        if path.is_file():
            data = json.loads(path.read_text())
            if data.get("schema_version") != 1:
                raise PackError(f"{path}: unknown schema_version")
            found.update(data["tracks"])
    return found


def audio_files(folders, extract_to):
    """Every audio file in folders; audio members of a .zip are extracted to extract_to."""
    files = []
    for folder in folders:
        for path in sorted(p for p in folder.rglob("*") if p.is_file()):
            if zipfile.is_zipfile(path):
                for number, (archive, info) in enumerate(zip_members(path)):
                    suffix = Path(info.filename).suffix.lower()
                    if info.is_dir() or suffix not in AUDIO_SUFFIXES:
                        continue
                    if info.file_size > LARGEST_SOURCE:
                        continue
                    data = read_candidate(archive, info)
                    if data is None:
                        continue
                    target = extract_to / f"{len(files)}-{number}{suffix}"
                    target.write_bytes(data)
                    files.append((f"{path.name}:{info.filename}", target))
            elif path.suffix.lower() in AUDIO_SUFFIXES:
                files.append((str(path.relative_to(folder)), path))
    return files


def matcher_python():
    """The Python with NumPy that setup.py installs, else this one."""
    return ASSET_PYTHON if ASSET_PYTHON.is_file() else Path(sys.executable)


def find_by_sound(folders, references, extract_to):
    """Find fingerprinted tracks among the audio files in folders.

    Returns a Source or JoinedSource for each matched reference SHA-256.
    """
    files = audio_files(folders, extract_to)
    if not files or not references:
        return {}
    # Search for complete edits and their individual parts in one pass over the files.
    tracks = dict(references)
    joins = {}
    for digest, reference in references.items():
        if parts := reference.get("parts"):
            keys = [f"{digest}:{i}" for i in range(len(parts))]
            joins[digest] = keys
            tracks.update(zip(keys, parts))
    table = extract_to / "fingerprints.json"
    table.write_text(json.dumps({"schema_version": 1, "tracks": tracks}))
    result = subprocess.run(
        [str(matcher_python()), str(MATCHER), "locate", str(table)]
        + [str(path) for _, path in files],
        capture_output=True,
        text=True,
    )
    if result.returncode and "numpy" in result.stderr:
        raise PackError(
            "Matching recordings by sound needs NumPy; run tools/assets/setup.py, which "
            f"installs it.\n{result.stderr.strip()}"
        )
    if result.returncode:
        raise PackError(f"Matching recordings by sound failed.\n{result.stderr.strip()}")
    labels = {str(path): label for label, path in files}
    matches = {
        digest: Source(
            labels[match["path"]],
            Path(match["path"]),
            offset=match["offset"],
            rate=tracks[digest]["rate"],
            lufs=tracks[digest]["lufs"],
            seconds=tracks[digest]["seconds"] if tracks[digest].get("within") else None,
        )
        for digest, match in json.loads(result.stdout).items()
    }
    for digest, keys in joins.items():
        if digest not in matches and all(key in matches for key in keys):
            matches[digest] = JoinedSource([matches[key] for key in keys])
    return {key: matches[key] for key in references if key in matches}


def wanted_sources(manifests):
    return {
        entry["source"]["sha256"]: entry["source"]["bytes"]
        for _, manifest in manifests
        for entry in manifest["files"]
    }


def unique_sources(manifest):
    """The distinct recordings a pack needs, in manifest order."""
    seen = {}
    for entry in manifest["files"]:
        seen.setdefault(entry["source"]["sha256"], entry["source"])
    return list(seen.values())


def trim_filter(entry):
    """FFmpeg options that keep only the part of the recording an entry uses.

    "trim" counts samples at the recording's own rate: start_sample is the first
    one kept and end_sample the first one dropped, or null for the end.
    """
    trim = entry.get("trim")
    if trim is None:
        return []
    start, end = trim.get("start_sample"), trim.get("end_sample")
    if (
        set(trim) != {"start_sample", "end_sample"}
        or type(start) is not int
        or start < 0
        or not (end is None or (type(end) is int and end > start))
    ):
        raise PackError(f"{entry['file']}: trim needs start_sample and end_sample (or null)")
    bounds = f"start_sample={start}" + ("" if end is None else f":end_sample={end}")
    return ["-af", f"atrim={bounds},asetpts=N/SR/TB"]


def sample_rate(path):
    result = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries"]
        + ["stream=sample_rate", "-of", "csv=p=0", str(path)],
        capture_output=True,
        text=True,
    )
    try:
        return int(result.stdout.strip().split(",")[0])
    except ValueError:
        raise PackError(f"cannot read the sample rate of {path}") from None


def sound_filter(entry, source, rate):
    """FFmpeg options that cut an entry's part out of a rip found by sound.

    The trim counts samples of the reference recording; rate is the rip's. The
    part is brought to the reference's loudness, since rips are mastered or
    normalized differently.
    """
    trim = entry.get("trim") or {"start_sample": 0, "end_sample": None}
    trim_filter({"file": entry["file"], "trim": trim})

    def at(sample):
        return round((sample / source.rate + source.offset) * rate)

    start = at(trim["start_sample"])
    end = trim["end_sample"]
    if end is None and source.seconds is not None:
        # The rip goes on past the part: stop where the reference ends.
        end = round(source.seconds * source.rate)
    bounds = f"start_sample={max(0, start)}"
    if end is not None:
        bounds += f":end_sample={at(end)}"
    steps = [f"atrim={bounds}", "asetpts=N/SR/TB"]
    if start < 0:
        # The rip starts after the part does, usually because it lacks the
        # reference's leading silence: put the silence back.
        steps.append(f"adelay=delays={-start}S:all=1")
    steps.append(f"volume={source.gain:.2f}dB")
    return ",".join(steps)


def receipt(folder):
    path = folder / RECEIPT
    return json.loads(path.read_text()) if path.is_file() else {}


def installed(folder, entry):
    path = folder / entry["file"]
    if not path.is_file():
        return False
    digest = sha256_file(path)
    return digest == entry["sha256"] or receipt(folder).get(entry["file"]) == digest


def loudness(path):
    """Integrated loudness in LUFS (EBU R128), measured by FFmpeg."""
    result = subprocess.run(
        [
            "ffmpeg",
            "-hide_banner",
            "-nostats",
            "-i",
            str(path),
            "-af",
            "ebur128",
            "-f",
            "null",
            "-",
        ],
        capture_output=True,
        text=True,
    )
    values = [
        line.split()[1] for line in result.stderr.splitlines() if line.strip().startswith("I:")
    ]
    if not values:
        raise PackError(f"could not measure the loudness of {path}")
    return float(values[-1])


def fit_length(path, frames):
    """Pad or shorten a mono 16-bit WAV to frames; return how many frames it was."""
    with wave.open(str(path), "rb") as stream:
        params = stream.getparams()
        data = stream.readframes(params.nframes)
    had = len(data) // 2
    data = data[: frames * 2] + b"\0\0" * max(0, frames - had)
    with wave.open(str(path), "wb") as stream:
        stream.setparams(params)
        stream.writeframes(data)
    return had


def cut_part(ffmpeg, path, source, staging):
    """Copy the part of a longer rip that a reference describes, to measure it."""
    part = staging / "part.wav"
    subprocess.run(
        [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", str(path)]
        + ["-ss", f"{max(0.0, source.offset):.4f}", "-t", f"{source.seconds:.4f}", str(part)],
        check=True,
        capture_output=True,
    )
    return part


def matched_filter(ffmpeg, source, entry, staging):
    if source.gain is None:
        path = source.path
        if source.seconds is not None:
            path = cut_part(ffmpeg, path, source, staging)
        source.gain = source.lufs - loudness(path)
    return sound_filter(entry, source, sample_rate(source.path))


def conversion_args(ffmpeg, source, entry, staging, number):
    """Select and align the inputs before the pack's usual output conversion."""
    if isinstance(source, JoinedSource):
        if entry.get("trim"):
            raise PackError(f"{entry['file']}: joined sources must describe the complete output")
        inputs, filters, pads = [], [], []
        for i, part in enumerate(source.parts):
            inputs.extend(["-i", str(part.path)])
            chain = matched_filter(ffmpeg, part, entry, staging)
            filters.append(f"[{i}:a:0]{chain}[part{i}]")
            pads.append(f"[part{i}]")
        filters.append("".join(pads) + f"concat=n={len(pads)}:v=0:a=1[out]")
        return [*inputs, "-filter_complex", ";".join(filters), "-map", "[out]"]

    if source.offset is not None:
        return ["-i", str(source.path), "-af", matched_filter(ffmpeg, source, entry, staging)]
    path = source.path
    if source.member is not None:
        path = staging / f"source-{number}{Path(source.member).suffix}"
        path.write_bytes(source.read())
    return ["-i", str(path), *trim_filter(entry)]


def check_by_sound(manifest, entry, source, output):
    """Check a file made from a rip found by sound, and return a note about it."""
    had = fit_length(output, entry["frames"])
    # A part that runs to the end of the track may have more after it in a rip,
    # such as a CD's silence; the extra is cut off. Any other length must match.
    to_end = (entry.get("trim") or {}).get("end_sample") is None
    if had < entry["frames"] - FRAME_TOLERANCE or (
        not to_end and had > entry["frames"] + FRAME_TOLERANCE
    ):
        raise PackError(
            f"{manifest['pack']}: {entry['file']} made from {source.label} has {had} frames, "
            f"not {entry['frames']}; the rip may be a different version of the track"
        )
    level = loudness(output)
    if abs(level - entry["lufs"]) > LOUDNESS_TOLERANCE_DB:
        raise PackError(
            f"{manifest['pack']}: {entry['file']} made from {source.label} plays at "
            f"{level:.1f} LUFS, not {entry['lufs']:.1f}; the rip may be a different master"
        )
    return f"{entry['file']}: made from {source.label}, recognized by sound"


class Result:
    """What happened to one pack: made, present, partial, ready (check only) or missing.

    A pack whose manifest has "partial": true is made from the recordings that
    are found; the game plays the original wherever a missing one would play.
    Its status is then partial, and missing names the rest.
    """

    def __init__(self, manifest, found):
        self.pack = manifest["pack"]
        self.fallback = manifest["fallback"]
        sources = unique_sources(manifest)
        self.total = len(sources)
        self.missing = [source for source in sources if source["sha256"] not in found]
        self.partial = False
        self.status = "missing" if self.missing else "made"
        self.notes = []
        self.by_sound = set()


def build_pack(folder, manifest, found, ffmpeg, check=False, *, cache, n64_only):
    """Make one pack's recordings. Returns a Result."""
    result = Result(manifest, found)
    needed = [entry for entry in manifest["files"] if not installed(folder, entry)]
    copied = {copy["file"] for copy in manifest.get("copies", ())}
    cached = {
        entry["file"] for entry in needed if entry["file"] in copied and installed(cache, entry)
    }
    if n64_only:
        needed = [entry for entry in needed if entry["file"] not in cached]
    if not needed:
        result.status, result.missing = "present", []
        return result
    # A recording whose files are all in place is not missing.
    still = {entry["source"]["sha256"] for entry in needed if entry["file"] not in cached}
    result.missing = [source for source in result.missing if source["sha256"] in still]
    result.partial = bool(manifest.get("partial")) and len(result.missing) < result.total
    result.status = "made" if not result.missing else "partial" if result.partial else "missing"
    if n64_only or result.status == "missing":
        # Even one declared file makes the desktop pack count as installed.
        folder = cache
        needed = [entry for entry in needed if entry["file"] in copied - cached]
    needed = [
        entry for entry in needed if entry["file"] in cached or entry["source"]["sha256"] in found
    ]
    if check and needed and result.status != "missing":
        result.status = "ready"
    if check or not needed:
        return result
    verified_outputs = {}
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".pack-", dir=folder) as temporary:
        staging = Path(temporary)
        for number, entry in enumerate(needed):
            output = staging / f"output-{number}.wav"
            if entry["file"] in cached:
                shutil.copyfile(cache / entry["file"], output)
                verified_outputs[entry["file"]] = sha256_file(output)
                continue
            source = found[entry["source"]["sha256"]]
            args = conversion_args(ffmpeg, source, entry, staging, number)
            subprocess.run(
                [
                    ffmpeg,
                    "-hide_banner",
                    "-loglevel",
                    "error",
                    *args,
                    *manifest["conversion"],
                    str(output),
                ],
                check=True,
                capture_output=True,
            )
            if isinstance(source, JoinedSource) or source.offset is not None:
                result.notes.append(check_by_sound(manifest, entry, source, output))
                verified_outputs[entry["file"]] = sha256_file(output)
                continue
            data = output.read_bytes()
            samples = wav_samples(data)
            if sha256_bytes(samples) != entry["pcm_sha256"] or len(samples) // 2 != entry["frames"]:
                raise PackError(
                    f"{manifest['pack']}: {entry['file']} made from {source.label} does not "
                    "have the expected samples. The reference files were made with FFmpeg 8.0."
                )
            digest = sha256_bytes(data)
            if digest != entry["sha256"]:
                verified_outputs[entry["file"]] = digest
                result.notes.append(
                    f"{entry['file']}: same samples, different WAV header "
                    "(another FFmpeg version names itself in the header)"
                )
        for number, entry in enumerate(needed):
            target = folder / entry["file"]
            target.parent.mkdir(parents=True, exist_ok=True)
            (staging / f"output-{number}.wav").replace(target)
    kept = {
        name: digest
        for name, digest in receipt(folder).items()
        if name not in {entry["file"] for entry in needed}
    }
    kept.update(verified_outputs)
    if kept:
        (folder / RECEIPT).write_text(json.dumps(kept, indent=2, sort_keys=True) + "\n")
    elif (folder / RECEIPT).exists():
        (folder / RECEIPT).unlink()
    return result


def build(folders, content_root=CONTENT, check=False, *, n64_only=False):
    """Make every pack whose recordings are in folders. Returns [Result]."""
    manifests = load_manifests(content_root, n64_only=n64_only)
    folders = [f for f in [*folders, COMMITTED_SOURCES] if f.is_dir()]
    candidates = []
    found = scan(folders, wanted_sources(manifests), candidates)
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None and not check:
        raise PackError("FFmpeg is required to make the packs.")
    fingerprints = load_fingerprints(manifests)
    results = []
    with tempfile.TemporaryDirectory(prefix="ki-packs-") as extracted:
        unfound = {
            digest: reference
            for digest, reference in fingerprints.items()
            if digest not in found and any(needs(folder, m, digest) for folder, m in manifests)
        }
        if unfound and ffmpeg is not None:
            found.update(find_by_sound(folders, unfound, Path(extracted)))
        if ffmpeg and candidates:
            match_voices(manifests, candidates, found, ffmpeg)
        for folder, manifest in manifests:
            cache = content_root.parent / "build/cartridge" / folder.relative_to(content_root)
            result = build_pack(
                folder, manifest, found, ffmpeg, check, cache=cache, n64_only=n64_only
            )
            result.by_sound = {
                d for d in fingerprints if d in {s["sha256"] for s in result.missing}
            }
            if manifest.get("copies"):
                copy_outputs(folder, cache, manifest, content_root.parent, result, found, check)
            results.append(result)
    return results


def needs(folder, manifest, digest):
    """Whether a pack still needs a file made from the recording digest."""
    return any(
        entry["source"]["sha256"] == digest and not installed(folder, entry)
        for entry in manifest["files"]
    )


def copy_outputs(folder, cache, manifest, root, result, found, check):
    """Copy pack files that another build reads from its own folder.

    The N64 build may not read content/packs, so it takes its two announcer
    calls from assets/generated/audio.
    """
    entries = {entry["file"]: entry for entry in manifest["files"]}
    for copy in manifest["copies"]:
        entry = entries[copy["file"]]
        source = next((path for path in (folder, cache) if installed(path, entry)), None)
        if source is None:
            if check and entry["source"]["sha256"] in found:
                result.notes.append(f"can make {copy['to']}")
            else:
                result.notes.append(f"{copy['to']} unavailable from pack")
            continue
        if check:
            result.notes.append(f"{copy['file']} in place")
            continue
        data = (source / copy["file"]).read_bytes()
        target = root / copy["to"]
        if target.is_file() and target.read_bytes() == data:
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        staged = target.with_name(f".{target.name}.tmp")
        staged.write_bytes(data)
        staged.replace(target)
        result.notes.append(f"copied {copy['file']} to {copy['to']}")


def describe(source, by_sound=False):
    text = f"{source['name']} ({source['product']}"
    if "album_tracks" in source:
        tracks = " + ".join(source["album_tracks"])
        return f"{text}, combined edit or both original tracks, {tracks})"
    if "album_track" in source:
        text += f", cut from {source['album_track']!r}"
    if by_sound:
        return text + "; any rip of the track, in any format)"
    return text + f"), SHA-256 {source['sha256']}"


def report(results, where, out=sys.stdout):
    """Print one summary per pack. where names the folders searched."""
    for result in results:
        found = result.total - len(result.missing)
        if result.status == "present":
            print(f"{result.pack}: in place", file=out)
        elif result.status == "missing":
            print(
                f"{result.pack}: found {found} of {result.total} files in {where}; "
                f"not made, so {result.fallback}. Missing:",
                file=out,
            )
        elif result.missing:
            verb = "can be made" if result.status == "ready" else "made"
            print(
                f"{result.pack}: found {found} of {result.total} files in {where}; {verb} "
                f"without the rest, and where they would play, {result.fallback}. Missing:",
                file=out,
            )
        else:
            verb = "made" if result.status == "made" else "can be made"
            print(
                f"{result.pack}: found {found} of {result.total} files in {where}; {verb}", file=out
            )
        for source in result.missing:
            print(f"  {describe(source, source['sha256'] in result.by_sound)}", file=out)
        for note in result.notes:
            print(f"  note: {note}", file=out)


def list_sources(content_root=CONTENT, out=sys.stdout):
    for _, manifest in load_manifests(content_root):
        print(f"{manifest['pack']}:", file=out)
        for key, text in manifest["products"].items():
            print(f"  {key}: {text}", file=out)
        for source in unique_sources(manifest):
            alternative = ""
            if "album_tracks" in source:
                alternative = " or " + " + ".join(source["album_tracks"])
            print(
                f"    {source['sha256']}  {source['product']}  {source['name']}{alternative}",
                file=out,
            )


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--source",
        type=Path,
        action="append",
        help="a folder of recordings (default: the folders under sources/)",
    )
    parser.add_argument("--list", action="store_true", help="print the recordings each pack needs")
    parser.add_argument("--check", action="store_true", help="only report what was found")
    parser.add_argument("--content-root", type=Path, default=CONTENT)
    args = parser.parse_args()
    if args.list:
        list_sources(args.content_root)
        return
    folders = [f.expanduser().resolve() for f in args.source or SOURCE_FOLDERS.values()]
    for folder in args.source or ():
        if not folder.is_dir():
            parser.error(f"--source must be a folder: {folder}")
    where = ", ".join(
        str(f.relative_to(ROOT)) + "/" if f.is_relative_to(ROOT) else str(f) for f in folders
    )
    try:
        results = build(folders, args.content_root.resolve(), args.check)
    except PackError as error:
        sys.exit(f"build_packs: {error}")
    report(results, where)
    if any(result.status == "missing" for result in results):
        sys.exit(1)


if __name__ == "__main__":
    main()
