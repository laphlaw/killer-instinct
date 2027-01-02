"""Compare a captured N64 session against a verified desktop Castle trace."""

from pathlib import Path
import re
import sys


def check(n64, desktop):
    text = desktop.read_text()
    assert "progression=0 operator=2 level=13 " in text
    assert "stage=1 human=0 cpu=2 " in text
    assert "ARCADE_AI STOP" not in text
    decisions = re.findall(
        r"ARCADE_AI TICK tick=(\d+) .*?cpu_raw=(\w+) human_raw=(\w+) BF=\w+/(\w+)/", text
    )
    clocks = [
        line.split()
        for line in text.splitlines()
        if line.startswith(("CASTLE_READY ", "CASTLE_ACTIVE "))
    ]
    log = n64.read_text()
    assert "BOUT_STOP" not in log and "CASTLE_START" in log
    assert "HUD_MATCH cases=113 bytes=153600" in log
    assert re.search(r"CASTLE_COPY bytes=\d+ aligned=2 rejected=4", log)
    assert re.search(r"CASTLE_POSE checked=[1-9]\d*", log)
    assert "CASTLE_COST end=817 " in log
    assert not re.search(r"(?:combat_error[12]|effects_error)=[1-9]", log)
    rows = [line.split() for line in log.splitlines() if line.startswith("BOUT ")]
    assert len(rows) == 818, len(rows)
    for tick, row in enumerate(rows):
        _, t, frame, entry, end, gate, other, rng, controls, queued = row
        tag, when, *fields = clocks[tick]
        assert tick == int(t) == int(when)
        if tick < 80:
            assert tag == "CASTLE_READY"
            actual = [frame, gate, rng]
        else:
            assert tag == "CASTLE_ACTIVE"
            actual = [frame, entry, end, gate, other, rng]
            at, cpu, human, action = decisions[tick - 80]
            assert tick == int(at) and int(action, 16) == int(queued, 16), (tick, row)
            assert (
                bytes.fromhex(controls) == bytes.fromhex(human)[::-1] + bytes.fromhex(cpu)[::-1]
            ), (tick, row)
        assert [int(x, 16) for x in actual] == [int(x, 16) for x in fields], (tick, row, fields)
    print("80 READY, 738 decisions, 818 frame clocks, gates and RNG states match")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Enable assertions")
    check(*map(Path, sys.argv[1:]))
