# N64 hardware testing

[N64 overview](README.md)

## Verify on physical N64

Optional for contributors; use for console-specific behavior or real hardware timing. Always pass Ares first, and report Ares and console results separately.

- **Manual playtest:** Qualify ROM in Ares → [install on SummerCart64](cartridges.md#install-on-a-summercart64) → test with controller → record ROM SHA-256, stage, inputs, and result.
- **Scripted hardware test:** Build a diagnostic ROM → qualify that exact ROM in Ares → run on N64 → collect SummerCart USB or SD log → compare with Ares.

### Pause and quit check

```sh
python3 tools/local_config.py -- gmake verify-n64-controls
```

Install the verified `build/n64-game/Killer-Instinct.z64` via [cartridges.md](cartridges.md#install-on-a-summercart64). Start an Arcade match, press Start → **Quit** → A, confirm title screen returns and a new match starts. Record SHA-256, observations, and Ares receipt.

### Scripted diagnostics

- **Fight/perf replays:** [explore_fight_performance.py](tools/explore_fight_performance.py) (`build` → `ares` → `hardware`; run `--help` per subcommand). Parent is a game build dir; `hardware` also needs a qualified restore ROM. 180-tick samples fit heap on every stage. See [replays.md](replays.md) for scenarios.
- **Native components:** [run_native_component_hardware.py](tools/hardware/run_native_component_hardware.py) with a prepared diagnostic and matching Ares receipt.

## Cold-boot comparisons

Compare cold-boot runs with [report_fight_discovery.py](tools/report_fight_discovery.py):
- Pass `--run PLAN_JSON RESULT_DIR` per run and `--output REPORT_JSON`; add `--compare` for a before/after pair on the same replay plan and console.
- Pass `--scanout` to log displayed tick per refresh (groups bouts into 60-refresh windows: `slowest_complete_window`, `full_display_totals`). Missing refresh records invalidate the capture. Run each build from a fresh cold boot in identical case order.

## CPU sampling

Profile slow fight windows at ~180 Hz with `--sample-cpu CASE FIRST LAST` (zero-based case index after `--case-index`, inclusive ticks, up to 4 disjoint ranges of ≤ 60 ticks per case). Run separately from `--scanout`, `--profile`, `--frames`, and layout sweeps:

```sh
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py build \
  --parent build/n64-game --full-bouts \
  --replay-plan platform/n64/tests/performance/whole-fight-sample.json --case-index 4 \
  --rebase-replay --sample-cpu 0 231 289 --sample-cpu 0 510 568 --output build/n64-cpu-samples
python3 tools/local_config.py -- python3 platform/n64/tools/explore_fight_performance.py ares \
  --output build/n64-cpu-samples
```

- Output: `cpu_sampling.windows` lists routine/line counts (wait routines indicate waiting on RSP/RDP).
- Keep `plan.json` and the exact linked `Killer-Instinct.elf` together; decode standalone logs with `analyze --output DIR --log LOG --report REPORT`.
- Incomplete ranges, dropped samples, missed timer periods, or build mismatches fail analysis.
- Measurements: [hardware-findings.md](tests/performance/hardware-findings.md).

## Startup settings

Normal builds drop USB logs. To read [startup_values.json](tests/startup_values.json) on console, build `verify-n64-startup` with `N64_CART_USB_TRACE=1` in a separate output dir.
