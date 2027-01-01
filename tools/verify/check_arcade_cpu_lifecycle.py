"""Drive Arcade result, continue, next opponent and demo from headless desktop inputs."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def play(app, root, words, *options):
    replay = root / "replay"
    replay.write_text("".join(f"{left} {right}\n" for left, right in words))
    trace = root / "cpu"
    command = [
        app, "--headless", "--mute", "--ticks", str(len(words)),
        "--render-every", "120", "--ai-trace", trace, *options,
    ]
    if "--attract" not in options:
        command.extend(["--replay", replay])
    result = subprocess.run(command, capture_output=True, text=True, timeout=60)
    if result.returncode or "errors=0,0,0" not in result.stderr:
        raise RuntimeError(result.stderr[-1000:])
    text = trace.read_text()
    assert "ARCADE_AI STOP" not in text
    return text, result.stderr


def check_reset(text):
    rows = [tuple(map(int, match)) for match in re.findall(
        r"ARCADE_AI TICK tick=(\d+) .*?round=(\d+) age=(\d+) history=(\d+)/(\d+)", text)]
    bars = 0
    for index, (tick, countdown, age, left, right) in enumerate(rows):
        if tick == 80:
            assert age == 1 and sorted((left, right)) == [0, 1]
        if countdown != 110:
            continue
        assert age > 1
        for offset in range(79):
            assert rows[index + offset] == (tick + offset, 110 - offset, age, left, right)
        assert rows[index + 79][:3] == (tick + 79, 31, age + 1)
        bars += 1
    assert bars >= 2
    entries = re.findall(r"ARCADE_BOUT human=.*?calls=(\d+) draws=(\d+) rng_count=PRESERVED", text)
    assert entries[0] == ("0", "0") and len(entries) == 2
    assert all(int(value) > 0 for value in entries[1])
    assert text.count("ARCADE_AI QUIET tick=0 ") == 2
    assert text.count("ARCADE_AI TICK tick=80 ") == 2


def retry(app, root, side):
    words = [[0, 0] for _ in range(7600)]
    for tick in (12, 32, 52, 72):
        words[tick][side] = 1024
    words[100][side] = 2048
    for tick in (200, 300, 500):
        words[tick][side] = 16
    # Measure the first Continue prompt on the same neutral opening.
    # A fixed Start can fall in combat or buy a new game after expiry.
    _, opening = play(app, root, words[:4200], "--arcade", "--cabinet")
    prompt = re.search(r"MAC_SESSION tick=(\d+) phase=continue ", opening)
    assert prompt
    start = int(prompt[1]) + 20
    words[start][side] = 2048
    for tick in (start + 100, start + 320, start + 400):
        words[tick][side] = 16
    text, log = play(app, root, words, "--arcade", "--cabinet")
    assert f"input_player={side + 1} continuing=1" in log
    assert text.count("progression=0 operator=2 level=13 adjustment=00") == 2
    assert text.count(f"winner=1 source_A1={2 - side} adjustment=fc") == 2
    check_reset(text)


def pressure(app, root, period):
    # Include the full second-bout reset after the winner redraws idle.
    words = [(0, 0)] * 6600
    for tick in (20, 70, 140):
        words[tick] = (16, 0)
    for tick in range(195, len(words)):
        words[tick] = (6 | (512 if tick % period < 3 else 0), 0)
    text, _ = play(app, root, words, "--arcade")
    return text


def next_opponent(app, root):
    # Projectile draws and the idle draw on standing guard release change
    # the two earlier routes. Verify both losses and their fresh games.
    for period in (10, 15):
        loss = pressure(app, root, period)
        assert loss.count("winner=1 source_A1=2 adjustment=fc") == 1
        assert loss.count("progression=0 operator=2 level=13 adjustment=00") == 2
        assert "progression=1 " not in loss
        check_reset(loss)

    # Slower attacks still exercise the win and next opponent.
    text = pressure(app, root, 16)
    assert text.count("winner=0 source_A1=1 adjustment=05") == 1
    assert "progression=1 operator=2 level=23 adjustment=05" in text
    check_reset(text)


def demo_after_loss(app, root):
    # Let Continue expire. The first cabinet demo inherits the result adjustment.
    words = [[0, 0] for _ in range(10500)]
    for tick in (12, 32):
        words[tick][1] = 1024
    words[100][1] = 2048
    for tick in (200, 300, 500):
        words[tick][1] = 16
    text, log = play(app, root, words, "--arcade", "--cabinet")
    assert "phase=game-over " in log and "phase=attract-demo " in log
    assert text.count("winner=1 source_A1=1 adjustment=fc") == 1
    assert "level=46 adjustment=252 special=00000000" in text
    assert "level=46 enabled_slots=3" in text
    assert "ATTRACT_DECISION tick=80 slot=1" in text


def demo(app, root, setting, level):
    text, _ = play(app, root, [(0, 0)] * 5300, "--attract", "--cabinet",
                   "--arcade-difficulty", str(setting))
    assert f"level={level} enabled_slots=3" in text
    calls = re.findall(r"ATTRACT_DECISION tick=(\d+) slot=(\d+)", text)
    assert calls == [(str(t), str(s)) for t in range(80, 1200) for s in (0, 1)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    app = parser.parse_args().app.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for side in (0, 1):
            retry(app, root, side)
        next_opponent(app, root)
        demo_after_loss(app, root)
        for setting, level in enumerate((35, 45, 50, 50, 50)):
            demo(app, root, setting, level)
    print("Both cabinet sides, paid retries, next opponent and five demo settings passed")


if __name__ == "__main__":
    main()
