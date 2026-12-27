# Contributing

Thanks for helping. This page covers setup, which tests to run and what a pull
request needs. See the [release guide](RELEASING.md) to publish a new version.

## Set up

Install GNU Make 4.3 or newer, a C compiler and Python 3.12 or newer.

| System | Install |
| --- | --- |
| macOS | Xcode command line tools, and GNU Make with `brew install make` (run it as `gmake`) |
| Linux | GCC or Clang, `make`, `pkg-config` and the SDL2 development package |
| Windows | MSYS2 UCRT64 with `make`, `python`, `gcc`, `pkgconf` and `sdl2-compat`, as CI does |

To check a new host setup, run the unit tests. Where GNU Make is named
`make`, use that name for the host-side commands.

```sh
gmake test-unit
```

Install the pinned formatters once:

```sh
python3 -m venv build/format-tools
build/format-tools/bin/pip install -r tools/dev/requirements-format.txt
```

For a playable build, [prepare the assets from your arcade ROM](BUILD.md#make-the-assets).
You can [check compilation](docs/testing.md#compile-without-the-assets)
with placeholder headers. For N64 work, set up the
[N64 toolchain](platform/n64/setup.md#local-prerequisites).

## Learn the code

- [Code layout](docs/code-layout.md) shows where each part lives and the rules
  for moving code.
- The [glossary](docs/glossary.md) explains arcade terms, tick order and actor
  fields.
- `core/` must not depend on a platform. Shared code has no N64 conditionals.
  An N64 version of a shared piece goes in a policy header; see
  [Includes](docs/code-layout.md#includes).

## Choose the tests

Identify what could break in the current change. Start with the smallest
check that can catch it. Use the [testing guide](docs/testing.md) to expand
coverage when a shared path, an unexpected result or the requested scope
calls for it. These are choices for local work. CI runs independently.

| Change | Start with | Expand when |
| --- | --- | --- |
| Documentation | Review the diff, links and examples | A changed command or example needs verification |
| C or Python formatting | Check the edited files with the pinned formatter | Use `gmake check-format` for a wider formatting change |
| Source refactor | T1 for a claim of identical compiled behavior, or `python3 tools/verify/python_syntax.py main` for Python formatting alone | If T1 reports `DIFFERENT`, test the affected behavior |
| Tool or asset packer | Exercise the changed operation on a representative input | Check downstream readers when output changes |
| Shared combat or runtime | Affected unit cases or a focused replay | Use the broader T0 suite for shared dependencies and T2 for arcade fidelity risks |
| Desktop or N64 feature | Exercise the changed path on the affected platform, using Ares first for N64 | Use T3 or T4 end-to-end coverage for changes spanning several flows |
| N64 assets, memory or rendering | Check the affected scene or resource budget | See [N64 performance rules](#n64-performance-rules) for size, timing and visual comparisons |

For example, a pause menu fix calls for opening, navigating and resuming
in the affected mode. Include a controller suite if the change also alters
shared input handling. Reuse results for an unchanged artifact.

## Formatting

```sh
PATH="$PWD/build/format-tools/bin:$PATH" gmake check-format
PATH="$PWD/build/format-tools/bin:$PATH" gmake check-format FIX=1
```

The first command checks. The second applies the formatting. C follows
[.clang-format](.clang-format) and Python follows [ruff.toml](ruff.toml). Keep
formatting changes in their own commits, apart from changes in behavior.

## Refactors must build the same program

For a refactor, run `gmake verify-identical` to compare builds of your base
and current commits. It compares the N64 game, component and diagnostic
builds and the macOS objects, ignoring line numbers and debug information.
If it reports `DIFFERENT`, run the checks for a behavior change. See
[T1 Identical](docs/testing.md#t1-identical).

This check needs the game assets and the N64 toolchain, so maintainers
run it for outside pull requests.

## N64 performance rules

The N64 game runs close to its limits. No change may make it slower. The ROM
must fit below the SummerCart menu, and the heap left at boot must stay above
its floor; other growth is reported as a warning.

- Use `gmake verify-n64-size` when ROM space or boot heap is at risk,
  or for a distribution build. Use `gmake verify-n64-perf` for a specific
  gameplay timing risk and `gmake verify-n64-frames` for a rendering change
  expected to preserve the picture. Menu work alone rarely needs either sweep.
- For hardware-specific risks in audio, RSP, RDP or DMA code, identify the
  console check needed. Run it only when requested, after Ares verification.
- Report Ares and console results separately. Ares timing is not console timing.
  Compare a console only with itself, and list any console checks still pending.
- Keep the values the game boots with. They gave the best frame rate and are
  locked in [startup_values.json](platform/n64/tests/startup_values.json). The
  unit tests check the source against that file.

To test N64 code, use the first of these that fits:

1. [Session hooks](platform/n64/diagnostics.md#add-a-diagnostic) to drive the whole
   game.
2. An existing [diagnostic setting](platform/n64/diagnostics.md#build-profiles).
3. A component ROM that compiles only the files under test.

Add a build flag only if none fits. Name it after the feature it enables, not
the build. `platform/n64/tools/audit_conditionals.py --check` rejects a new flag
without a recorded reason.

## Pull requests

- Keep each pull request to one purpose. Split large work into a series.
- Write commit subjects in the imperative, such as "Name the combo fields by
  meaning". Explain why in the body.
- Do not weaken or delete an assertion or a test to make a change pass. If an
  expected result really changed, update the fixture and explain why.
- Do not commit game data, files made from the arcade ROM, build outputs, or
  paths to your home folder. `gmake test-unit` rejects home folder paths.
- In the description, list the checks you ran, their results and any relevant
  gaps. Include size, P1 and console results when applicable.
- Update the docs when you change a command, a folder or a rule they describe.

## License

By contributing, you agree that your contribution is released under the
[MIT License](LICENSE).
