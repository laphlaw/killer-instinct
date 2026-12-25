#!/usr/bin/env python3
"""Test poisoned scratch masks and audit integrated logPCM lazy-clear coverage."""

import argparse
import json
import subprocess
from pathlib import Path

from build_background_unpack_trial import ident
from check_cumulative_stack_benchmark import rows

HOST = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "logpcm_lazy_clear.h"
static uint32_t seed=0x58981182;
static unsigned next(){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
int main(){
    unsigned cases=0;
    for(unsigned enabled=0;enabled<2;++enabled)for(unsigned eligible=0;eligible<2;++eligible){
        uint16_t lazy[514],reference[514];
        for(auto &v:lazy)v=0xa55a;
        for(unsigned pass=0;pass<4;++pass)for(unsigned mask=0;mask<256;++mask){
            lazy[0]=reference[0]=0x1357;lazy[513]=reference[513]=0x2468;
            memset(reference+1,0,1024);
            bool needed=enabled&&eligible;
            unsigned clears=0;
            uint16_t previous[512];memcpy(previous,lazy+1,sizeof previous);
            if(!needed)memset(lazy+1,0,1024);
            for(unsigned ch=0;ch<8;++ch)if(mask&(1u<<ch)){
                clears+=logpcm_clear_if_needed(lazy+1,1024,&needed);
                // Every native contribution accumulates into existing scratch.
                // A late or repeated clear loses earlier-channel information.
                for(unsigned i=1;i<=512;++i){
                    uint16_t contribution=(uint16_t)next();
                    reference[i]=(uint16_t)(reference[i]+contribution);
                    lazy[i]=(uint16_t)(lazy[i]+contribution);
                }
            }
            if(mask||!enabled||!eligible){
                assert(!needed&&!memcmp(lazy,reference,sizeof lazy));
                assert(clears==unsigned(enabled&&eligible&&mask));
            }else{
                assert(needed&&clears==0&&!memcmp(previous,lazy+1,sizeof previous));
                assert(lazy[0]==0x1357&&lazy[513]==0x2468);
            }
            ++cases;
        }
    }
    printf("{\"passed\":true,\"cases\":%u,\"native_voice_masks\":256,\"bytes_per_frame\":1024,\"guards_and_history\":true}\n",cases);
}
"""


def host(module, out):
    assert not out.exists()
    out.mkdir(parents=True)
    header = module / "logpcm_lazy_clear.h"
    pin = ident(header)
    source = out / "check.cpp"
    source.write_text(HOST)
    command = [
        "c++",
        "-std=c++20",
        "-O2",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-I" + str(module),
        str(source),
        "-o",
        str(out / "check"),
    ]
    subprocess.run(command, check=True)
    result = json.loads(subprocess.check_output([str(out / "check")], text=True))
    assert result["passed"] and result["cases"] == 4096 and ident(header) == pin
    result.update(
        sources={
            str(header): pin,
            str(source): ident(source),
            str(Path(__file__)): ident(Path(__file__)),
        },
        limits="Actual clear helper with poisoned scratch, all native-channel masks, repeated windows and eager/deferred cases. Integrated decoder/fallback equivalence requires the separate native-probe combo pair.",
    )
    (out / "acceptance.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


def capture(prepared, acceptance, log):
    meta = json.loads((prepared / "build.json").read_text())
    gate = json.loads(acceptance.read_text())
    assert (
        gate["passed"]
        and gate["ROM"] == ident(prepared / "ki-perf.z64")
        and gate["log"] == ident(log)
    )
    mode = meta["audio_runtime"]["logpcm_lazy_clear"]
    assert mode in (0, 1)
    text = log.read_text().split("CB_AUDIO_BEGIN ", 1)[1].split("CB_COMPLETE ", 1)[0]
    rr = rows(text, "LOGPCM_LAZY_CLEAR")
    vv = rows(text, "VADPCM")
    dd = rows(text, "VADPCM_DIRECT")
    assert len(rr) == len(vv) == len(dd) >= 2 and rr[0]["tick"] == "0" and rr[-1]["tick"] == "600"
    for r, v, d in zip(rr, vv, dd):
        assert (r["frame"], r["tick"]) == (v["frame"], v["tick"]) == (d["frame"], d["tick"])
        assert int(r["enabled"]) == mode
        assert int(r["windows"]) == sum(int(r[k]) for k in ("elided", "native_clears", "eager"))
    delta = {
        k: int(rr[-1][k]) - int(rr[0][k]) for k in ("windows", "elided", "native_clears", "eager")
    }
    assert all(v >= 0 for v in delta.values()) and delta["windows"] > 0
    windows = int(vv[-1]["windows"]) - int(vv[0]["windows"])
    direct = int(dd[-1]["direct_windows"]) - int(dd[0]["direct_windows"])
    assert delta["windows"] == windows
    if mode:
        assert delta["eager"] == 0 and delta["elided"] == direct
        assert delta["native_clears"] == windows - direct
    else:
        assert delta["eager"] == windows and delta["elided"] == delta["native_clears"] == 0
    probe = meta["audio_runtime"].get("native_probe_key")
    if probe:
        assert probe == "57f1c6" and meta["audio_quality"]["native_fallback_probe"] == probe
        pp = rows(text, "LOGPCM_NATIVE_PROBE")
        assert len(pp) == len(rr)
        assert all(p["key"] == probe and p["fixed_at_boot"] == "1" for p in pp)
        assert all((p["tick"], p["frame"]) == (r["tick"], r["frame"]) for p, r in zip(pp, rr))
        frames = int(pp[-1]["frames"]) - int(pp[0]["frames"])
        assert frames > 0
        assert int(vv[-1]["fallback_frames"]) - int(vv[0]["fallback_frames"]) == frames
        assert 0 < windows - direct <= frames
        if mode:
            assert delta["native_clears"] > 0 and delta["elided"] > 0
    else:
        assert windows == direct
    return dict(
        passed=True,
        enabled=mode,
        delta=delta,
        native_probe=probe,
        acceptance=dict(path=str(acceptance), **ident(acceptance)),
        limits="Bounded integrated scratch-clear counts; exact output/gameplay must also match the same-quality control. No exclusive CPU timing or whole-game claim.",
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--module", type=Path)
    p.add_argument("--prepared", type=Path)
    p.add_argument("--acceptance", type=Path)
    p.add_argument("--log", type=Path)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    if a.module:
        assert not any((a.prepared, a.acceptance, a.log))
        result = host(a.module.resolve(), a.output.resolve())
    else:
        assert all((a.prepared, a.acceptance, a.log)) and not a.output.exists()
        result = capture(a.prepared.resolve(), a.acceptance.resolve(), a.log.resolve())
        a.output.parent.mkdir(parents=True, exist_ok=True)
        a.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
