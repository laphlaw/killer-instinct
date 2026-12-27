# N64 hardware testing

[N64 overview](README.md)

## Verify on physical N64

Physical testing is optional for contributors. Use it to check console-specific
behavior or measure performance on real hardware.

- **Manual playtest.** Qualify the game ROM in Ares and follow the
  [SummerCart installation steps](cartridges.md#install-on-a-summercart64). Reproduce the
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
with the [QA emulator](testing.md#test-in-ares).

```sh
python3 tools/local_config.py -- gmake verify-n64-controls
```

The command prints the path to `acceptance.json` for the exact
`build/n64-game/Killer-Instinct.z64`. If you already have a verified ROM and
its matching receipt, start at the
[SummerCart installation steps](cartridges.md#install-on-a-summercart64). Start an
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

See [fight replays](replays.md) for individual scenarios and sample commands.

## Cold-boot comparisons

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

## CPU sampling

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

## Startup settings

The normal cartridge build drops log text over USB. To read the
[locked startup values](tests/startup_values.json) on a console, build
`verify-n64-startup` with `N64_CART_USB_TRACE=1` in separate output folders.
