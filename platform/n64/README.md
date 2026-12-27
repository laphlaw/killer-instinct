# Killer Instinct on N64

**Build a ROM for SummerCart64 or EverDrive 64 v2.5** using the
[Windows guide](../../N64-Windows.md) or the [Mac guide](../../N64.md).

For development, set up the SDK below and follow the [N64 build steps](../../BUILD.md#n64).
By default, `gmake -j8 n64` builds `build/n64-game/Killer-Instinct.z64` for
SummerCart64 and Ares. Both cartridge builds include the movies and require
an 8 MiB Expansion Pak on a console.

Press **Z** on either controller at the title menu to show the port version
in the lower-right corner. Press **Z** again to hide it.

Start with [Ares](#test-in-ares) to play or verify the ROM. To use a flash
cartridge, follow the [EverDrive 64 v2.5](#save-on-an-everdrive-64-v25)
or [SummerCart64](#install-on-a-summercart64) guide.

## How the game is rendered

[How Killer Instinct renders a frame on N64](renderer.md) explains how all
17 stages are drawn, how fighter sprites fit into 3D scenery, and why
Chicago Rooftop switches to Tiny3D when a fighter falls.

See [N64 optimizations](optimizations.md) for the tradeoffs between speed,
memory, cartridge space and image quality.

## Local prerequisites

Run `python3 tools/setup_n64.py` from the repository root on macOS or Linux.
It needs Python 3.12 or newer, Git, curl, patch, a host C/C++ compiler and
GNU Make 4.3 or newer.

- On macOS, install Xcode Command Line Tools and Homebrew. Run
  `brew install make` first. When building GCC, libdragon's toolchain script
  uses Homebrew to install its other build dependencies.
- On Ubuntu 24.04, install the build dependencies with
  `sudo apt install build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 texinfo zlib1g-dev`.
  Use `make` wherever this guide says `gmake` if that is the name of GNU Make.

The installer fetches the pinned libdragon and Tiny3D sources, downloads
and verifies the compiler sources, then builds the cross-compiler and SDK.
The first run can take a while. Use `python3 tools/setup_n64.py -j4` to limit
parallel builds to four jobs. Repeating setup reuses compatible installations.
If a version conflicts or a checkout has tracked edits, setup stops. To keep
both installations, export a different absolute `N64_SDK_ROOT` without spaces
before running setup and building the game.

For the game assets and ROM, also install NumPy, liblz4, libzstd and
[FFmpeg with libx264](../../BUILD.md#make-the-assets).

The installer and build use `~/.local/share/libdragon` by default.

| Directory | Contents |
| --- | --- |
| `toolchain/` | The N64 cross-compiler and binutils, including `bin/mips64-elf-gcc` |
| `sdk/` | The installed libdragon SDK, including `include/n64.mk` |
| `src/libdragon/` | Libdragon source matching the installed SDK |
| `src/tiny3d/` | [Tiny3D](third_party/tiny3d/README.md) source for logos and Chicago Rooftop falls |

Use GCC 14.2.0, libdragon revision
`39d0d6096130836a65710da6730290701d060272`, and Tiny3D revision
`222c3f13ed1bf99e91b83604385d9d4b864946d9`. Keep the installed files
outside the repository.

The Makefiles and N64 tools use the same layout. Set the `N64_SDK_ROOT`
environment variable to an absolute path to use another install. Override
`N64_INST`, `N64_GCCPREFIX`, `LIBDRAGON_SRC`, or `T3D_SRC` to select an
individual directory for the build. The installer uses only `N64_SDK_ROOT`.
The Make defaults are in [sdk.mk](mk/sdk.mk).

Both cartridge builds apply the [MPEG-1 decoder patch](third_party/libdragon/mpeg1-chroma.patch)
to a copy in the build directory. It corrects how the RSP decoder rounds
negative motion vectors for color prediction. The installed SDK, source
checkout and encoded movies stay unchanged. No manual patch step is needed.

The game reads an asset bundle, `assets.dfs`, and six tables from
`assets/generated/n64-playable`, or from `N64_PLAYABLE_ASSETS` if it is set.
`tools/assets/setup.py` builds them from the generated assets with
[build_playable_assets.py](tools/packaging/build_playable_assets.py); to build
them alone, run `gmake -f platform/n64/Makefile playable-assets`. The tool
writes them only if every file matches the
[bundle manifest](tools/packaging/playable_assets.json). The bundle
packs the 2025 narration, `assets/generated/audio/ultra64-2025.wav`, that
`setup.py` makes; if it is missing, the bundle leaves it out and the N64 plays
the original narration. To import a
bundle that was built elsewhere:

```sh
gmake n64-playable-assets N64_ASSET_SOURCE=/absolute/path/to/verified-bundle
```

The fighter-bank generator reads the owner-provided `kinst.raw` and the main
RAM snapshot that the build makes from the ROM and disk image. See
[Arcade program and RAM](../../BUILD.md#arcade-program-and-ram).

## Finishers and timeout animations

Both development and release ROMs include the original body and glow poses
for all 23 No Mercies, including Ultimate combos, and all ten Humiliations.
All 11 timeout reactions keep every frame, full vertical detail and original
glows. Adjacent body pixels share a color horizontally within each run.
A draw plays both fighters’ timeout reactions.
The game decodes these frames as it needs them. Display rate depends on
the scene.

To measure the ten Humiliations in Ares, use the
[finisher replay](tests/performance/no-mercy-baseline.md) with a fresh output
directory and add `--scenes platform/n64/tests/performance/humiliation-scenes.json`
to its `build` command. The replay rotates opponents so every dance plays once.

## Cartridge media

The [setup command](../../BUILD.md#make-the-assets) makes the cartridge media.

- Setup encodes the cartridge streams and ending metadata into
  `build/n64-media/streams` from the frame caches in
  `assets/generated/selection`. Setup checks the sizes and hashes against the
  [movie catalog](tools/packaging/cart64_fmv_catalog.json) and regenerates
  incomplete or outdated streams. The encoder uses the same CPU-independent
  settings on Intel and ARM and omits the x264 version tag.
  To force a new encode, run
  `gmake n64-cart64-fmv-media N64_FMV_FRAMES="$PWD/assets/generated/selection"`.
  To use streams kept elsewhere, set `N64_FMV_STREAMS` to their absolute
  directory.
- The game build encodes its MPEG-1 attract and versus streams from
  `attract-frames.bin` and `selection-frames.bin` in
  `assets/generated/selection`. To use prebuilt streams, pass their
  absolute directories as `N64_FMV_ATTRACT_MPEG1` and `N64_FMV_VERSUS_MPEG1`.
- The game build also extracts and encodes Eyedol’s victory movie from the
  original arcade data. Existing prepared stream directories can be reused.
- The attract logo headers are committed under
  [`assets/opening`](assets/opening). They are hand-made recreations of the
  logos, built once with the tools in `tools/logo3d`. Set `OPENING_DATA` to
  use other copies.

The [movie catalog](tools/packaging/cart64_fmv_catalog.json) records the
expected encodes and their hashes.

Select **KI (2013)** under **Options → Gameplay → Announcer** from the title or while
paused in a normal fight to use the desktop Enhanced Ultra Combo and Combo
Breaker calls. **Original** is the default. The Announcer row appears when the cartridge
includes at least one of the two recordings.

The cartridge packs `assets/generated/audio/ultra-combo.wav` and
`combo-breaker.wav` when they exist. The setup command copies them there from
`sources/ki2013/` independently. Either call works without the full desktop
pack. See [Content packs](../../docs/content-packs.md).

To require both recordings across worktrees, keep the two WAVs in a permanent
directory outside the checkout and run this once in the repository:

```sh
git config --local kiport.n64AnnouncerDir /absolute/path/to/n64-announcer
```

Every playable N64 build then uses that directory and fails if either WAV is
missing. Use `--global` to apply it to future clones on the same machine.
The setting also applies to plain `gmake n64`. For a build from a
source archive, set `N64_ANNOUNCER_DIR` to the same directory.

The cartridge build uses FFmpeg to encode each WAV as mono IMA ADPCM at
15,625 Hz. Each voice takes at most 32 KiB. If a recording was omitted, its
arcade call plays.

## Debug Settings

During a fight, hold **Z** and press **Start**. Use the D-pad to change pages
(left/right) or highlight a setting (up/down). Press **A** to change it and
**Start** to resume. Practice has **Stage Select** in the regular Start menu.
During a Practice fight, press and release **Z** by itself on controller 1
to reset the scene while the music keeps playing. On 3D stages the camera
starts framed on the fighters. Hold **Z** and press another button to use
a chord. Saving and restoring Practice positions also keeps the music playing.

**General** controls sound, blood, combo text and the FPS counter. The FPS
counter starts off.
Press **L + R** while Debug Settings is open to reveal two shortcuts on
**General**. **Jump to Eyedol** starts the final Arcade bout. **Unlock All
Movies** toggles access to the fighter movies in **Extras** until the game
restarts. The shortcut rows are hidden again the next time you open Debug Settings.
**Fighter Effects** controls Glacius's body frost, Sabrewulf's orbiting bats,
Cinder's embers and fighter shadows. Glacius starts with Original frost, which
draws the full shading. Filtered keeps the wisps with less shading detail.
Sabrewulf's orbiting bats start on.

A third page shows the current arena's layer switches on Canyon, Lava Bridge,
Sky Platform, Desert Rooftop, Castle Rooftop and Chicago Rooftop. For example,
Canyon has separate switches for moving scenery, flying birds and front ropes.
General, Fighter Effects and arena layer settings are saved to the cartridge's
16K EEPROM and restored when the game restarts.

## Arcade CPU options

**Options → Gameplay → CPU Difficulty** offers Extra Easy, Easy, Medium, Hard and Extra
Hard. Medium is the default. Changes are saved and take effect at the start of
the next Arcade bout. **AI Combo Breaker Freq** offers Arcade, Reduced and Off.
Reduced delays the first breaker attempt in a combo and narrows the range of
random draws that trigger a CPU breaker to one quarter of the Arcade range.
Changes to breaker frequency are saved and apply to the current bout when
changed from the pause menu. **Combo Breakers** controls the input strength
required during a breaker window.

**Pause → Options → CRT HUD Offset** moves the fight HUD vertically in
both Arcade and Practice and saves the setting when you resume.

## Test in Ares

Use the same QA app for manual play and automated gameplay tests. Open
the ROM normally to play. The test runner supplies command-line options
for scripted controller input and headless operation. For host-side unit
tests, run `gmake test-unit-n64`.

The QA build starts N64 scanout at the beginning of active video, after
the game selects its display buffer. It also waits for Vulkan to finish
reading that buffer before resuming emulation. Both fixes help prevent
flickering or missing HUD rows.

### Preview Ultra 64

From the repository root, build the standalone ROM with the
[N64 toolchain](#local-prerequisites). The logo assets are in this checkout.

```sh
python3 tools/local_config.py -- gmake -j8 -C platform/n64 ultra-logo
```

Open `build/n64/ultra64.z64` in Ares. It loads the game's
[Ultra 64 renderer](src/frontend/media/ultra64hd_logo3d.c) and loops all
225 pictures at 30 pictures per second, without audio.

| Player 1 | Action |
| --- | --- |
| Start | Pause or resume |
| D-pad left or right | Pause and step one picture backward or forward |
| Hold Z | Play at quarter speed |
| A | Replay from the beginning |

To check playback with narration, build the [playable game](../../BUILD.md)
and let the opening run through the KI logo in Ares. The game enters the
shot at picture 10 and holds picture 219 while it loads the next logo.
The [audio mixer](src/audio/ultra64_voice.c) synthesizes the laser over
either narration track. A steady 87 Hz hum and a fine crackle follow the
beam in stereo and fade as the rim closes.

Check `ULTRA64_VOICE complete` and `ARCADE_OPENING release scene=4` in
the log. Compute the draw rate as `(drawn - 1) * 1000000 / elapsed_us`.
This measures completed draws on the N64 clock, excluding warmup and the
final hold. Check `max_interval_us`, `skipped` and `audio_gaps` as well.

### Set up automated tests on macOS

If you already have a compatible QA build, set `ARES_QA` to its executable
and proceed to the test command below. Otherwise build one from upstream
[Ares](https://github.com/ares-emulator/ares) with Xcode and CMake 3.28 or
newer. From the KI checkout, run:

```sh
python3 platform/n64/tools/build_ares_qa.py
```

The tests use `build/tools/ares-ki-qa.app` when `ARES_QA` is not set.

The builder fetches the Ares commit pinned in
[upstream.json](tools/ares/upstream.json) into `build/tools/ares-upstream/`
and applies the QA patches listed there. To use an existing Ares checkout
at that commit, pass `--source /path/to/ares`. The builder restores its
source files afterward.

Reuse that executable across KI builds and worktrees. Rebuild it when the pin
or a patch changes. You can also save its absolute path as `ARES_QA` in your
[local config](../../BUILD.md#local-machine-settings). If you move the app,
keep its sibling `.build.json` receipt next to it with the same base name.
The test runner warns if it cannot verify the executable and patches.

Choose a [focused check](../../CONTRIBUTING.md#choose-the-tests) for the
affected behavior. For changes spanning multiple flows, the end-to-end
command builds the ROM, tests controls, arcade ladder and practice mode,
and prints the path to an `acceptance.json` receipt under `build/verification/`.

```sh
python3 tools/local_config.py -- gmake verify-n64-e2e
```

To play all ten Practice Combo Challenge recordings against the exact game ROM:

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/check_combo_challenges.py \
  --rom build/n64-game/Killer-Instinct.z64 --output build/verification/combo-challenges
```

The values the game boots with are locked in
[startup_values.json](tests/startup_values.json). Unit tests check the source
against it. To read them from a running game in every arena, use
`python3 tools/local_config.py -- gmake verify-n64-startup`.

### Check speed and size

Run the performance sweep for a specific timing risk during gameplay.
Skip it for menu presentation, documentation or diagnostic text alone.

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-perf
```

`verify-n64-perf` measures seeded fights on every arena, plus
[scenes](tests/performance/scenes.json) for roof falls, lightning, Ultras,
finishers, heavy blood, Eyedol and arena loads. It compares them with
[ares-baseline.json](tests/performance/ares-baseline.json). Set
`N64_PERF_PARENT` to the `results.json` of a run on the parent commit to check
against that as well. Any gameplay difference fails. Moving code without changing
it moves timing too, so each measurement is an average of four link layouts, and
[the limits](tools/fight_performance_limits.py) are above what layout alone does.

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

To replay an ordinary [grounded melee combo](tests/performance/grounded-melee.json),
use the same commands with `--scenes platform/n64/tests/performance/grounded-melee.json`
and `--output build/n64-grounded-melee`. Both fighters start at full health under
scripted pads. TJ Combo crouches and releases before Jago's Wind Kick opener
and auto-double. Castle Interior, Chicago Rooftop and Lava Bridge must each
reach one three-hit grounded chain without projectiles or finishers. The
longer-distance Castle Interior control uses the same pads and must register
zero hits. Use simulation ticks 41–96 for contact and aftermath timing.

To replay [Eyedol's Ultra](tests/performance/eyedol-ultra.json), use
`--scenes platform/n64/tests/performance/eyedol-ultra.json` and
`--output build/n64-eyedol-ultra`. The four-hit opener and 18-hit Ultra must
total 22 hits in Castle Interior, the Coliseum, Castle Rooftop and Chicago
Rooftop. Both rooftops require a fall. In Chicago, P2 starts far enough
from the edge to trigger the fall camera near the apex of the launch.
Check ticks 129–155 in Castle Interior to see the
three fireballs and the transition into the headbutt.

Check size when ROM space or boot heap is at risk, or for a distribution build.

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-size
```

`verify-n64-size` reports the ROM, the program and the heap left at boot in Ares,
and warns about any growth since
[size-baseline.json](tests/performance/size-baseline.json). It fails only when
the ROM no longer fits below the SummerCart menu, or when the heap left at boot
is under 28 KiB. The largest stages take about 20 KiB of that heap when they
load, and the fight needs the rest.

`N64_PERF_ACCEPT` allows a slower result for the written reason it holds.
`N64_SIZE_ACCEPT` allows a boot heap below the floor in the same way; nothing
allows a ROM past the SummerCart menu. `N64_PERF_RECORD` and `N64_SIZE_RECORD` record a new baseline
with its reason. Ares results say nothing about console timing.

### Check frames

```sh
python3 tools/local_config.py -- gmake -j4 verify-n64-frames
```

`verify-n64-frames` plays seeded fights on every arena and the scenes above, draws
each simulation tick once, and compares a hash of every presented frame with
[ares-baseline.json](tests/frames/ares-baseline.json). Run it for a renderer change
that should not change the picture. It takes about four minutes. A difference
fails, names the arena and ticks, and saves some of the frames as PNGs. To get the
matching picture from another checkout, run it there with
`N64_FRAMES_ARGS='--dump "Castle: fight" 120'`. `N64_FRAMES_RECORD` records a new
baseline with its reason. The FPS counter is off, because it
shows measured time. Menus, movies, Ready, results and frame pacing are not covered.

## Verify on physical N64

Physical testing is optional for contributors. Use it to check console-specific
behavior or measure performance on real hardware.

- **Manual playtest.** Qualify the game ROM in Ares and follow the
  [SummerCart installation steps](#install-on-a-summercart64). Reproduce the
  scenario with a controller. Record the ROM SHA-256, stage, inputs, and what
  happened on the console.
- **Scripted hardware test.** Build a separate diagnostic ROM that supplies
  the inputs itself. Qualify that exact ROM in Ares, then run it on the N64.
  The diagnostic reports its results through SummerCart USB or an SD log,
  depending on the test. Compare the same scenario on both platforms and
  report Ares and physical results separately.

The upload receipt records delivery and boot acknowledgement. Use the
diagnostic results or manual observations to verify the behavior under test.

### Pause and quit on a console

From the repository root, build the game and generate a controls receipt
with the [QA emulator](#test-in-ares).

```sh
python3 tools/local_config.py -- gmake verify-n64-controls
```

The command prints the path to `acceptance.json` for the exact
`build/n64-game/Killer-Instinct.z64`. If you already have a verified ROM and
its matching receipt, start at the
[SummerCart installation steps](#install-on-a-summercart64). Start an
Arcade match on the console, press Start during the fight, select **Quit**,
and confirm with A. Check that the title screen returns and that you can
start another match. Record those observations and the ROM hash alongside
the Ares receipt.

### Scripted diagnostics

For fight and performance replays, see the
[fight replay tool](tools/explore_fight_performance.py). Its `build` step
can bake a JSON input sequence into a diagnostic ROM. Its `ares` step
qualifies the diagnostic and records a reference result. Its `hardware`
step uses the guarded uploader, collects SummerCart USB results, and
compares gameplay data with the Ares run. Use `--help` on each subcommand
to see its inputs. Its parent is a game build directory, and `hardware` also
needs a separately qualified restore ROM. Samples of 180 ticks fit the heap on
every stage; longer ones may not.

For native component checks, the
[SummerCart capture runner](tools/hardware/run_native_component_hardware.py)
takes a prepared diagnostic and its matching Ares receipt. Choose the
diagnostic and completion marker for the component you are testing.

Use [report_fight_discovery.py](tools/report_fight_discovery.py) to compare
cold-boot runs. Pass `--run PLAN_JSON RESULT_DIR` for each run and
`--output REPORT_JSON` for the combined report. Use `--compare` for a
before-and-after pair that uses the same replay plan and console.

Add `--scanout` to record which simulation tick the console displays on
each refresh. The report groups full bouts into 60-refresh windows and
lists the slowest windows with replay bounds. Use `slowest_complete_window`
for the tick trace and `full_display_totals` for the measured rate across
bouts. A submitted frame can miss scanout. A missing refresh record within
the capture invalidates the measurement. Run each version from a separate
cold boot in the same case order.

To see where the CPU spends a slow fight window, rerun the same matchup with
`--sample-cpu CASE FIRST LAST`. `CASE` is the zero-based case index in the new
diagnostic, after any `--case-index` selection. The bounds are inclusive game
ticks. You can request up to four disjoint ranges of up to 60 ticks per case.
Run this separately from `--scanout`, `--profile`, `--frames` and layout sweeps.

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --parent build/n64-game --full-bouts \
  --replay-plan platform/n64/tests/performance/whole-fight-sample.json --case-index 4 \
  --rebase-replay --sample-cpu 0 231 289 --sample-cpu 0 510 568 --output build/n64-cpu-samples
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py ares \
  --output build/n64-cpu-samples
```

The sampler records interrupted CPU instruction addresses at about 180 Hz
during the requested fight windows. `cpu_sampling.windows` in the report lists
routine and source-line counts. A wait routine can appear when the CPU spends
time waiting on another processor. Keep `plan.json` and the exact linked
`Killer-Instinct.elf` with the diagnostic. Use `analyze --output DIR --log LOG
--report REPORT` to decode a separately captured log. Incomplete ranges,
dropped samples, missed timer periods and build identity mismatches fail analysis.

The [December 2026 hardware measurements](tests/performance/hardware-findings.md)
cover complete fights, two-controller impacts and individual renderer changes.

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

The [three-fireball replay](tests/performance/fulgore-three-fireballs.json)
starts Fulgore and a stationary TJ Combo at their normal Versus positions in
Industrial Warehouse. It requires three projectile launches and three hits.
The timed window starts at tick 60 after a neutral warmup and covers all three
inputs, impacts, and recovery.

After building the game, use `explore_fight_performance.py build --parent
build/n64-game --output build/fulgore-fireballs --calibrate 0 --input-script
platform/n64/tests/performance/fulgore-three-fireballs.json`, then run its
`ares --output build/fulgore-fireballs` step and the cold-boot runner above.

For a single Chief Thunder Phoenix hitting the other fighter at normal Versus spacing,
use the [Canyon inputs](tests/performance/thunder-phoenix-canyon.json) or
[Chicago Rooftop inputs](tests/performance/thunder-phoenix-chicago-rooftop.json)
with the same `--input-script` command and add `--scanout`. Each replay checks for
one projectile hit and at least 16 submitted aftermath frames. The right controller
throws the Phoenix and the left stays neutral.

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

The normal cartridge build drops log text over USB. To read the
[locked startup values](tests/startup_values.json) on a console, build
`verify-n64-startup` with `N64_CART_USB_TRACE=1` in separate output folders.

## Build profiles

[mk/profiles/game.mk](mk/profiles/game.mk) lists every definition the game
passes to its compilers, with features apart from sizes and periods. A component ROM can enable individual features such as `KI_EFFECT_OPTIONS`.
[mk/profiles/diagnostics.mk](mk/profiles/diagnostics.mk) holds opt-in settings
for the same game. Give each a separate output directory.

```sh
gmake -j8 n64 N64_BOOT_DIAGNOSTICS=1 N64_GAME_OUT="$PWD/build/n64-boot"
```

| Setting | Effect |
| --- | --- |
| `N64_BOOT_DIAGNOSTICS=1` | Shows each startup step and stops on an audio failure. Uses a different startup order. |
| `N64_AUDIO_HANDOFF_TRACE=1` | Records audio device timing across match handoffs. |
| `N64_STAGE_PROFILE=1`, `N64_EFFECT_PROFILE=1` | Log stage or effect costs. |
| `N64_CART_USB_TRACE=1` | Sends log text over SummerCart USB. |
| `N64_FINISHER_REPLAYS=<directory>` | Packs and replays finishers in an emulator. |
| `N64_AI_TRACE=1` | Logs recovered CPU decisions. |

Each build records its effective settings in `build-config.txt`. Changing a
setting rebuilds the affected objects, and a diagnostic that borrows objects
from another build must match its file. Component ROMs use
[Makefile](Makefile) and [diagnostics.mk](diagnostics.mk), and keep their own
flags.

### Split leaderboard saves

All N64 builds use the split leaderboard format (`S4`) with 16K EEPROM.
Existing split saves continue to work. Older `KIR1` records and settings
do not carry over. KI starts with fresh records and writes the new format
when a player earns a record. The two formats overlap, so switching back
to an older ROM can lose progress.

Each fighter keeps five combos. The ten Speed Demon times share one page,
and the ten scores use two pages. KI writes changed tables into free pages,
checks the data, then writes the new directory header last. A combo and
Speed Demon update needs at most 13 eight-byte writes. Records use blocks
4 through 99 and settings use 100 through 119. The two directories share
unchanged pages, so damage to those pages can affect both saves.

To exercise the save code without playing matches, build the component ROM
with `gmake -f platform/n64/Makefile records-split-check`. Start it in Ares
with a separate blank EEPROM, press A once and wait for five verified saves.
Restart with the same EEPROM and check for `Recovered save 5/5`. The test
writes synthetic entries to all 75 ranks.

### Add a diagnostic

- Put the code under `src/diagnostics/` and give callers a header whose
  disabled form compiles out. Use macros where arguments must not be
  evaluated, and run wrapped game work exactly once. A hook that can leave a
  loop takes the statement as its last argument, because even a dead branch
  changes how GCC lays out the function.
- To drive the main loop, add a directory with `session_hooks.h` and
  `session_driver.h`, and build with `SESSION_HOOKS=<directory>`. See
  [session_hooks.h](src/diagnostics/session/session_hooks.h) and the
  [fight explorer](tests/runtime/fight-explorer/session_hooks.h). Do not copy
  or edit game sources.
- For a different implementation, select a header directory or source file in
  the build, as `BOOT_POLICY` does.
- `tools/audit_conditionals.py --check` runs with the N64 unit tests and
  rejects a build flag in a source file unless
  [conditional_policy.json](tools/conditional_policy.json) gives a reason.

## Save on an EverDrive 64 v2.5

**Reset before powering off.** The EverDrive copies saves to the SD card
when you return to its menu. Switching the power off directly can lose
records and settings even if KI showed no warning. A combo high score
survived a power cycle on firmware 2.54 and OS 2.13 with the steps below.

### Set up EEPROM 16K once

1. Run `gmake -j8 n64 N64_EVERDRIVE_V25=1` from the repository root.
   Copy `build/n64-game/Killer-Instinct-ED-v2.5.z64` to the SD card.
2. Add `Q7=2` on its own line in `ED64/save_db.txt` on the SD card.
   Keep the other entries. This selects EEPROM 16K for ROM ID `Q7`.
3. Check **ROM Info** for `Q7` and **EEP16K** before launching the game.
   If the ID is `ED`, you have the default build. Renaming a file leaves
   its internal ID unchanged.

### Finish each session

1. After entering your initials or changing settings, wait 10 seconds
   for KI to finish writing.
2. Hold the N64 **Reset** button for 2–3 seconds, then release it.
3. Wait for the EverDrive menu to return before turning off the console.
4. To confirm the save, relaunch the same Q7 ROM and check your record.

## Install on a SummerCart64

Install N64FlashcartMenu on the SD card and power off the N64 before removing
or reinserting the card. The
[SummerCart startup guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md)
covers card formatting and installing `sc64menu.n64`. Copy the verified
`Killer-Instinct.z64` to the root of the card. Its movies are inside the ROM.

### Copy a selectable ROM to the SD card

Start with the game ROM and matching Ares receipt from the
[build and verification steps](../../BUILD.md#n64).

**With an SD reader:** Power off the N64 and mount the card on your computer.
Copy the ROM to a staging file on the card and compare it with the build using `cmp` or SHA-256.
Replace the root `Killer-Instinct.z64` with the verified copy. Eject the volume
before reinserting the card and powering on.

**With the SummerCart USB cable:** Leave the card in the cartridge and the
cartridge connected by USB. Power off the console before copying.
Use `sc64deployer list` to identify the cartridge if the port has changed.
From the repository root, start a shell that holds the cartridge and
has your local connection settings.

```sh
python3 platform/n64/tools/hardware/console.py hold -- /bin/sh
```

In that shell, set `rom` to the exact build artifact that passed preflight.

```sh
rom="$PWD/build/n64-game/Killer-Instinct.z64"
deployer="${SC64_DEPLOYER:-$HOME/.local/bin/sc64deployer}"
port="${SC64_PORT:?Set the SummerCart deployer port}"
cart() { "$deployer" -p "$port" "$@"; }
name=Killer-Instinct.z64
dest="/$name"
staged="/${name%.z64}.upload"
previous="/${name%.z64}.previous"
verify_dir=$(mktemp -d)

cart sd ls /
cart sd download /menu/config.ini "$verify_dir/config.ini"
grep -E '^(autoload_rom_enabled|reboot_rom_enabled)' "$verify_dir/config.ini"
```

For manual selection, both settings should be `false`. If a setting is on,
disable it in N64FlashcartMenu and power off again before copying. Confirm
the staging and backup names are free in the directory listing, then verify
the upload.

```sh
cart sd upload "$rom" "$staged" &&
cart sd download "$staged" "$verify_dir/readback.z64" &&
cmp "$rom" "$verify_dir/readback.z64"
```

If the verification passes and `dest` exists, move it aside with
`cart sd mv "$dest" "$previous"`. Then publish and verify the new file.

```sh
cart sd mv "$staged" "$dest" &&
cart sd download "$dest" "$verify_dir/published.z64" &&
cmp "$rom" "$verify_dir/published.z64"
```

After verification, remove the backup from this copy if one was made. If
publishing or verification fails, inspect the directory and restore the
backup before retrying. After a successful copy, power on and select
`Killer-Instinct.z64` in N64FlashcartMenu. Leave existing saves and comparison
ROMs in place.

### Guarded USB reload for development

Use the guarded uploader for a live reload on a responsive game with
SummerCart reload support. Pass the exact game ROM and its matching Ares
receipt. Use a fresh output directory.

```sh
rom="$PWD/build/n64-game/Killer-Instinct.z64"
receipt=/absolute/path/to/ares-verification.json
sha=$(shasum -a 256 "$rom" | awk '{print $1}')
python3 platform/n64/tools/hardware/upload_summercart.py \
  --rom "$rom" --ares-acceptance "$receipt" --expected-sha256 "$sha" \
  --output /absolute/path/to/fresh-upload-receipt
```

Set the connection in the [local machine config](../../BUILD.md#local-machine-settings)
or pass `--deployer`, `--port`, and `--aux-port` as needed. Use `--dry-run`
to check the files and matching hash without touching USB. The uploader
requires N64 ping and halt acknowledgements before writing. It writes once
and checks up to three fresh boot pings. If an acknowledgement fails, inspect
the saved receipt. If the console is unresponsive, restart it and select
a known-good ROM before retrying. Keep the original receipt if a later ping
succeeds after a reported failure.

Use the [SD copy procedure](#copy-a-selectable-rom-to-the-sd-card) to add
a persistent menu entry.

Run the uploader and console regression tests without hardware.

```sh
python3 -m unittest discover -s platform/n64/tests/hardware -p test_upload_summercart.py
python3 platform/n64/tests/hardware/test_consoles.py
```

## SD card folders

SummerCart keeps menu files and saves in `/menu/` and `/saves/`. KI's
performance logging stores captures under
`/Killer-Instinct-64-assets/diagnostics/`.
