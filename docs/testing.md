# Testing

Use the [contributor test table](../CONTRIBUTING.md#choose-the-tests) to
choose checks for the affected behavior. Record results and relevant gaps in
the pull request. The levels below are independent options.

| Level | Command | Run it for | Fresh clone |
| --- | --- | --- | --- |
| T0 Unit | `gmake test-unit` and `gmake check-format` | Broad unit coverage or repository-wide formatting, as needed | Yes |
| T1 Refactor | `gmake verify-refactor` | Behavior-preserving source changes. If artifacts differ, use the checks for a behavior change | No |
| T2 Fidelity | `gmake verify-fidelity` | Arcade fidelity risks in shared code | Part, as `gmake synthetic-fidelity` |
| T3 Ares | `gmake verify-n64-e2e` or `gmake verify-n64-frames` | Multiple N64 flows or unchanged rendering, respectively | No |
| T4 Desktop | `gmake verify-macos-e2e`, `verify-linux-e2e` or `verify-windows-e2e` | Changes spanning desktop flows | No |
| T5 Console | A scripted replay on a physical N64 | Requested hardware validation after Ares | No |

The fresh-clone column shows which checks run with repository inputs alone.
Other checks need game assets, private captures or an emulator. See
[Compile without the assets](#compile-without-the-assets) for CI-style builds.

## T0 Unit

`gmake test-unit` builds and runs the shared core tests, the N64 host tests and
the tests for the platform you are on. `PLATFORM=core`, `n64`, `macos`, `linux`
or `windows` runs the core tests and that one platform's tests. The suites are
in [tests/unit/suites.mk](../tests/unit/suites.mk). They compile against the
[synthetic headers](#compile-without-the-assets), even in a checkout that has
the real tables. They also check that no tracked file holds a home folder path,
that `core/` and `runtime/` contain no desktop code, and that the stage tables
agree. With `ARCADE_ROM_DIR` set to a
folder holding the v1.5d boot ROM, they also rebuild the arcade program from
it and check its hash, which adds about 15 seconds. If that folder's
`ki-l15d.u98` is another known version, the check is skipped with a message
naming it. An unknown or damaged dump fails the check. With that program in `build/arcade` and `kinst.raw` in
`ARCADE_REFERENCE_DIR`, they also check the hashes of the RAM snapshots built
from them.

`gmake check-format` checks C with clang-format and Python with ruff, at the
versions in
[requirements-format.txt](../tools/dev/requirements-format.txt). `FIX=1`
applies the formatting. The [README](../README.md#quick-start) shows how to
install the tools.

CI runs shared core, N64, Linux, macOS and Windows unit tests on pull
requests and pushes to main. Run `gmake test-unit-macos` locally on a Mac.
For the full private release checks, follow [RELEASING.md](../RELEASING.md#verify-the-release).

## T1 Refactor

`gmake verify-refactor` builds the commit where your branch left `main` and
your current commit, then compares the results. It ends with `SAME` (exit status
0), `DIFFERENT` (1) or `NO VERDICT` (2). `gmake` itself exits with 2 for both
failures, so scripts should run `tools/verify/refactor.py` directly.

| Part | What must match |
| --- | --- |
| `game` | The N64 ROM and its stripped ELF |
| `components` | The stripped ELF of every N64 component ROM |
| `profiles` | The ROM and stripped ELF of six N64 diagnostic builds |
| `macos` | Every macOS object file |

```sh
gmake verify-refactor
gmake verify-refactor BASE=main HEAD=my-branch
python3 tools/verify/refactor.py --parts game macos
python3 tools/verify/refactor.py --keep /new/directory
```

It needs the [N64 prerequisites](../platform/n64/setup.md#local-prerequisites),
the arcade captures that [desktop assets](../BUILD.md#desktop-assets) use, Xcode,
and Python 3.12 or newer. The macOS comparison works with KI1 alone.
If KI2 stage files are present in this checkout or the main checkout,
the packager checks the whole pack. Configure arcade inputs in `local.toml`.
Only committed files are compared. Each run builds in its own temporary
directory, so runs can overlap.
The hashes of every build are cached, and a later run reuses them for its base.
The head is always built.

A difference lists the object files behind it. To look further, pass `--keep` and
compare the two output directories.

### What it ignores

- **Always:** line numbers, source file names, debug information and, in the N64
  parts, symbol names. `__LINE__` is 1, and `__FILE__` and `__FILE_NAME__` are
  `"f"`, so code that uses a line number as a value is compared with 1. C++ in the
  macOS build keeps real line numbers, because the C++ library needs them.
- **With `--renames`:** also the text an assertion prints. This is the expression
  and function name passed to `__assert_func`, `debug_assert_func_f` (also used by
  `ki_n64_fatal`) and `__assert_rtn`, and only when they are string literals or
  `__func__`. A message joined to a condition, as in `assert(ok && "message")`,
  is part of that expression. The condition itself and the formatted message of
  `assertf` are compared. The macOS part compares the sections of the linked
  executable instead of the objects, because objects contain symbol names.

Run `--renames` only for changes that rename things, and say so in the report.

A few renames still show as different. They are names the program contains:
Objective-C classes and methods, other uses of `__func__`, and functions that the
N64 opening modules import.

### What it does not cover

Linux and Windows builds, desktop resources, tools, tests and compiler warnings.
Both sides use this machine's compilers, SDK and prepared media, so a `SAME`
result says nothing about a change to those.

### Python formatting and moves

`python3 tools/verify/python_syntax.py BASE [HEAD]` checks that every changed
`.py` file still has the same syntax tree, following renames. It ignores
comments, layout and docstring indentation. Added and removed files fail unless
`--allow added removed` is given. `--move OLD=NEW` pairs files that Git does not
see as a rename. A moved script can have the same syntax and still look for files
in the wrong place, so run it too.

## T2 Fidelity

`gmake verify-fidelity` runs the core AI tests, the host checks, the move and
command matrices and the [arcade reference suite](../tests/reference/README.md).
It needs the prepared desktop assets and `ARCADE_REFERENCE_DIR`. See
[fidelity checks](../BUILD.md#fidelity-checks).

`gmake synthetic-fidelity` runs the part that needs no arcade data: seven core
tests, built against the [synthetic headers](#compile-without-the-assets), and
eight host checks. The other core tests, host checks, matrices and the
reference suite compare against arcade data, so they cannot run without it.
Two host checks also need macOS. CI runs this part on every pull request; it
does not replace `verify-fidelity`.

## Compile without the assets

The games include headers made from the arcade ROM. These targets compile
against stand-ins for them, so a fresh clone can check that the code builds:

| Command | Builds |
| --- | --- |
| `gmake synthetic-linux` | The Linux program |
| `gmake synthetic-windows` | The Windows program, with MinGW-w64 and `SDL2_SDK` as in [BUILD.md](../BUILD.md#windows) |
| `gmake synthetic-n64` | The N64 game ELF and every component ELF, with the [N64 toolchain](../platform/n64/setup.md#local-prerequisites). Packing the ROM needs the assets |

[synthetic_inputs.py](../tools/ci/synthetic_inputs.py) writes the stand-ins to
`build/synthetic/`. Each declares the names, types and sizes the code uses and
holds only zeros or made-up offsets, so the programs cannot play. They never
replace a real header in `build/generated` or `core/generated`, and the targets
skip the rules that would regenerate a private header. Passing means the code
compiles and links; it says nothing about behavior.

The project's own code compiles with the warnings in
[warnings.mk](../warnings.mk); code from elsewhere keeps its own. CI passes
`WERROR=1`, which makes them errors. Pass it too to check a change before you
push it, for example `gmake synthetic-linux WERROR=1`. The N64 build already
fails on most warnings, as libdragon sets it to.

CI runs all three, and `synthetic-fidelity`, on every pull request. The N64 job
also builds the scenery sampler ROM, which needs no arcade data, without
booting it. It builds the pinned toolchain from
[n64.Dockerfile](../tools/ci/n64.Dockerfile) and keeps it in the Actions
cache. The first build after the cache expires takes about 45 minutes. To use the same toolchain locally:

```sh
docker build -t ki-n64 -f tools/ci/n64.Dockerfile tools/ci
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/src" -w /src ki-n64 make synthetic-n64
```

The container's dependency files name `/src` paths, so remove
`build/synthetic` before building the same target on the host.

## T3 Ares and T5 Console

`gmake verify-n64-e2e` builds the game and plays controls, the arcade ladder and
practice mode in an Ares build that takes scripted input. It then runs
`verify-n64-ending` on a diagnostic ROM to check the Eyedol knockout, both
ending sequences, credits skip and return to title.
`gmake verify-n64-startup` reads the locked startup values from the running
game. `gmake verify-n64-frames` compares every presented frame with a baseline.
See [Test in Ares](../platform/n64/testing.md#test-in-ares).

For T4, `gmake verify-macos-e2e` checks presentation settings, app resources
and a 90-tick muted lab session through the native window. It checks frame
output, error counters and PNG capture. Ladder and ending transitions are
outside this smoke test.

T5 runs the same scripted replay on a physical N64, with a ROM that already
passed in Ares. Follow
[Verify on physical N64](../platform/n64/hardware.md#verify-on-physical-n64).

## N64 performance and size

No change may make the N64 game slower or larger without a stated reason.
Performance has two levels. Report them separately, because Ares timing is not
console timing.

| Level | Command | Run it for |
| --- | --- | --- |
| Size | `gmake verify-n64-size` | ROM space or boot heap risks and distribution builds |
| P1 Ares | `gmake verify-n64-perf` | Specific timing risks during gameplay |
| P2 Console | The same ROM on a physical N64, after Ares verification | Requested hardware timing checks for audio, RSP, RDP or DMA |

`verify-n64-perf` applies to simulation, input during play, and the audio,
rendering and loading paths exercised during play. Menu presentation,
documentation and diagnostic text alone skip this sweep.

`verify-n64-perf` plays seeded fights on every arena and compares frame rate
and frame times with a baseline. Any gameplay difference fails.
`verify-n64-size` warns about growth and checks that the ROM fits below the
SummerCart menu and the boot heap stays above its floor. See
[Check speed and size](../platform/n64/testing.md#check-speed-and-size).
On a console, compare a console only with itself.
