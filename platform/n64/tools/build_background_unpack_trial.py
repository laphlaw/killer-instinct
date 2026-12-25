#!/usr/bin/env python3
"""Build-only exact 18-bit background reference unpacking trial; no emulator/device access."""

import argparse, hashlib, json, shlex, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def ident(p):
    return {"bytes": p.stat().st_size, "sha256": hashlib.sha256(p.read_bytes()).hexdigest()}


def kernel():
    lines = [
        "static unsigned bg_unpack18(const uint32_t *words,uint32_t *out,unsigned key_base) {",
        " unsigned invalid=0;",
        " for(unsigned group=0;group<300;++group,words+=9,out+=16) {",
    ]
    for i in range(16):
        w, b = divmod(i * 18, 32)
        if b <= 14:
            expr = f"(words[{w}] >> {14 - b}) & 0x3ffffu"
        else:
            expr = f"((words[{w}] << {b - 14}) | (words[{w + 1}] >> {46 - b})) & 0x3ffffu"
        lines += [
            "  { unsigned v=key_base+(" + expr + ");",
            f"    out[{i}]=v; invalid |= v+963u >= 614400u; }}",
        ]
    lines += [" }", " return invalid;", "}"]
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--parent", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    a = ap.parse_args()
    b = a.parent.resolve()
    o = a.output.resolve()
    assert o.is_relative_to(ROOT / "build")
    o.mkdir(parents=True, exist_ok=False)
    recipe = (b / "Makefile").read_text()
    objects = [
        (b / p).resolve()
        for p in shlex.split(
            next(l for l in recipe.splitlines() if l.startswith("ki-perf.elf:")).split(":", 1)[1]
        )
    ]
    old = next(p for p in objects if p.name == "stage.o")
    pins = {str(p): ident(p) for p in objects}
    d = old.with_suffix(".d")
    source = Path(d.read_text().replace("\\\n", " ").split(":", 1)[1].split()[0])
    s = source.read_text()
    start = s.index("        unsigned word=0,bit=0;")
    end = s.index("    }\n    stage->metrics.references_us", start)
    original = s[start:end]
    assert "for(int i=0;i<4800;++i)" in original
    s = (
        s[:start]
        + '        assertf(!bg_unpack18(words,stage->references,key_base),"Background block exceeds key bank");\n'
        + s[end:]
    )
    s = s.replace(
        "static void stage_decode(KiStage *stage,unsigned frame) {",
        kernel() + "\nstatic void stage_decode(KiStage *stage,unsigned frame) {",
    )
    (o / "stage.c").write_text(s)
    (o / "kernel.h").write_text(kernel())
    # Freeze only the stage compile recipe from its original build. Leave inherited objects untouched.
    oldrecipe = (old.parent / "Makefile").read_text()
    lines = oldrecipe.splitlines()
    ix = next(i for i, l in enumerate(lines) if l.startswith(str(old) + ":"))
    command = lines[ix + 1]
    assert command.startswith("\t") and "-c $<" in command
    target = str(o / "stage.o")
    recipe = recipe.replace(str(old), target).replace("OUT := " + str(b), "OUT := " + str(o))
    recipe += "\n" + target + ": " + str(o / "stage.c") + "\n" + command + "\n"
    (o / "Makefile").write_text(recipe)
    with (o / "build.log").open("w") as log:
        subprocess.run(
            ["make", "-j3", *[arg for q in objects for arg in ("-o", str(q))]],
            cwd=o,
            stdout=log,
            stderr=subprocess.STDOUT,
            check=True,
        )
    assert all(ident(Path(p)) == v for p, v in pins.items())
    (o / "build.json").write_text(
        json.dumps(
            {
                "build_only": True,
                "runtime_verified": False,
                "ROM": ident(o / "ki-perf.z64"),
                "parent_ROM": ident(b / "ki-perf.z64"),
                "source": ident(source),
                "inherited_objects_unchanged": True,
                "pins": pins,
            },
            indent=2,
        )
        + "\n"
    )
    print(o)


if __name__ == "__main__":
    main()
