# Releasing

Game and Builder releases are independent. Starting with Beta 5, packaged Builders automatically pick the highest published stable game tag (`vX.Y.Z`); a game release needs no new Builder unless the Docker interface changes.

Run from a clean Mac checkout of `laphlaw/killer-instinct`.

## 1. Choose the release commit

1. Set `KI_VERSION` in [version.mk](version.mk) (no leading `v`) and merge to `main`.
2. Verify clean tree and unused tag:

```sh
git fetch origin main --tags
git switch --detach origin/main
git status --short
git log -1 --oneline
tag="v$(awk '$1 == "KI_VERSION" {print $3}' version.mk)"
echo "$tag"
git tag --list "$tag"
```

Both `git status --short` and `git tag --list "$tag"` must be empty. (Resuming a tag: `git switch --detach "$tag"` and skip tagging. Never move a published tag.)

## Verify the release

Run release CI locally on a clean Mac checkout for both game and Builder releases. Do not dispatch or wait for GitHub Actions for release verification.

Prerequisites: prepared assets/toolchains ([BUILD.md](BUILD.md)), Docker + Compose running, [Ares QA](platform/n64/testing.md), and `RELEASE_INPUTS` pointing to an asset folder with v1.5d ROMs + both verified KI 2013 clips (`ANN_ComboUltra_1.wav`, `ANN_ComboBreaker.wav`).

```sh
gmake check-format
python3 tests/tools/test_docker_builder.py
RELEASE_INPUTS="/path/to/inputs" gmake verify-release
```

`verify-release` runs shared unit + integration tests (Eyedol boss moves/Ultra, projected hit effects, attract mode), macOS unit + packaged app tests, the full N64 suite and Builder's Docker ROM builds for both SummerCart64 and EverDrive (both voices + 2025 intro, size/heap limits, and 47 VS frames with zero audio gaps).

N64 E2E covers local P1 vs P2, Arcade ladder transitions, Practice including TJ Combo challenges, and the Eyedol ending through credits skip. The N64 checks also verify startup settings, size, [all 11 ladder VS movies against their timing baseline](platform/n64/testing.md#ladder-vs-playback) and fight performance in Ares.

- Optional extra desktop checks: `make verify-linux`, `make verify-windows`.
- Keep `build/verification/release.json` and `build/builder/rom-check.json` on the Mac; tagging and Builder packaging check them against `HEAD`. Hardware testing is separate.

## 2. Tag and publish the game

```sh
python3 tools/ki-builder/verify_release.py --check &&
git tag -a "$tag" -m "Killer Instinct $tag" HEAD &&
git push origin "refs/tags/$tag"
```

1. In [GitHub Releases](https://github.com/laphlaw/killer-instinct/releases), publish a stable release for `vX.Y.Z` (Builder ignores bare tags, drafts, prereleases, and Builder tags). Never attach game data.
2. Reopen KI Builder and confirm the Build button shows the new version.
3. If a Docker interface change breaks older Builders, ship a compatible Builder first and set its integer `BUILD` in `tools/ki-builder/minimum-build.txt`.

## Publishing a Builder update

1. Update [builder_version.py](tools/ki-builder/builder_version.py) (`BUILD` increments every release; `BETA = True` → prerelease tag `ki-builder-vX.Y.Z-beta.N`, `BETA = False` → stable). `version.mk` stays untouched for Builder-only fixes.
2. Run [Verify the release](#verify-the-release) on that commit, then tag once:

```sh
tag="$(PYTHONPATH=tools/ki-builder python3 -c 'import builder_version; print(builder_version.TAG)')"
python3 tools/ki-builder/verify_release.py --check &&
git tag -a "$tag" -m "$tag" HEAD &&
git push origin "refs/tags/$tag"
```

### Build and verify the Mac app

Needs universal2 Python 3.13 with Tk on the clean tag checkout:

```sh
(
  set -e
  test -z "$(git status --porcelain)"
  test "$(git rev-parse HEAD)" = "$(git rev-parse "$tag^{commit}")"
  python3 -m venv build/builder-venv
  source build/builder-venv/bin/activate
  python3 -m pip install -r tools/ki-builder/requirements.txt
  python3 tests/tools/test_docker_builder.py
  GITHUB_REF="refs/tags/$tag" python3 tools/ki-builder/package_builder.py
  cd build/builder/dist
  verify=$(mktemp -d)
  ditto -x -k KI-Builder-macOS.zip "$verify"
  app="$verify/KI-Builder.app"
  lipo "$app/Contents/MacOS/KI-Builder" -verify_arch arm64 x86_64
  codesign --verify --deep --strict "$app"
  "$app/Contents/MacOS/KI-Builder" --check-package
  shasum -a 256 KI-Builder-macOS.zip > SHA256SUMS
  shasum -a 256 -c SHA256SUMS
)
```

Verify the header version and `build/builder/release.json`, and run a manual E2E build ([KI Builder](tools/ki-builder/README.md#download)).

### Publish and verify both apps

Place the matching-commit `KI-Builder.exe` (from automatic PR artifact or [.github/workflows/rom-builder.yml](.github/workflows/rom-builder.yml)) in `build/builder/dist/` beside `KI-Builder-macOS.zip`:

```sh
(cd build/builder/dist && shasum -a 256 KI-Builder-macOS.zip KI-Builder.exe > SHA256SUMS)
```

Attach `KI-Builder-macOS.zip`, `KI-Builder.exe`, and `SHA256SUMS` to the GitHub release (mark betas as prerelease), then verify public downloads:

```sh
(
  set -e
  url="https://github.com/laphlaw/killer-instinct/releases/download/$tag"
  check=$(mktemp -d)
  for file in KI-Builder-macOS.zip KI-Builder.exe SHA256SUMS; do
    curl -q -fsSL "$url/$file" -o "$check/$file"
    cmp "build/builder/dist/$file" "$check/$file"
  done
  cd "$check"
  shasum -a 256 -c SHA256SUMS
)
```

In a follow-up PR to `main`, update the download URLs in [tools/ki-builder/README.md](tools/ki-builder/README.md#download) (and remove beta labels for stable). Keep `KI-Builder-macOS.zip` consistent.
