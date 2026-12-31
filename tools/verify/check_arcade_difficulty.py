"""Compare recovered CPU inputs across operator settings in a headless desktop build."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def run(app, root, setting, active, cadence=90):
    # Selection, ladder skip, then a neutral loss or a forward + fierce kick probe.
    ticks = 1000 if active else 3000
    replay = root / "replay"
    trace = root / "ai"
    words = [0] * ticks
    for i in (20, 70, 140):
        words[i] = 16
    if active:
        for i in range(195, ticks):
            words[i] = 2 | (512 if i % 11 < 3 else 0)
    replay.write_text("".join(f"{word} 0\n" for word in words))
    cmd = [
        app, "--headless", "--mute", "--arcade", "--ticks", str(ticks),
        "--replay", replay, "--render-every", str(cadence), "--ai-trace", trace,
    ]
    if setting is not None:
        cmd.extend(["--arcade-difficulty", str(setting)])
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if result.returncode or "errors=0,0,0" not in result.stderr:
        raise RuntimeError(result.stderr[-1000:])
    log = trace.read_text()
    assert "ARCADE_AI STOP" not in log and "no_custom_cpu" in log
    assert "ARCADE_AI QUIET tick=79 " in log
    assert re.search(r"ARCADE_AI TICK tick=(\d+) ", log)[1] == "80"
    if not active:
        assert log.count("ARCADE_AI ARCADE_RESULT ") == 1
        assert "source_A1=2 adjustment=fc" in log
        assert "phase=continue " in result.stderr
    return log


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    app = parser.parse_args().app.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        default = run(app, root, None, False, cadence=1)
        samples = set()
        for setting, level in enumerate((7, 10, 13, 18, 30)):
            neutral = run(app, root, setting, False)
            if setting == 2:
                assert neutral == default
            probe = run(app, root, setting, True)
            for log in (neutral, probe):
                assert f"progression=0 operator={setting} level={level} adjustment=00 " in log
            inputs = tuple(re.findall(r"cpu_raw=(\w+) .*?BF=(\S+)", probe))
            assert inputs and inputs not in samples, setting
            samples.add(inputs)
            print(f"operator {setting}, level {level}, {len(inputs)} decisions, loss verified")
        for setting in ("-1", "5", "2x", ""):
            bad = subprocess.run(
                [app, "--headless", "--mute", "--ticks", "1", "--arcade",
                 "--arcade-difficulty", setting], capture_output=True, text=True, timeout=10,
            )
            assert bad.returncode == 2 and "--arcade-difficulty requires 0..4" in bad.stderr


if __name__ == "__main__":
    main()
