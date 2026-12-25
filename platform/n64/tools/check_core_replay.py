#!/usr/bin/env python3
"""Byte-exact canonical host/N64 states; optional two-port full-roster samples.

Default retains the original 2160-tick/37-state baseline. --roster adds 22 fresh
reset cases with each native character on either port, sampled at ticks0/30/60.
--gym includes that full set on Gym0 with the existing Mac stage assignment.
No expected state is ever imported into the running game. --host-only prepares
and validates the fixture without building a target ROM or starting an emulator.
"""

import argparse, hashlib, json, re, subprocess
from pathlib import Path
from ares import Ares, ROOT

QA = None  # ares.Ares reads ARES_QA


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--roster", action="store_true")
    parser.add_argument(
        "--gym", action="store_true", help="Gym0 current-core physics; implies --roster"
    )
    parser.add_argument("--variable", action="store_true", help="Ruins/Skull/Street37states each")
    parser.add_argument(
        "--fixed", action="store_true", help="Temple/Factory/Lava/Castle/Statue37states each"
    )
    parser.add_argument(
        "--catwalk", action="store_true", help="Catwalk15 baseline37states; no full-roster repeat"
    )
    parser.add_argument("--host-only", action="store_true")
    args = parser.parse_args()
    if args.variable and (args.fixed or args.gym or args.roster or args.catwalk):
        parser.error("--variable is a separate three-arena check")
    if args.fixed and (args.gym or args.roster or args.catwalk):
        parser.error("--fixed is a separate five-arena check")
    if args.catwalk and (args.gym or args.roster):
        parser.error("--catwalk is a separate baseline-stage check")
    if args.gym:
        args.roster = True
    out = ROOT / "build/n64/replay"
    out.mkdir(parents=True, exist_ok=True)
    prefix = (
        "n4-variable-core"
        if args.variable
        else "n4-fixed-core"
        if args.fixed
        else "n4-catwalk-core"
        if args.catwalk
        else "n4-gym-core"
        if args.gym
        else "n4-core-roster"
        if args.roster
        else "core-replay"
    )
    expected_checkpoints = (
        111 if args.variable else 185 if args.fixed else 103 if args.roster else 37
    )
    completion = (
        "CORE_VARIABLE_COMPLETE "
        if args.variable
        else "CORE_FIXED_COMPLETE "
        if args.fixed
        else "CORE_GYM_COMPLETE "
        if args.gym
        else "CORE_ROSTER_COMPLETE "
        if args.roster
        else "CORE_CHECK_COMPLETE "
    )
    manifest = ROOT / "core/sources.mk"
    replay_manifest = ROOT / "platform/n64/tests/replay.mk"
    source_list = subprocess.check_output(
        [
            "gmake",
            "-sf",
            str(manifest),
            "-f",
            str(replay_manifest),
            "ROOT=.",
            "list-replay-sources",
        ],
        cwd=ROOT,
        text=True,
    )
    sources = [ROOT / path for path in source_list.split()]
    driver = ROOT / "platform/n64/tests/runtime/core-replay.c"
    exe = out / (prefix + "-host")
    command = [
        "cc",
        "-std=gnu2x",
        "-O2",
        "-ffp-contract=off",
        "-I" + str(ROOT),
        str(driver),
        *map(str, sources),
        "-lm",
        "-o",
        str(exe),
    ]
    if args.roster:
        command.insert(1, "-DKI_CORE_ROSTER_CHECK")
    if args.gym:
        command.insert(1, "-DKI_CORE_GYM_CHECK")
    if args.catwalk:
        command.insert(1, "-DKI_CORE_CATWALK_CHECK")
    if args.variable:
        command.insert(1, "-DKI_CORE_VARIABLE_CHECK")
    if args.fixed:
        command.insert(1, "-DKI_CORE_FIXED_CHECK")
    pinned = [
        driver,
        manifest,
        replay_manifest,
        *sources,
        ROOT / "platform/n64/src/runtime/runtime.h",
        ROOT / "build/generated/combat_data.h",
        ROOT / "build/generated/command_data.h",
        ROOT / "build/generated/cpu_ai_data.h",
        ROOT / "assets/generated/hit-effects.bin",
    ]
    if args.roster or args.catwalk or args.fixed or args.variable:
        pinned.extend(
            [
                Path(__file__),
                ROOT / "platform/n64/Makefile",
                ROOT / "platform/n64/src/runtime/math_compat.c",
                ROOT / "platform/n64/src/runtime/math_compat.h",
            ]
        )
    source_pins = {str(p.relative_to(ROOT)): sha(p) for p in pinned}
    report = {
        "hardware": False,
        "scope": "Current shared-core input/state parity, not original arcade fidelity or render/performance acceptance",
        "host_command": command,
        "emulator": QA,
        "roster_mode": args.roster,
    }
    if args.variable:
        report.update(
            variable_mode=True,
            arenas=[4, 13, 2],
            scope="Current three-arena shared-core parity; no original arcade/render/audio acceptance",
        )
    if args.fixed:
        report.update(
            fixed_mode=True,
            arenas=[10, 12, 14, 1, 11],
            scope="Current five-arena shared-core parity; no original arcade/render/audio acceptance",
        )
    if args.catwalk:
        report.update(
            industrial_warehouse_mode=True,
            stage=15,
            scope="Current Catwalk15 shared-core parity; no original arcade or render acceptance",
        )
    if args.gym:
        report.update(
            boxing_gym_mode=True,
            stage=0,
            scope="Current Gym0 shared-core physics/input/state parity; not original arcade accuracy, rendering or full-game acceptance",
        )
    host_log = out / (prefix + "-host.log")
    expected = out / (prefix + "-expected.bin")
    with (out / (prefix + "-host-build.log")).open("w") as log:
        subprocess.run(command, check=True, stdout=log, stderr=log)
    with host_log.open("w") as log:
        subprocess.run(
            [str(exe), str(ROOT / "assets/generated/hit-effects.bin"), str(expected)],
            check=True,
            stdout=log,
        )

    def rows(lines):
        return [
            line
            for line in lines
            if line.startswith(
                (
                    "CORE_CHECK tick=",
                    "CORE_ROSTER_CHECK ",
                    "CORE_FIXED_CHECK ",
                    "CORE_VARIABLE_CHECK ",
                )
            )
        ]

    host_text = host_log.read_text()
    host = rows(host_text.splitlines())
    assert completion in host_text and len(host) == expected_checkpoints
    sizes = {int(re.search(r" bytes=(\d+)", line)[1]) for line in host}
    assert len(sizes) == 1
    size = sizes.pop()
    assert expected.stat().st_size == expected_checkpoints * size
    if args.fixed or args.variable:
        arenas = (4, 13, 2) if args.variable else (10, 12, 14, 1, 11)
        identities = [
            tuple(map(int, re.search(r"arena=(\d+) tick=(\d+)", line).groups())) for line in host
        ]
        assert identities == [(arena, tick) for arena in arenas for tick in range(0, 2161, 60)]
    if args.roster:
        roster = [line for line in host if line.startswith("CORE_ROSTER_CHECK ")]
        identities = [
            tuple(
                map(
                    int,
                    re.search(
                        r"scenario=(\d+) character=(\d+) slot=(\d+) tick=(\d+)", line
                    ).groups(),
                )
            )
            for line in roster
        ]
        assert identities == [
            (character * 2 + slot, character, slot, tick)
            for character in range(11)
            for slot in range(2)
            for tick in (0, 30, 60)
        ]
    if args.host_only:
        for path, want in source_pins.items():
            assert sha(ROOT / path) == want, path
        report.update(
            passed=True,
            scope="Host-only fixture generation/completeness; no N64 parity, original fidelity, rendering or performance acceptance",
            ticks=6480 if args.variable else 10800 if args.fixed else 3480 if args.roster else 2160,
            baseline_ticks=2160,
            roster_scenarios=22 if args.roster else 0,
            checkpoints=len(host),
            bytes_per_state=size,
            total_fixture_bytes=expected.stat().st_size,
            expected_sha256=sha(expected),
            host_log=str(host_log),
            source_sha256=source_pins,
        )
        destination = out / (prefix + "-host-acceptance.json")
        destination.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                {
                    "passed": True,
                    "host_only": True,
                    "checkpoints": len(host),
                    "fixture_bytes": expected.stat().st_size,
                    "report": str(destination),
                },
                indent=2,
            )
        )
        return
    target = (
        "core-variable-check"
        if args.variable
        else "core-fixed-check"
        if args.fixed
        else "core-catwalk-check"
        if args.catwalk
        else "core-gym-check"
        if args.gym
        else "core-roster-check"
        if args.roster
        else "core-check"
    )
    with (out / (prefix + "-n64-build.log")).open("w") as log:
        subprocess.run(
            ["gmake", "-f", "platform/n64/Makefile", "-j4", f"OUT={out}", target],
            cwd=ROOT,
            check=True,
            stdout=log,
            stderr=log,
        )
    rom = out / (
        "ki-core-variable-check.z64"
        if args.variable
        else "ki-core-fixed-check.z64"
        if args.fixed
        else "ki-core-catwalk-check.z64"
        if args.catwalk
        else "ki-core-gym-check.z64"
        if args.gym
        else "ki-core-roster-check.z64"
        if args.roster
        else "ki-core-check.z64"
    )
    report["rom_sha256"] = sha(rom)
    qa = Ares(str(rom), prefix, executable=QA)
    try:
        qa.wait(completion, timeout=60)
        actual = rows(qa.lines)
        assert actual == host, (actual[:2], host[:2])
        assert len(actual) == expected_checkpoints
        report.update(
            passed=True,
            ticks=6480 if args.variable else 10800 if args.fixed else 3480 if args.roster else 2160,
            checkpoints=len(actual),
            bytes_per_state=size,
            total_compared_bytes=expected_checkpoints * size,
            log=str(qa.log_path),
            host_log=str(host_log),
        )
        if args.roster:
            report.update(baseline_ticks=2160, roster_scenarios=22, expected_sha256=sha(expected))
    finally:
        qa.close()
        for path, want in source_pins.items():
            assert sha(ROOT / path) == want, path
        report["source_sha256"] = source_pins
        (out / (prefix + "-acceptance.json")).write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                k: v
                for k, v in report.items()
                if k in ("passed", "ticks", "checkpoints", "total_compared_bytes", "rom_sha256")
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main()
