#!/usr/bin/env python3
"""Actual94x two-twiddle transform/map controls with ASan/UBSan; no N64/Ares.

C++20 defines modulo signed-left-shift semantics used by the inspected target
sll/dsll arithmetic. Production remains gnu++17/O2; no sanitizer exclusions.
Full PCM, native owner, device continuity and whole-fight gains are separate.
"""

import argparse, hashlib, json, re, shutil, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
EXPECTED = dict(
    passed=1,
    scalar_tuples=524288,
    scalar_values=1048576,
    full_states=3775,
    state_bytes=1632,
    frame_words=512,
    pcm_words=240,
    overlap_words=16,
    untouched_upper_words=254,
    shifts=9,
    chained=256,
    specialized_per_transform=126,
    fnv=0xF804EC5A,
)


def identity(p):
    return dict(bytes=p.stat().st_size, sha256=hashlib.sha256(p.read_bytes()).hexdigest())


def method(text, start):
    at = text.index(start)
    b = text.index("{", at)
    depth = 1
    end = b + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[at:end]


def generate(S, H):
    (H / "fixture.h").write_text("""#pragma once
 #include "DCSDecoderNative.h"
 #include <cassert>
 #include <cstdio>
 #include <cstring>
 struct Ops: DCSDecoderNative {public:
  using DCSDecoderNative::SIGNED;using DCSDecoderNative::SaturateInt16;
  using DCSDecoderNative::MulSS;using DCSDecoderNative::MulSU;
  using DCSDecoderNative::MultiplyRoundAdd;using DCSDecoderNative::MultiplyRoundSub;
  using DCSDecoderNative::RoundMultiplyResult;
 };
 struct State {uint64_t before[2];uint16_t frameBuffer[512];uint64_t middle[2];uint16_t outputBuffer[240];uint64_t middle2[2];uint16_t overlapBuffer[16];uint64_t after[2];uint8_t unrelated[32];};
 extern "C" void old_run(State*,int);
 extern "C" void new_run(State*,int);
 extern "C" void old_map(unsigned,uint16_t,uint16_t,int32_t*,int32_t*);
 extern "C" void new_map(unsigned,uint16_t,uint16_t,int32_t*,int32_t*);
 """)
    consts = "\n".join(
        re.search(
            r"(?:const static|static const) (?:uint16_t|int) " + name + r"\[\]\s*=\s*\{.*?\};",
            S,
            re.S,
        )[0]
        for name in ["overlapCoefficients", "bitRev9", "ifftCoefficients"]
    )
    helpers = []
    for signature in [
        "uint16_t DCSDecoderNative::RoundMultiplyResult(uint64_t &mr, int32_t prod)",
        "uint16_t DCSDecoderNative::MultiplyRoundAdd(uint64_t &mr, uint16_t a, uint16_t b)",
        "uint16_t DCSDecoderNative::MultiplyRoundSub(uint64_t &mr, uint16_t a, uint16_t b)",
        "uint16_t DCSDecoderNative::MulSS(uint16_t a, uint16_t b)",
        "uint16_t DCSDecoderNative::MulSS(uint64_t &mr, uint16_t a, uint16_t b)",
        "uint16_t DCSDecoderNative::MulSU(uint64_t &mr, uint16_t a, uint16_t b)",
    ]:
        helpers.append(method(S, signature))
    (H / "helpers.cpp").write_text('#include "fixture.h"\n' + "\n".join(helpers) + "\n")
    macros = (
        "\n".join(
            "#define " + name + " Ops::" + name
            for name in [
                "SIGNED",
                "SaturateInt16",
                "MulSS",
                "MulSU",
                "MultiplyRoundSub",
                "MultiplyRoundAdd",
                "RoundMultiplyResult",
            ]
        )
        + "\n"
    )
    for lane, text, flag in [("old", S, 0), ("new", S, 1)]:
        body = method(text, "void DCSDecoderNative::DecoderImpl94x::TransformFrame(int volShift)")
        body = body.replace(
            "void DCSDecoderNative::DecoderImpl94x::TransformFrame(int volShift)",
            f'extern "C" void {lane}_run(State *decoder,int volShift)',
        )
        (H / f"{lane}.cpp").write_text(
            f'#define KI_DCS_FFT_TRIVIAL {flag}\n#include "fixture.h"\n'
            + consts
            + "\n"
            + macros
            + body
            + "\n"
        )
    generic = method(S, "void DCSDecoderNative::DecoderImpl94x::TransformFrame(int volShift)")
    at = generic.index("                // real part of a*exp(theta)")
    end = generic.index("                // real/imaginary u = *p0", at)
    old = (
        'extern "C" void old_map(unsigned partitionNum,uint16_t aReal,uint16_t aImag,int32_t *real,int32_t *imag){\nconst uint16_t cSin=partitionNum?0x8000:0,cCos=partitionNum?0:0x8000;\n'
        + generic[at:end]
        + "*real=tReal;*imag=tImag;}\n"
    )
    # Extract candidate's exact trivial tReal/tImag declarations, not a rewritten FFT.
    maps = []
    for index in [0, 1]:
        marker = "                // Exact coefficient pair (sin,cos)=" + (
            "(0,-32768)." if index == 0 else "(-32768,0)."
        )
        at = S.index(marker)
        end = S.index("                // real/imaginary u = *p0", at)
        maps.append(S[at:end])
    new = 'extern "C" void new_map(unsigned partitionNum,uint16_t aReal,uint16_t aImag,int32_t *real,int32_t *imag){\n'
    for i, fragment in enumerate(maps):
        new += (
            ("if(partitionNum==0){\n" if i == 0 else "else{\n")
            + fragment
            + "*real=tReal;*imag=tImag;}\n"
        )
    new += "}\n"
    (H / "maps.cpp").write_text('#include "fixture.h"\n' + macros + old + new)
    (H / "controls.cpp").write_text(
        '#include "fixture.h"\nstatic uint32_t rng=0x4b495446;static unsigned states,scalar;static uint32_t fnv=2166136261u;\nstatic uint32_t random32(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}\nstatic void hash(const void*v,size_t n){const uint8_t*p=(const uint8_t*)v;while(n--)fnv=(fnv^*p++)*16777619u;}\nstatic void check_state(const State&initial,int shift){State a=initial,b=initial;old_run(&a,shift);new_run(&b,shift);assert(!std::memcmp(&a,&b,sizeof a));assert(!std::memcmp(a.before,initial.before,sizeof a.before));assert(!std::memcmp(a.middle,initial.middle,sizeof a.middle));assert(!std::memcmp(a.middle2,initial.middle2,sizeof a.middle2));assert(!std::memcmp(a.after,initial.after,sizeof a.after));assert(!std::memcmp(a.unrelated,initial.unrelated,sizeof a.unrelated));assert(!std::memcmp(a.frameBuffer+258,initial.frameBuffer+258,(512-258)*2));hash(&b,sizeof b);++states;}\nstatic void initialize(State&s,unsigned pattern){std::memset(&s,0xa5,sizeof s);for(unsigned i=0;i<512;++i){switch(pattern){case 0:s.frameBuffer[i]=0;break;case 1:s.frameBuffer[i]=0x8000;break;case 2:s.frameBuffer[i]=0x7fff;break;case 3:s.frameBuffer[i]=i&1?0x8000:0x7fff;break;case 4:s.frameBuffer[i]=(uint16_t)(i*257);break;default:s.frameBuffer[i]=(uint16_t)random32();break;}}for(auto&v:s.outputBuffer)v=(uint16_t)random32();for(auto&v:s.overlapBuffer)v=pattern==0?0:(uint16_t)random32();}\nint main(){for(unsigned bits=0;bits<65536;++bits)for(unsigned p=0;p<2;++p)for(unsigned pattern=0;pattern<4;++pattern){uint16_t a=(uint16_t)bits,b=pattern==0?0:pattern==1?a:pattern==2?(uint16_t)~a:(uint16_t)(a*73u);int32_t ar,ai,br,bi;old_map(p,a,b,&ar,&ai);new_map(p,a,b,&br,&bi);assert(ar==br&&ai==bi);hash(&br,sizeof br);hash(&bi,sizeof bi);++scalar;}\n for(unsigned pattern=0;pattern<133;++pattern){State s;initialize(s,pattern);for(int shift=0;shift<9;++shift)check_state(s,shift);}\n for(unsigned impulse=0;impulse<258;++impulse){State s;initialize(s,0);s.frameBuffer[impulse]=impulse&1?0x8000:0x7fff;for(int shift=0;shift<9;++shift)check_state(s,shift);}\n State a,b;initialize(a,5);b=a;for(unsigned n=0;n<256;++n){for(unsigned i=0;i<258;++i)a.frameBuffer[i]=b.frameBuffer[i]=(uint16_t)random32();old_run(&a,n%9);new_run(&b,n%9);assert(!std::memcmp(&a,&b,sizeof a));hash(&b,sizeof b);++states;}\n assert(scalar==524288&&states==3775);std::printf("TWIDDLE_HOST passed=1 scalar_tuples=%u scalar_values=%u full_states=%u state_bytes=%u frame_words=512 pcm_words=240 overlap_words=16 untouched_upper_words=254 shifts=9 chained=256 specialized_per_transform=126 fnv=%08x\\n",scalar,scalar*2,states,(unsigned)sizeof(State),fnv);\n}\n'
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output", type=Path, required=True, help="Fresh directory; relative to project root"
    )
    parser.add_argument(
        "--source", type=Path, help="Guarded source; defaults to canonical after adoption"
    )
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--cxx", default="clang++")
    args = parser.parse_args()
    root = args.root.resolve()
    out = (root / args.output).resolve()
    assert not out.exists(), f"Refusing to overwrite {out}"
    source = (args.source or root / "third_party/dcs/DCSDecoderNative.cpp").resolve()
    text = source.read_text()
    assert text.count("#if defined(KI_DCS_FFT_TRIVIAL) && KI_DCS_FFT_TRIVIAL") == 1, (
        "Expected adopted guarded94x source; use --source for a private candidate"
    )
    assert "if (partitionNum == 0)" in text and "else if (partitionNum == 1)" in text
    table = re.search(r"static const uint16_t ifftCoefficients\[\]\s*=\s*\{(.*?)\};", text, re.S)
    values = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", table[1])]
    assert len(values) == 256 and [values[i] for i in [0, 1, 128, 129]] == [0, 0x8000, 0x8000, 0]
    decoder = root / "third_party/dcs"
    inputs = [
        source,
        decoder / "DCSDecoderNative.h",
        decoder / "DCSDecoder.h",
        decoder / "PlatformSpecific.h",
        Path(__file__).resolve(),
    ]
    before = {str(p): identity(p) for p in inputs}
    compiler = shutil.which(args.cxx)
    assert compiler
    out.mkdir(parents=True)
    generate(text, out)
    command = [
        compiler,
        "-std=c++20",
        "-O2",
        "-g",
        "-fno-fast-math",
        "-frounding-math",
        "-ffp-contract=off",
        "-Wall",
        "-Wextra",
        "-Wno-unused-parameter",
        "-fno-omit-frame-pointer",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=undefined",
        "-I" + str(decoder),
        *[str(out / p) for p in ["controls.cpp", "old.cpp", "new.cpp", "maps.cpp", "helpers.cpp"]],
        "-o",
        str(out / "check"),
    ]
    (out / "command.json").write_text(json.dumps(command, indent=2) + "\n")
    with (out / "build.log").open("w") as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
    with (out / "check.log").open("w") as log:
        subprocess.run([str(out / "check")], stdout=log, stderr=subprocess.STDOUT, check=True)
    log = (out / "check.log").read_text()
    rows = re.findall(r"^TWIDDLE_HOST (.+)$", log, re.M)
    assert len(rows) == 1, log
    fields = {k: int(v, 16 if k == "fnv" else 10) for k, v in re.findall(r"(\w+)=(\S+)", rows[0])}
    assert fields == EXPECTED, (fields, EXPECTED)
    assert not re.search(r"Sanitizer|runtime error:|ASSERTION|Assertion failed", log)
    assert before == {str(p): identity(p) for p in inputs}, "Input changed during check"
    receipt = dict(
        passed=True,
        scope=__doc__,
        controls=fields,
        source_relation="Actual complete guarded94x transform compiled with flags0/1; actual MAC helpers/table bytes/general-map fragment and specialized declarations. No substitute FFT.",
        sanitizers=["address", "undefined"],
        sanitizer_exclusions=[],
        sources=before,
        command=command,
        compiler_version=subprocess.check_output([compiler, "--version"], text=True),
        compiler_identity=identity(Path(compiler)),
        outputs={str(p): identity(p) for p in sorted(out.iterdir()) if p.is_file()},
        native_pcm=False,
        whole_fight=False,
        physical_device=False,
    )
    (out / "acceptance.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(
        json.dumps(
            dict(passed=True, controls=fields, acceptance=str(out / "acceptance.json")), indent=2
        )
    )


if __name__ == "__main__":
    main()
