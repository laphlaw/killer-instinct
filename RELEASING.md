# Releasing Killer Instinct and KI Builder

Game and Builder releases are independent. Starting with Beta 5, packaged
Builders automatically select the highest published stable game version.
A game release needs no new Builder package when the build interface is unchanged.

Use a clean checkout of `laphlaw/killer-instinct` with `origin` pointing to that
repository. Run each block from the repository root in the same Terminal window.
Stop if a command fails.

## 1. Choose the release commit

1. Set `KI_VERSION` in [version.mk](version.mk) in the release PR. Use the
   version number without the leading `v`.
2. Merge the PR into `main`. Verify the merged commit locally before tagging.
3. Fetch the merged commit and confirm the printed tag and commit are correct.

```sh
git fetch origin main --tags
git switch --detach origin/main
git status --short
git log -1 --oneline
tag="v$(awk '$1 == "KI_VERSION" {print $3}' version.mk)"
echo "$tag"
git tag --list "$tag"
```

Both `git status --short` and `git tag --list "$tag"` should be empty for a
new release. If resuming an existing tag, check it out with
`git switch --detach "$tag"` and skip step 2. Never move a published tag.

## Verify the release

Run release CI locally on a clean Mac checkout for both the game and Builder.
Do not dispatch or wait for GitHub Actions for release verification.
Automatic PR and main checks continue independently.
Run `gmake check-format` and `python3 tests/tools/test_docker_builder.py`
before the required `gmake verify-release` run below.
Prepare game assets and toolchains per [BUILD.md](BUILD.md), start Docker
with Compose and install the [Ares QA build](platform/n64/testing.md).
Point `RELEASE_INPUTS` at the same private asset folder you use in KI Builder.
The release check searches subfolders and ZIPs for the v1.5d arcade files
and requires both recognized KI 2013 recordings (`ANN_ComboUltra_1.wav` and
`ANN_ComboBreaker.wav`). Matching filenames alone are insufficient.

```sh
RELEASE_INPUTS="/path/to/inputs" gmake verify-release
```

The shared integration tests cover Eyedol's boss moves and Ultra finish,
projected hit effects and attract mode. The command also runs shared unit
tests, macOS unit and packaged app tests, and the full N64 suite. This includes
controls, ladder, practice, the scripted Eyedol ending through credits skip
and title, startup settings, size and Ares performance. It also builds
SummerCart64 and EverDrive ROMs through Builder’s Docker path with both
voices and the 2025 intro. Both must meet ROM and boot heap limits and play
all 47 VS frames without audio gaps through to active combat.

macOS is the required desktop build. Run `make verify-linux` or
`make verify-windows` separately for additional coverage. Ordinary builds
and public CI skip the full release run. CI runs asset-free unit tests on
Linux, macOS and Windows.

Keep `build/verification/release.json` and `build/builder/rom-check.json` on
the Mac. The tag commands below and tagged Builder packaging check these
local results against HEAD. A new commit requires fresh results on the
Mac. These checks rely on trusted local files. Creating tags or publishing
directly on GitHub bypasses them. Hardware testing remains separate.

## 2. Tag the merged commit

```sh
python3 tools/ki-builder/verify_release.py --check &&
git tag -a "$tag" -m "Killer Instinct $tag" HEAD &&
git push origin "refs/tags/$tag"
```

## 3. Publish the game

In [GitHub Releases](https://github.com/laphlaw/killer-instinct/releases),
publish a stable release for the exact `vX.Y.Z` tag. Summarize changes, tests
and known issues. GitHub provides the source archives. Keep game data private.

Builder ignores bare tags, drafts, prereleases and Builder tags. Reopen Builder
and check that the button shows the new game version. A build verifies the
source ZIP against the tag’s commit and checks `version.mk`.

If a game changes the Docker interface in a way that breaks older Builders,
ship a compatible Builder first. In the game commit, put its integer `BUILD`
in `tools/ki-builder/minimum-build.txt`. Beta 5 and later will stop before
running Docker and tell the user to update if the requirement is unmet.

## Publishing a Builder update

Set the app version in [builder_version.py](tools/ki-builder/builder_version.py).
Increase `BUILD` for every published package. With `BETA = True`, build 5 of
1.0.1 displays **KI Builder 1.0.1 Beta 5** and uses the GitHub prerelease tag
`ki-builder-v1.0.1-beta.5`. Set `BETA = False` for a stable Builder.
Keep `version.mk` for the game. A Builder-only fix can ship without changing it.

Build both apps from the same commit. Verify the version in the app header
and the game source commit in `build/builder/release.json`. Publish both
packages with their checksums under the Builder tag and verify public
downloads before updating the README links.

[Verify the release](#verify-the-release) on that commit. From a clean checkout
of that commit, create the Builder tag once. Never move an existing tag.

```sh
tag="$(PYTHONPATH=tools/ki-builder python3 -c 'import builder_version; print(builder_version.TAG)')"
python3 tools/ki-builder/verify_release.py --check &&
git tag -a "$tag" -m "$tag" HEAD &&
git push origin "refs/tags/$tag"
```

### Build and verify the Mac app

Use a universal2 Python 3.13 installation with Tk. The packager reads the
working tree for the app and Git HEAD for the source archive. Keep the
checkout clean and on the tag throughout packaging.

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

The checks verify both CPU architectures, the app signature, window startup
and the pinned source download. They do not build a ROM or notarize the app.
For an end-to-end check, open the extracted app and follow the
[Mac quick start](README.md#quick-start) with your own arcade files.
Back up any ROM you want to keep before accepting a replacement. Record which cartridges and Macs were tested.

### Publish both apps

Use a Windows package built from the same commit. If an automatic PR build
already produced that artifact, it can be reused. Otherwise follow the
[Windows packaging steps](.github/workflows/rom-builder.yml) on a Windows machine.
Verify its checksum and place `KI-Builder.exe` in `build/builder/dist/` beside
the Mac ZIP. Generate a combined checksums file before uploading.

```sh
(cd build/builder/dist && shasum -a 256 KI-Builder-macOS.zip KI-Builder.exe > SHA256SUMS)
```

Attach both packages and `SHA256SUMS` to the Builder release. Mark beta
releases as prereleases. Leave earlier versions intact.

### Verify public downloads

Download all three files without GitHub credentials and compare them with the local build.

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

Switch back to your working branch. In a follow-up PR against `main`, point the [quick start](README.md#quick-start) at the verified download
URLs and remove the beta label for a stable release. Keep the filename
`KI-Builder-macOS.zip` consistent across releases.
