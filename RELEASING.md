# Releasing

Merging a PR updates the repository. Downloads change when you publish a release. Choose one release track.

| Change | Version to update | What to publish |
| --- | --- | --- |
| Game | `KI_VERSION` in [version.mk](version.mk) | [Stable game release](#publish-the-game) with tag `vX.Y.Z` |
| Downloadable app or CLI | `BUILD` in [builder_version.py](tools/ki-builder/builder_version.py) | [Builder release](#publishing-a-builder-update) with the app and CLI for each platform |
| Repository CLI only | No release required | Users can run the updated script from their Git clone |

Since Beta 5, packaged Builders select the highest published stable game
version. A Builder update can still build game v1.0.1 using its
[compatibility files](docs/builder-development.md#game-source-selection).
For later games, keep the native scripts and Docker interface compatible
or ship a compatible Builder first.

## Choose the release commit

Update the version for the chosen track and merge to `main`. For Builder,
increment `BUILD` for each release. Leave `version.mk` alone for Builder-only
changes. Use `BETA = True` for a prerelease (`ki-builder-vX.Y.Z-beta.N`)
or `False` for a stable Builder (`ki-builder-vX.Y.Z`). Update the [download links](tools/ki-builder/README.md#download) in the same PR.

Start in a clean Mac checkout of `laphlaw/killer-instinct`.

```sh
git fetch origin main --tags
git switch --detach origin/main
git status --short
git log -1 --oneline
```

Choose **one** tag in the same shell.

```sh
# Game
tag="v$(awk '$1 == "KI_VERSION" {print $3}' version.mk)"
```

```sh
# Builder
tag="$(PYTHONPATH=tools/ki-builder python3 -c 'import builder_version; print(builder_version.TAG)')"
```

Check `echo "$tag"`. Both `git status --short` and `git tag --list "$tag"`
must be empty. To resume an existing release, use `git switch --detach "$tag"`
and skip tagging. Never move a published tag.

## Verify the release

Run release CI locally on a clean Mac checkout for both game and Builder releases. Do not dispatch or wait for GitHub Actions for release verification.

You'll need prepared [desktop assets](BUILD.md#make-the-assets) and [N64 tools and assets](platform/n64/setup.md), Docker + Compose running, [Ares QA](platform/n64/testing.md), and `RELEASE_INPUTS` pointing to an asset folder with v1.5d ROMs + both verified KI 2013 clips (`ANN_ComboUltra_1.wav`, `ANN_ComboBreaker.wav`).

```sh
gmake check-format
python3 tests/tools/test_docker_builder.py
RELEASE_INPUTS="/path/to/inputs" gmake verify-release
```

`verify-release` runs shared unit + integration tests (Eyedol boss moves/Ultra, projected hit effects, attract mode), macOS unit + packaged app tests, the full N64 suite and Builder's Docker ROM builds for both SummerCart64 and EverDrive (both voices + 2025 intro, size/heap limits, and 47 VS frames with zero audio gaps).

N64 E2E covers local P1 vs P2, Arcade ladder transitions, Practice including TJ Combo challenges, and the Eyedol ending through credits skip. The N64 checks also verify startup settings, size, [all 11 ladder VS movies against their timing baseline](platform/n64/testing.md#ladder-vs-playback) and fight performance in Ares.

- Optional extra desktop checks: `make verify-linux`, `make verify-windows`.
- Keep `build/verification/release.json` and `build/builder/rom-check.json` on the Mac. Tagging and Builder packaging check them against `HEAD`. Hardware testing is separate.

## Tag the verified commit

Run this once for the tag you selected above.

```sh
python3 tools/ki-builder/verify_release.py --check &&
git tag -a "$tag" -m "Killer Instinct $tag" HEAD &&
git push origin "refs/tags/$tag"
```

## Publish the game

1. In [GitHub Releases](https://github.com/laphlaw/killer-instinct/releases), publish a stable release for `vX.Y.Z` (Builder ignores bare tags, drafts, prereleases, and Builder tags). Never attach game data.
2. Reopen KI Builder and confirm the Build button shows the new version.
3. If a Docker interface change breaks older Builders, ship a compatible Builder first and set its integer `BUILD` in `tools/ki-builder/minimum-build.txt`.

## Publishing a Builder update

After [local release verification](#verify-the-release) and tagging, package
the same commit on each OS. Keep automatic PR checks enabled. Only use a
package from a PR if its commit matches the verified tag exactly.
Keep ROMs, user files, tool caches and private compiler bundles out of all downloads.

### Build and verify the Mac app and CLI

Use universal2 Python 3.13 with Tk on the clean tag checkout. The packaging
script generates an app-only ZIP. For release, put the app and CLI in
one ZIP and verify both after extraction.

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
  mkdir "$verify/package"
  ditto KI-Builder.app "$verify/package/KI-Builder.app"
  cp ki-build "$verify/package/"
  ditto -c -k --norsrc "$verify/package" "$verify/KI-Builder-macOS.zip"
  ditto -x -k "$verify/KI-Builder-macOS.zip" "$verify/unpacked"
  app="$verify/unpacked/KI-Builder.app"
  cli="$verify/unpacked/ki-build"
  cmp ki-build "$cli"
  for exe in "$app/Contents/MacOS/KI-Builder" "$cli"; do
    lipo "$exe" -verify_arch arm64 x86_64
  done
  codesign --verify --deep --strict "$app"
  codesign --verify --strict "$cli"
  "$cli" --help
  "$app/Contents/MacOS/KI-Builder" --check-package
  cp "$verify/KI-Builder-macOS.zip" KI-Builder-macOS.zip
)
```

### Windows and Linux

Follow [local packaging](docs/builder-development.md#packaging) on each host
from the same commit. In `build/builder/dist/`, archive just the app and CLI.

**Windows x64 (PowerShell)**

```powershell
Compress-Archive -LiteralPath KI-Builder.exe,ki-build.exe -DestinationPath KI-Builder-Windows-x64.zip
```

**Linux x86-64**

```sh
tar czf KI-Builder-Linux-x64.tar.gz KI-Builder ki-build
```

### Publish and verify downloads

Confirm the version in the app and `build/builder/release.json`. Extract
each archive and test the packaged app and CLI with a manual build using [your private inputs](N64.md).
Check the selected stable game version and output files. The Mac release
suite checks the Docker ROMs, so verify Native separately.

Collect the following files in `build/builder/dist/` on the Mac and generate
one checksum list from the repository root.

```sh
(
  set -e
  cd build/builder/dist
  shasum -a 256 KI-Builder-macOS.zip KI-Builder-Windows-x64.zip KI-Builder-Linux-x64.tar.gz > SHA256SUMS
  shasum -a 256 -c SHA256SUMS
)
```

Attach those three archives and `SHA256SUMS` to the Builder release. Mark betas
as prereleases. Verify the public downloads against the local files.

```sh
(
  set -e
  url="https://github.com/laphlaw/killer-instinct/releases/download/$tag"
  check=$(mktemp -d)
  for file in KI-Builder-macOS.zip KI-Builder-Windows-x64.zip KI-Builder-Linux-x64.tar.gz SHA256SUMS; do
    curl -q -fsSL "$url/$file" -o "$check/$file"
    cmp "build/builder/dist/$file" "$check/$file"
  done
  cd "$check"
  shasum -a 256 -c SHA256SUMS
)
```

When publishing, confirm that the [Builder download page](tools/ki-builder/README.md#download)
links to the three platform archives and checksums. Verify that the [Quick Start](README.md#quick-start)
and [N64 build guide](N64.md) work with the extracted packages.
