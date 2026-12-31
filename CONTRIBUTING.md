# Contributing

Build guides for the [Nintendo 64 port](N64.md) and [native PC port](BUILD.md).

[Code layout](docs/code-layout.md) · [Glossary](docs/glossary.md) · [Testing](docs/testing.md) · [Builder development](docs/builder-development.md) · [Releasing](RELEASING.md)

## Set up

Needs GNU Make 4.3+, a C compiler, and Python 3.12+.

| OS | Packages |
| --- | --- |
| macOS | Xcode CLT, `brew install make` (run as `gmake`) |
| Linux | GCC or Clang, `make`, `pkg-config`, SDL2 dev package |
| Windows | MSYS2 UCRT64: `make`, `python`, `gcc`, `pkgconf`, `sdl2-compat` |

Run unit tests (no game assets needed; use `make` where GNU Make is named `make`):

```sh
gmake test-unit
```

Install pinned formatters once:

```sh
python3 -m venv build/format-tools
build/format-tools/bin/pip install -r tools/dev/requirements-format.txt
```

Next: [make assets](BUILD.md#make-the-assets), [compile without assets](docs/testing.md#compile-without-the-assets), or [N64 SDK setup](platform/n64/setup.md#local-prerequisites).

## Code rules

- Read [Code layout](docs/code-layout.md) before moving files and [Glossary](docs/glossary.md) for arcade terms/state.
- `core/` must not depend on platform code.
- Shared code has no N64 `#ifdef`s; use a policy header ([Includes](docs/code-layout.md#includes)).

## Choose the tests

Start with the smallest check that covers the change. Expand only for remaining risk or failures. See [Testing](docs/testing.md) for details.

| Change | Start with | Expand when |
| --- | --- | --- |
| Docs | Review diff, links, examples | Changed command needs verification |
| Formatting | Pinned formatter on edited files | `gmake check-format` for wide changes |
| Refactor (no behavior change) | `gmake verify-refactor` (or `python3 tools/verify/python_syntax.py main` for Python formatting) | `DIFFERENT` → test as behavior change |
| Tool / asset packer | Run changed operation on sample input | Check downstream readers if output changed |
| Shared combat / runtime | Affected unit cases or focused replay | T0 for shared deps; T2 for arcade fidelity |
| Desktop / N64 feature | Exercise changed path (Ares first for N64) | T3/T4 E2E for multi-flow changes |
| N64 assets / memory / rendering | Check affected scene or budget | [N64 performance rules](#n64-performance-rules) |

## Formatting

```sh
PATH="$PWD/build/format-tools/bin:$PATH" gmake check-format
PATH="$PWD/build/format-tools/bin:$PATH" gmake check-format FIX=1
```

Config: [.clang-format](.clang-format) (C), [ruff.toml](ruff.toml) (Python). Keep formatting commits separate from behavior changes.

## Refactors must build the same program

`gmake verify-refactor` compares N64 game/component/diagnostic builds and macOS objects against the branch base (ignoring debug info). Needs game assets and the N64 toolchain (maintainers run it for external PRs). See [T1 Refactor](docs/testing.md#t1-refactor).

## N64 performance rules

- Don't regress frame rate. ROM must fit below the SummerCart menu; boot heap must stay above its floor.
- Run `gmake verify-n64-size` when space/boot heap is at risk or for distribution builds; `verify-n64-perf` for timing risk; `verify-n64-frames` for rendering refactors.
- Identify console checks for audio/RSP/RDP/DMA risks; run on hardware only after Ares passes and when requested. Report Ares and console timings separately.
- Keep boot defaults in sync with [startup_values.json](platform/n64/tests/startup_values.json) (checked by unit tests).

For N64 testing, pick the first option that fits:
1. [Session hooks](platform/n64/diagnostics.md#add-a-diagnostic)
2. Existing [diagnostic profile](platform/n64/diagnostics.md#build-profiles)
3. Component ROM compiling only the files under test

Only add a new build flag if none fits; name it after the feature. `platform/n64/tools/audit_conditionals.py --check` enforces recorded reasons.

## Pull requests

- One purpose per PR. Imperative commit subjects; explain why in the body.
- Never weaken or delete assertions/tests to pass. If expected output changed, update the fixture and explain why.
- Do not commit game data, ROM-derived files, build outputs, or home directory paths (`gmake test-unit` rejects home paths).
  The only ROM-derived file allowed is [the N64 shadow lookup table](platform/n64/assets/shadow_trail_profile.h).
  This exception covers numeric pose identifiers, record offsets and keep masks only.
  See [shadow calibration](platform/n64/renderer.md#shadow-trail-calibration).
- List checks run, results, and gaps in the PR description.
- Update docs when commands, paths, or rules change.

## License

Contributions are licensed under the [MIT License](LICENSE).
