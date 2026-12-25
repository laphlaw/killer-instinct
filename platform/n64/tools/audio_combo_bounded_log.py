#!/usr/bin/env python3
"""Transform private combo main into bounded typed frame capture; no runtime launch."""

import argparse
import json
import re
from pathlib import Path

CAPACITY = 768


def once(source, old, new):
    assert source.count(old) == 1, (old, source.count(old))
    return source.replace(old, new)


def transform(source: str) -> str:
    assert "cbl_capture" not in source, "Already bounded"
    # The established CB_FRAME statement is one line and every conversion is %u.
    lines = [line for line in source.splitlines() if 'debugf("CB_FRAME ' in line]
    assert len(lines) == 1
    line = lines[0]
    match = re.fullmatch(r'(\s*)debugf\(("CB_FRAME [^"\n]*"),(.*)\);', line)
    assert match, "Unexpected CB_FRAME statement shape"
    indent, fmt, args = match.groups()
    fields = re.findall(r"\b([a-zA-Z_][a-zA-Z_0-9]*)=%u", fmt)
    assert len(fields) == len(set(fields)) == 31
    assert re.findall(r"%(?:[^a-zA-Z]*[a-zA-Z])", fmt) == ["%u"] * len(fields)
    # Existing expressions stay in their original evaluation context, converted
    # once by the typed parameter boundary. No format parsing in the hot loop.
    capture = f"{indent}cbl_capture({args});"
    source = once(source, line, capture)
    params = ",".join("unsigned " + name for name in fields)
    values = ",".join(fields)
    formatted = ",".join("r->v[" + str(i) + "]" for i in range(len(fields)))
    helper = f"""
/* Private bounded observer. No allocation/formatting in frame capture. */
enum {{ CBL_CAPACITY={CAPACITY},CBL_FIELDS={len(fields)} }};
typedef struct {{unsigned v[CBL_FIELDS];}} CblFrame;
_Static_assert(sizeof(unsigned)==4,"Bounded telemetry requires32-bit unsigned");
static CblFrame cbl_frames[CBL_CAPACITY];
static unsigned cbl_count,cbl_active,cbl_flushed;
static void cbl_reset(void){{cbl_count=0;cbl_active=1;cbl_flushed=0;}}
static void cbl_capture({params}){{
    /* Tick600 completion occurs before its render; that render is excluded. */
    if(!cbl_active||cbl_flushed)return;
    assertf(cbl_count<CBL_CAPACITY,"Bounded CB_FRAME capacity exceeded count=%u capacity=%u",cbl_count,CBL_CAPACITY);
    CblFrame record={{{{{values}}}}};cbl_frames[cbl_count++]=record;
}}
static void cbl_flush(void){{
    assertf(cbl_active&&!cbl_flushed,"Bounded frame capture flushed twice or before epoch");
    cbl_flushed=1;
    debugf("CB_LOG_BUFFER capacity=%u count=%u fields=%u record_bytes=%u payload_bytes=%u used_bytes=%u metadata_bytes=%u dropped=0 completion_render_omitted=1 terminal_observer=1 audio_stopped=1 DAC_complete_claim=0 first_frame=%u last_frame=%u last_tick=%u\\n",CBL_CAPACITY,cbl_count,CBL_FIELDS,(unsigned)sizeof(CblFrame),(unsigned)sizeof cbl_frames,cbl_count*(unsigned)sizeof(CblFrame),(unsigned)(sizeof cbl_count+sizeof cbl_active+sizeof cbl_flushed),cbl_count?cbl_frames[0].v[0]:0,cbl_count?cbl_frames[cbl_count-1].v[0]:0,cbl_count?cbl_frames[cbl_count-1].v[1]:0);
    for(unsigned i=0;i<cbl_count;++i){{const CblFrame *r=&cbl_frames[i];debugf({fmt},{formatted});}}
}}
"""
    source = once(
        source, "static unsigned cb_last_hits,", helper + "\nstatic unsigned cb_last_hits,"
    )
    source = once(source, 'debugf("CB_AUDIO_BEGIN ', 'cbl_reset();debugf("CB_AUDIO_BEGIN ')
    # Tick600 is inside the simulation batch, before any current-frame render
    # recording. Fence the prior submitted frame, stop generation/device audio,
    # then dump and enter a terminal observer. No stopped decoder can be ticked.
    complete = re.findall(r'debugf\("CB_COMPLETE [^"\n]*",[^;\n]*\);', source)
    assert len(complete) == 1, "Unexpected completion statement shape"
    terminal = (
        "rdpq_sync_full(NULL,NULL);rspq_wait();ki_n64_audio_policy_stop();audio_enabled=false;"
        'debugf("CB_DIAGNOSTIC_STOP tick=600 generated_epoch_end=600 audio_stopped=1 terminal_observer=1 DAC_complete_claim=0\\n");'
        "cbl_flush();" + complete[0] + "for(;;){ki_n64_sc64_reload_poll();}"
    )
    source = once(source, complete[0], terminal)
    # These are the only two high-rate diagnostic statements suppressed.
    # Keep any error-bearing diagnostics immediate, and restore ordinary logging
    # outside the epoch/tick bound. Sparse event/state/contact logs are untouched.
    gate = (
        "if(!(cbl_active&&(unsigned)sim.tick<=600)"
        "||game.combat.players[0].error||game.combat.players[1].error||game.effects.errors)"
    )
    for prefix in ("KI ", "KI_PERF "):
        source = once(source, 'debugf("' + prefix, gate + 'debugf("' + prefix)
    return source


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    assert not args.output.exists(), "Output already exists"
    result = transform(args.source.read_text())
    args.output.write_text(result)
    print(
        json.dumps(
            {
                "output": str(args.output),
                "capacity": CAPACITY,
                "fields": 31,
                "payload_bytes": CAPACITY * 31 * 4,
                "metadata_bytes": 12,
                "flush": "After audio/RDP/RSP stop at tick600, before CB_COMPLETE; terminal SC64 polling, completion render omitted; no DAC completion claim",
            }
        )
    )


if __name__ == "__main__":
    main()
