# Testing

Choose the smallest check that covers your change (see [Contributing](../CONTRIBUTING.md#choose-the-tests)). Record results and gaps in the PR.

| Level | Command | Use for | Fresh clone |
| --- | --- | --- | --- |
| T0 Unit | `gmake test-unit`, `gmake check-format` | Unit coverage, repo-wide formatting | Yes |
| T1 Refactor | `gmake verify-refactor` | Behavior-preserving refactors | No |
| T2 Fidelity | `gmake verify-fidelity` | Arcade fidelity in shared code | Partial (`gmake synthetic-fidelity`) |
| T3 Ares | `gmake verify-n64-e2e` / `verify-n64-frames` | Multi-flow N64 / unchanged rendering | No |
| T4 Desktop | `gmake verify-{macos,linux,windows}-e2e` | Multi-flow desktop changes | No |
| T5 Console | Scripted replay on physical N64 | Hardware validation after Ares | No |

## T0 Unit

- `gmake test-unit`: runs shared core, N64 host, and current-platform suites ([suites.mk](../tests/unit/suites.mk)) against synthetic headers. Also checks for home-dir paths, desktop leaks into `core/`/`runtime/`, and stage table consistency.
  - Narrow by platform: `PLATFORM=core|n64|macos|linux|windows`.
  - With `ARCADE_ROM_DIR` set to v1.5d: also rebuilds and hashes the arcade program (~15 s). With `ARCADE_REFERENCE_DIR/kinst.raw`: also hashes RAM snapshots.
- `gmake check-format`: runs pinned `clang-format` + `ruff` ([requirements-format.txt](../tools/dev/requirements-format.txt)). Pass `FIX=1` to auto-fix. Install steps: [Contributing](../CONTRIBUTING.md#set-up).
- CI runs shared core, N64, Linux, macOS, and Windows unit tests on PRs and pushes to `main`. Run `gmake test-unit-macos` locally on a Mac. For private release checks, see [RELEASING.md](../RELEASING.md#verify-the-release).

## T1 Refactor

Compares committed `HEAD` against branch base (or `BASE`/`HEAD` args). Exit codes via `tools/verify/refactor.py`: `0` (`SAME`), `1` (`DIFFERENT`), `2` (`NO VERDICT`).

Parts: `game` (N64 ROM + stripped ELF), `components` (component ELFs), `profiles` (6 diagnostic ROMs + ELFs), `macos` (macOS `.o` files).

```sh
gmake verify-refactor
gmake verify-refactor BASE=main HEAD=my-branch
python3 tools/verify/refactor.py --parts game macos
python3 tools/verify/refactor.py --keep /new/directory
```

Needs N64 SDK, desktop assets, Xcode, Python 3.12+, and `local.toml`. macOS comparison works with KI1 alone (checks full KI2 pack if present). Base hashes are cached; `HEAD` always builds.

- **Always ignored:** line numbers (`__LINE__=1`, except macOS C++), file names (`"f"`), debug info, N64 symbol names.
- **`--renames`:** also ignores assertion string literals / `__func__` in `__assert_func`, `debug_assert_func_f` (`ki_n64_fatal`), `__assert_rtn`, and compares linked macOS sections instead of `.o` files. Objective-C names, other `__func__` uses, and N64 opening module imports still diff. Use only for renames and note it in the PR.
- **Not covered:** Linux/Windows builds, desktop resources, tools, tests, compiler warnings.
- **Python syntax check:** `python3 tools/verify/python_syntax.py BASE [HEAD]` verifies unchanged AST across formatting/renames (`--allow added removed`, `--move OLD=NEW`). Still run moved scripts to check paths.

## T2 Fidelity

- `gmake verify-fidelity`: core AI tests, host checks, move/command matrices, and [arcade reference suite](../tests/reference/README.md) (needs desktop assets + `ARCADE_REFERENCE_DIR`). See [BUILD.md](../BUILD.md#fidelity-checks).
- `gmake synthetic-fidelity`: asset-free subset (7 core tests + 8 host checks) run on every PR in CI. Does not replace `verify-fidelity`.

## Compile without the assets

Builds against placeholder headers in `build/synthetic/` ([synthetic_inputs.py](../tools/ci/synthetic_inputs.py)) to verify compilation and linking on a fresh clone (non-playable; never overwrites real headers):

| Command | Builds |
| --- | --- |
| `gmake synthetic-linux` | Linux binary |
| `gmake synthetic-windows` | Windows binary (needs MinGW-w64 + `SDL2_SDK`) |
| `gmake synthetic-n64` | N64 game + component ELFs (needs N64 SDK; ROM packing needs assets) |

- Warnings: [warnings.mk](../warnings.mk). Pass `WERROR=1` to match CI (libdragon already treats most N64 warnings as errors).
- Run the CI N64 toolchain locally:

```sh
docker build -t ki-n64 -f tools/ci/n64.Dockerfile tools/ci
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/src" -w /src ki-n64 make synthetic-n64
```

Delete `build/synthetic` before switching back to host builds (container depfiles reference `/src`).

## T3 Ares, T4 Desktop, and T5 Console

- `gmake verify-n64-e2e` covers local P1 vs P2 matches, Arcade ladder, Practice including TJ Combo challenges, and `verify-n64-ending` (Eyedol KO, endings, credits skip, title return) in scripted Ares.
- `gmake verify-n64-startup`: verifies locked boot values on the running game.
- `gmake verify-n64-frames`: frame-by-frame baseline comparison.
- `gmake verify-macos-e2e`: checks presentation settings, app resources, and a 90-tick muted lab session through the native window (excludes ladder/endings).
- Details: [Test in Ares](../platform/n64/testing.md#test-in-ares) and [Verify on physical N64](../platform/n64/hardware.md#verify-on-physical-n64).

## N64 performance and size

Report Ares and console timings separately; compare a console only with itself.

| Level | Command | Use for |
| --- | --- | --- |
| Size | `gmake verify-n64-size` | ROM space / boot heap risks, distribution builds |
| P1 Ares | `gmake verify-n64-perf` | Gameplay timing risks (simulation, in-fight input, audio, rendering, loading) |
| P2 Console | Physical N64 replay (after Ares) | Hardware timing for audio, RSP, RDP, DMA |

`verify-n64-perf` checks [VS playback across the full ladder](../platform/n64/testing.md#ladder-vs-playback) and runs seeded fights on every arena against a baseline (any gameplay diff fails). `verify-n64-size` enforces SummerCart ROM ceiling and boot heap floor. See [Check speed and size](../platform/n64/testing.md#check-speed-and-size).
