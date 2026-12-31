# Working on KI

Instructions for AI coding agents. People should read
[CONTRIBUTING.md](CONTRIBUTING.md), which these rules follow.

- Read [docs/code-layout.md](docs/code-layout.md) before moving code. Keep
  `core/` free of platform code and shared code free of N64 conditionals.
- Choose checks from [CONTRIBUTING.md](CONTRIBUTING.md#choose-the-tests)
  based on the current change, the behavior at risk and the user's request.
  Start with the smallest check that exercises that behavior. Stop when it
  answers the question. Expand coverage only for a specific remaining risk,
  a failure that needs investigation or a user request.
- Respect the user's testing limits throughout the task, including rebuilds.
  If they rule out regressions, skip broad suites and any aggregate target
  that runs them. If they ask for no tests, do not launch tests. Report any
  resulting verification gap. Never claim an unverified build passed.
- For a quick N64 pause fix, for example, try Start, navigation and resume
  in the affected mode in Ares. Reproduce intermittent failures with a few
  repetitions. A ROM rebuild alone does not call for the full controls,
  end-to-end, unit, formatting, performance or frame comparison suites.
- Preserve assertions and tests. Never weaken one to make a change pass.
- For game and Builder releases, follow [RELEASING.md](RELEASING.md#verify-the-release).
  Run CI locally on the Mac, including `gmake verify-release` on the exact
  release commit. Do not dispatch or wait for GitHub Actions for release
  verification. Leave automatic PR checks enabled.
- Report what you ran, what failed and what you could not run, with the reason.
  Many levels need game assets made from the arcade ROM. If they are missing,
  say so; do not substitute other files or guess at results.
- A change that claims no new behavior must pass `gmake verify-refactor` where
  it can run. If it reports `DIFFERENT`, test it as a behavior change.
- To build, follow [BUILD.md](BUILD.md) from the checkout that contains the
  change.
- Test N64 gameplay in Ares first. Check size when space or boot memory
  is at risk or when preparing a ROM for distribution. Choose performance
  or frame comparisons only when they address a specific risk in the change.
  Report Ares and physical hardware results separately and list relevant
  hardware checks still pending. Run hardware tests only with a ROM that
  passed in Ares, and only when asked.
- To test N64 code, use the first of these that fits: the
  [session hooks](platform/n64/diagnostics.md#add-a-diagnostic) to drive the whole
  game, an existing [diagnostic setting](platform/n64/diagnostics.md#build-profiles),
  or a component ROM that compiles only the files under test. Add a build flag
  only if none fits, and name it after the feature it enables, not the build.
- For physical N64 work, follow
  [Verify on physical N64](platform/n64/hardware.md#verify-on-physical-n64).
  For SummerCart installs, use the
  [N64 guide](platform/n64/cartridges.md#install-on-a-summercart64) and verify the
  exact ROM against its matching Ares receipt. After a temporary hardware test, restore the previous boot settings and
  verify the installed game ROM.
- If a maintainer-provided local runbook exists under
  `$XDG_CONFIG_HOME/ki-port/` (or `~/.config/ki-port/` if that is unset),
  follow it for that machine's hardware, power and connection procedures.
- Do not commit game data, files made from the arcade ROM, build outputs, or
  paths to a home folder. The sole exception for ROM-derived files is the
  numeric pose identifiers, offsets and keep masks in
  `platform/n64/assets/shadow_trail_profile.h`. Keep all calibration inputs,
  executables and intermediate outputs private.
