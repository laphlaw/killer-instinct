# N64 fight replays

[N64 overview](README.md)

Start with a [game build](../../BUILD.md#n64) and the [Ares QA emulator](testing.md).
Run commands from the repository root. Use a separate output directory for
each replay. For console runs, follow the [hardware test procedure](hardware.md#scripted-diagnostics).

## Projectile clashes

To replay the opt-in [projectile clash fixture](tests/performance/dueling-projectiles.json),
run the commands below after building the game ROM. Two scripted controllers
launch Glacius's Shockwave and Thunder's Phoenix in all 17 arenas. The replay
requires exactly one projectile clash and zero fighter hits in 16 arenas. On
Sky Platform it requires zero clashes and exactly one fighter hit. Keep the
output directory new for each build.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --scenes platform/n64/tests/performance/dueling-projectiles.json \
  --scanout --output build/n64-projectile-clash
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py ares \
  --output build/n64-projectile-clash
```

## Grounded melee

To replay an ordinary [grounded melee combo](tests/performance/grounded-melee.json),
use the [projectile clash commands](#projectile-clashes) with `--scenes platform/n64/tests/performance/grounded-melee.json`
and `--output build/n64-grounded-melee`. Both fighters start at full health under
scripted pads. TJ Combo crouches and releases before Jago's Wind Kick opener
and auto-double. Castle Interior, Chicago Rooftop and Lava Bridge must each
reach one three-hit grounded chain without projectiles or finishers. The
longer-distance Castle Interior control uses the same pads and must register
zero hits. Use simulation ticks 41–96 for contact and aftermath timing.

## Eyedol’s Ultra

To replay [Eyedol's Ultra](tests/performance/eyedol-ultra.json), use the [projectile clash commands](#projectile-clashes) with
`--scenes platform/n64/tests/performance/eyedol-ultra.json` and
`--output build/n64-eyedol-ultra`. The four-hit opener and 18-hit Ultra must
total 22 hits in Castle Interior, the Coliseum, Castle Rooftop and Chicago
Rooftop. Both rooftops require a fall. In Chicago, P2 starts far enough
from the edge to trigger the fall camera near the apex of the launch.
Check ticks 129–155 in Castle Interior to see the
three fireballs and the transition into the headbutt.

## Finishers and Humiliations

To measure the ten Humiliations in Ares, use the
[finisher replay](tests/performance/no-mercy-baseline.md) with a fresh output
directory and add `--scenes platform/n64/tests/performance/humiliation-scenes.json`
to its `build` command. The replay rotates opponents so every dance plays once.

## Full fights

The [eight-fight sample](tests/performance/whole-fight-sample.json) preserves
the stage order, fighter seats and AI seed for two groups of four full fights.
The first group covers Tiger Shrine, Lava Bridge, Altar and Castle Entrance.
The second covers Coliseum, Mountain Temple, Chicago Rooftop and Canyon.
Build the first group with the following command. For the second group,
select indices 4 through 7 and a new output directory. To compare another
playable, add `--rebase-replay` and keep each group's order and console.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --replay-plan platform/n64/tests/performance/whole-fight-sample.json \
  --full-bouts --scanout --case-index 0 --case-index 1 --case-index 2 --case-index 3 \
  --output build/n64-whole-fights-1
```

## Fulgore fireballs

The [three-fireball replay](tests/performance/fulgore-three-fireballs.json)
starts Fulgore and a stationary TJ Combo at their normal Versus positions in
Industrial Warehouse. It requires three projectile launches and three hits.
The timed window starts at tick 60 after a neutral warmup and covers all three
inputs, impacts, and recovery.

After building the game, use `explore_fight_performance.py build --parent
build/n64-game --output build/fulgore-fireballs --calibrate 0 --input-script
platform/n64/tests/performance/fulgore-three-fireballs.json`, then run its
`ares --output build/fulgore-fireballs` step and the [cold-boot runner](hardware.md#scripted-diagnostics).

## Chicago Rooftop zoom

Use the [Fulgore replay command](#fulgore-fireballs) with
`--input-script platform/n64/tests/performance/chicago-rooftop-zoom.json`
and `--output build/chicago-rooftop-zoom`. After the opening zoom, Orchid
and TJ Combo [jump apart and walk together](tests/performance/chicago-rooftop-zoom.json)
three times. The replay checks for camera movement during jumps and requires
all 600 ticks to finish. On projected stages the replay measures changes in
camera distance because the flat background scroll stays at zero.
For the camera that follows a fighter off the roof, use
[Eyedol’s Ultra](#eyedols-ultra).

## Chief Thunder’s Phoenix

For a single Chief Thunder Phoenix hitting the other fighter at normal Versus spacing,
use the [Canyon inputs](tests/performance/thunder-phoenix-canyon.json) or
[Chicago Rooftop inputs](tests/performance/thunder-phoenix-chicago-rooftop.json)
with the [Fulgore `--input-script` command](#fulgore-fireballs) and add `--scanout`. Each replay checks for
one projectile hit and at least 16 submitted aftermath frames. The right controller
throws the Phoenix and the left stays neutral.

## Industrial Warehouse pressure

The [warehouse pressure replay](tests/performance/warehouse-fireball-pressure.json)
uses `pads` runs of `[ticks, p1, p2]` and exercises an advancing jump after a
fireball connects. It requires a submitted frame with both a jump animation and
a change in rendered arena scroll during the 48 ticks following observed
projectile contact. The contact marker comes from a hit that consumed a
projectile attack. Use the same build and Ares steps with the pressure replay
path. For scripts with `expected_coverage`, the report includes the observed
contact ticks and the submission counts for each coverage condition. The
per-case timing summary includes counts and longest consecutive runs above
20 ms and 25 ms.
