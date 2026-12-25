"""Render the original KI Fight On cue into console-endian PCM."""

from pathlib import Path
import ast
import subprocess
import sys


def pack_fight_on(root: Path, romfs: Path, work: Path) -> None:
    work.mkdir()
    source = work / "fight_on.cpp"
    probe = ast.parse((root / "tools/verify_audio_decoder.py").read_text())
    helper = next(
        ast.literal_eval(node.value)
        for node in probe.body
        if isinstance(node, ast.Assign)
        and any(isinstance(target, ast.Name) and target.id == "HELPER" for target in node.targets)
    )
    source.write_text(
        helper.replace("TRACK_COMMANDS", "1416")
        .replace("SCHEDULE", "{0,1416}")
        .replace("TOTAL_FRAMES", "76")
        .replace("Volume(255)", "Volume(210)")
    )
    decoder = root / "third_party/dcs"
    executable = work / "fight_on"
    subprocess.run(
        [
            "c++",
            "-O2",
            "-std=c++17",
            "-I" + str(decoder),
            str(source),
            str(decoder / "DCSDecoder.cpp"),
            str(decoder / "DCSDecoderNative.cpp"),
            "-o",
            str(executable),
        ],
        check=True,
    )
    pcm = work / "fight-on.pcm"
    subprocess.run(
        [str(executable), str(romfs / "audio"), str(pcm), str(work / "tracks.csv")], check=True
    )
    samples = pcm.read_bytes()
    assert len(samples) == 80534 and any(samples)
    if sys.byteorder == "little":
        swapped = bytearray(samples)
        swapped[::2], swapped[1::2] = samples[1::2], samples[::2]
        samples = swapped
    (romfs / "fight-on.pcm").write_bytes(samples + bytes(-len(samples) % 8))
