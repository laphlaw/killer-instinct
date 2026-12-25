#!/usr/bin/env python3
"""Check original observed damage against native arithmetic over CP0 Count residues.
This conditions on original hit records/state. It does not claim native PRNG identity.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from verification_paths import verification_directory
import csv, hashlib, json, subprocess, tempfile
from arcade_inputs import REFERENCE_DIR
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAB = REFERENCE_DIR / "native-milestone3"
RAM = REFERENCE_DIR / "native-milestone/ram.bin"


def u(b, o, n=4, signed=False):
    return int.from_bytes(b[o : o + n], "little", signed=signed)


def main():
    ram = RAM.read_bytes()
    cases = []
    skipped = []
    for path in sorted((LAB / "hits").glob("*-actors.csv")) + sorted(
        (LAB / "damage").glob("*-actors.csv")
    ):
        p = int(path.name[1]) - 1
        v = 1 - p
        rows = [
            b"".join(int(z, 16).to_bytes(4, "little") for z in row[1:])
            for row in csv.reader(path.open())
        ]
        glob = path.with_name(path.name.replace("-actors.csv", "-globals.bin")).read_bytes()
        for t in range(1, len(rows)):
            if path.parent.name == "damage" and t == 40:
                continue  # explicit health seed, not a hit
            before = rows[t - 1]
            after = rows[t]
            damage = u(before, v * 256 + 0x54, 2) - u(after, v * 256 + 0x54, 2)
            if damage <= 0:
                continue
            a = before[p * 256 : (p + 1) * 256]
            b = before[v * 256 : (v + 1) * 256]
            bb = after[v * 256 : (v + 1) * 256]
            g = glob[t * 0x370 : (t + 1) * 0x370]
            ptr = u(g, 0xA4)
            off = ptr - 0x88000000
            if not (0x47400 <= off < 0x4C000 or 0x5EF00 <= off < 0x64600):
                skipped.append({"trial": path.stem, "tick": t, "record": hex(ptr)})
                continue
            d = ram[off : off + 32]
            context = [
                d[1],
                d[2],
                u(a, 0x54, 2),
                u(b, 0x54, 2),
                a[0x8F],
                b[0x8F],
                a[0xE4],
                u(g, 0xDC, 2),
                bb[0xDF] != 0,
                u(bb, 0xFA, 2, True),
                damage,
            ]
            cases.append(
                {
                    "trial": path.stem,
                    "tick": t,
                    "source": str(path),
                    "record": hex(ptr),
                    "damage_q8": damage,
                    "input": list(map(int, context)),
                }
            )
    with tempfile.TemporaryDirectory(prefix="ki-damage-") as tmp:
        c = Path(tmp) / "oracle.c"
        exe = Path(tmp) / "oracle"
        c.write_text("""#include "core/combat/damage.h"
#include <stdio.h>
int main(void){unsigned base,range,al,vl,as,vs,ad,scale,half,want;int threshold;
while(scanf("%u%u%u%u%u%u%u%u%u%d%u",&base,&range,&al,&vl,&as,&vs,&ad,&scale,&half,&threshold,&want)==11){
KiDamageContext c={al,vl,as,vs,ad,scale,half,threshold};unsigned count=0,lo=~0u,hi=0;
for(unsigned r=0;r<(range?range*256:1);++r){unsigned d=ki_damage_q8(base,range,r,&c);if(d==want)++count;if(d<lo)lo=d;if(d>hi)hi=d;}
printf("%u %u %u\\n",count,lo,hi);}}""")
        subprocess.run(
            ["cc", "-std=c11", "-O2", "-I" + str(ROOT), str(c), "-o", str(exe)], check=True
        )
        result = (
            subprocess.check_output(
                [str(exe)],
                input="".join(" ".join(map(str, c["input"])) + "\n" for c in cases).encode(),
            )
            .decode()
            .splitlines()
        )
    for c, line in zip(cases, result):
        count, lo, hi = map(int, line.split())
        c.update(matching_random_residues=count, minimum_q8=lo, maximum_q8=hi, passed=count > 0)
        del c["input"]
    report = {
        "scope": "Actual damage.h run against original MAME normal-hit damage; original context and table supplied, CP0 random residue enumerated. Verifies observed amounts are produced by recovered arithmetic, not that native PRNG reproduces original CPU timing. AI/boss/handicap and combo input paths excluded.",
        "source_ram": str(RAM),
        "source_sha256": hashlib.sha256(ram).hexdigest(),
        "cases": cases,
        "skipped": skipped,
        "passed": all(c["passed"] for c in cases) and bool(cases) and not skipped,
    }
    (verification_directory(ROOT) / "damage-verification.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(
        json.dumps(
            {
                "cases": len(cases),
                "skipped": skipped,
                "failed": [c for c in cases if not c["passed"]],
                "passed": report["passed"],
            },
            indent=2,
        )
    )
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
