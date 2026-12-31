# N64 fight replays

[N64 overview](README.md)

Needs a [game build](setup.md#build-the-game) and [Ares QA](testing.md). Run from repo root with a fresh `--output` dir per replay. For console runs, see [hardware.md](hardware.md#scripted-diagnostics).

## Projectile clashes

[dueling-projectiles.json](tests/performance/dueling-projectiles.json): Glacius Shockwave vs. Thunder Phoenix across all 17 arenas. Expects 1 clash + 0 fighter hits on 16 arenas; 0 clashes + 1 hit on Sky Platform.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --scenes platform/n64/tests/performance/dueling-projectiles.json \
  --scanout --output build/n64-projectile-clash
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py ares \
  --output build/n64-projectile-clash
```

## Grounded melee

[grounded-melee.json](tests/performance/grounded-melee.json): reuse the [projectile clash commands](#projectile-clashes) with `--scenes platform/n64/tests/performance/grounded-melee.json --output build/n64-grounded-melee`. Expects a 3-hit grounded chain on Castle Interior, Chicago Rooftop, and Lava Bridge, and 0 hits on the long-distance Castle Interior control. Check ticks 41–96.

## Eyedol's Ultra

[eyedol-ultra.json](tests/performance/eyedol-ultra.json): reuse the [projectile clash commands](#projectile-clashes) with `--scenes platform/n64/tests/performance/eyedol-ultra.json --output build/n64-eyedol-ultra`. Expects 22 hits (4-hit opener + 18-hit Ultra) on Castle Interior, Coliseum, Castle Rooftop (fall), and Chicago Rooftop (fall). Check ticks 129–155 in Castle Interior for the 3 fireballs into headbutt.

## Finishers and Humiliations

For all 10 Humiliations in Ares, use the [finisher replay](tests/performance/no-mercy-baseline.md) with a fresh output dir and `--scenes platform/n64/tests/performance/humiliation-scenes.json`.

## Full fights

[whole-fight-sample.json](tests/performance/whole-fight-sample.json): two 4-fight groups (0–3: Tiger Shrine, Lava Bridge, Altar, Castle Entrance; 4–7: Coliseum, Mountain Temple, Chicago Rooftop, Canyon). Add `--rebase-replay` when comparing builds.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --replay-plan platform/n64/tests/performance/whole-fight-sample.json \
  --full-bouts --scanout --case-index 0 --case-index 1 --case-index 2 --case-index 3 \
  --output build/n64-whole-fights-1
```

## Fulgore fireballs

[fulgore-three-fireballs.json](tests/performance/fulgore-three-fireballs.json): Fulgore vs. stationary TJ Combo on Industrial Warehouse (3 launches, 3 hits; timed from tick 60).

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --parent build/n64-game --output build/fulgore-fireballs --calibrate 0 \
  --input-script platform/n64/tests/performance/fulgore-three-fireballs.json
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py ares \
  --output build/fulgore-fireballs
```

## Chicago Rooftop zoom

[chicago-rooftop-zoom.json](tests/performance/chicago-rooftop-zoom.json): reuse the [Fulgore `--input-script` command](#fulgore-fireballs) with `--input-script platform/n64/tests/performance/chicago-rooftop-zoom.json --output build/chicago-rooftop-zoom`. Orchid and TJ Combo jump apart and walk together 3×; checks projected camera distance changes across all 600 ticks. (For roof-fall camera, use [Eyedol's Ultra](#eyedols-ultra).)

## Chief Thunder's Phoenix

Use [thunder-phoenix-canyon.json](tests/performance/thunder-phoenix-canyon.json) or [thunder-phoenix-chicago-rooftop.json](tests/performance/thunder-phoenix-chicago-rooftop.json) with the [Fulgore `--input-script` command](#fulgore-fireballs) plus `--scanout`. Expects 1 projectile hit (P2 throws, P1 neutral) and ≥ 16 aftermath frames.

## Industrial Warehouse pressure

[warehouse-fireball-pressure.json](tests/performance/warehouse-fireball-pressure.json): `pads` runs (`[ticks, p1, p2]`) testing an advancing jump after fireball contact. Requires a submitted frame with both jump animation and arena scroll change within 48 ticks of projectile contact. Reports contact ticks, `expected_coverage` counts, and > 20 ms / > 25 ms runs.
