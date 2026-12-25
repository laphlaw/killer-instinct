#!/usr/bin/env python3
"""Exact scalar/packed/RSP mask checks; native compilation is not execution."""

from pathlib import Path
import argparse, json, subprocess, re
from build_baseline import ROOT as r, ident
from n64_sdk import N64_GCCPREFIX, N64_INST

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--output", type=Path, required=True)
p.add_argument("--native", action="store_true")
p.add_argument("--drop-writeback-control", action="store_true")
a = p.parse_args()
assert not a.drop_writeback_control or a.native
out = a.output.resolve()
out.mkdir(exist_ok=False, parents=True)
driver = r / "platform/n64/tests/render/frame-normalize-check.c"
source = r / "platform/n64/src/render/display/pitched_copy.c"
asm = r / "platform/n64/src/render/display/rsp_pitched_copy.S"
pins = {
    str(q): ident(q)
    for q in [
        Path(__file__),
        driver,
        source,
        asm,
        r / "platform/n64/src/render/display/pitched_copy.h",
        r / "platform/n64/src/render/display/frame_normalize.h",
        r / "platform/n64/src/arenas/layered/layered_validate.h",
    ]
}
cmd = [
    "xcrun",
    "clang",
    "-std=c11",
    "-O2",
    "-g",
    "-fsanitize=address,undefined",
    "-fno-sanitize-recover=all",
    "-I" + str(r),
    "-I" + str(r / "platform/n64"),
    str(driver),
    str(source),
    "-o",
    str(out / "check"),
]
subprocess.run(cmd, check=True)
q = subprocess.run([str(out / "check")], check=True, capture_output=True, text=True)
assert "cases=168 exact=1" in q.stdout
(out / "host.log").write_text(q.stdout)
(out / "host.json").write_text(
    json.dumps(
        dict(
            passed=True,
            result=q.stdout,
            inputs=pins,
            physical_hardware=False,
            limits="168host full-buffer scalar/packed comparisons including0/small/full counts, all16bit colors, eight alignments, fresh dirty writes and guards. Host calls the packed CPU fallback; native DMA execution is separate.",
        ),
        indent=2,
    )
    + "\n"
)
if a.native:
    s = source.read_text()
    if a.drop_writeback_control:
        needle = "data_cache_writeback_invalidate_all();\n        rspq_write(overlay_id, 2, src);"
        assert s.count(needle) == 1
        s = s.replace(
            needle,
            "/* Deliberately broken private control. */\n        rspq_write(overlay_id, 2, src);",
        )
    (out / "pitched_copy.c").write_text(s)
    recipe = (
        "BUILD_DIR := .\nSOURCE_DIR := "
        + str(asm.parent)
        + f"\nN64_INST := {N64_INST}\nN64_GCCPREFIX := {N64_GCCPREFIX}\nexport N64_INST N64_GCCPREFIX\ninclude $(N64_INST)/include/n64.mk\nN64_C_AND_CXX_FLAGS += -L$(N64_LIBDIR)\nN64_CFLAGS += -I"
        + str(source.parent)
        + " -I"
        + str(r)
        + " -I"
        + str(r / "platform/n64")
        + " -Wno-error=misleading-indentation\n.DEFAULT_GOAL := all\nall: ki-mask.z64\nki-mask.elf: check.o mask.o rsp_pitched_copy.o\ncheck.o: "
        + str(driver)
        + "\n\t$(N64_CC) $(N64_CFLAGS) -c $< -o $@\nmask.o: pitched_copy.c\n\t$(N64_CC) $(N64_CFLAGS) -c $< -o $@\n"
    )
    (out / "Makefile").write_text(recipe)
    with (out / "build.log").open("w") as log:
        subprocess.run(["gmake", "-j3"], cwd=out, check=True, stdout=log, stderr=subprocess.STDOUT)
    sizes = {}
    text = (out / "rsp_pitched_copy.map").read_text()
    for k in ["text", "data", "bss"]:
        sizes[k] = int(re.search(r"^\." + k + r"\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)", text, re.M)[1], 16)
    assert sizes["text"] <= 4096 and sizes["data"] + sizes["bss"] + 16 <= 4096
    (out / "build.json").write_text(
        json.dumps(
            dict(
                compiled=True,
                native_executed=False,
                negative_control=a.drop_writeback_control,
                ROM=ident(out / "ki-mask.z64"),
                RSP_sizes=sizes,
                inputs={
                    **pins,
                    str(out / "pitched_copy.c"): ident(out / "pitched_copy.c"),
                    str(out / "Makefile"): ident(out / "Makefile"),
                },
                limits="169target cases include uncached CPU fallback,169 full buffers/guards. Missing-writeback control must fail a mask comparison; compilation is not acceptance.",
            ),
            indent=2,
        )
        + "\n"
    )
assert all(ident(Path(q)) == v for q, v in pins.items())
print(q.stdout if not a.native else out / "ki-mask.z64")
