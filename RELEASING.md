# Releasing Killer Instinct and KI Builder

A stable release pairs a game source tag such as `v1.0.1` with a Mac builder
that downloads that exact commit. GitHub Actions checks Compose and runs the
builder tests. The [Windows beta](tools/ki-builder/README.md#windows-x64-beta)
is a separate Actions artifact. **Package the app on a Mac and publish the release manually.**
Pushing a tag does neither.

Use a clean checkout of `laphlaw/killer-instinct` with `origin` pointing to that
repository. Run each block from the repository root in the same Terminal window.
Stop if a command fails.

## Version the Builder separately

Set the app version in [builder_version.py](tools/ki-builder/builder_version.py).
Increase `BUILD` for every published package. With `BETA = True`, build 4 of
1.0.1 displays **KI Builder 1.0.1 Beta 4** and uses the GitHub prerelease tag
`ki-builder-v1.0.1-beta.4`. Set `BETA = False` for a stable Builder.
Keep `version.mk` for the game. A Builder-only fix can ship without changing it.

Build both apps from the same commit. Verify the version in the app header
and the game source commit in `build/builder/release.json`. Publish both
packages with their checksums under the Builder tag and verify public
downloads before updating the README links.

## 1. Choose the release commit

1. Set `KI_VERSION` in [version.mk](version.mk) in the release PR. Use the
   version number without the leading `v`.
2. Merge the PR into `main`. Review the checks on the merged commit and
   resolve release blockers before tagging.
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

## 2. Tag the merged commit

```sh
git tag -a "$tag" -m "Killer Instinct $tag" HEAD
git push origin "refs/tags/$tag"
```

## 3. Build and verify the Mac app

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

## 4. Publish on GitHub

1. Open [Releases](https://github.com/laphlaw/killer-instinct/releases)
   and choose **Draft a new release**. Select the existing tag from step 2.
2. Title it **Killer Instinct vX.Y.Z** using the actual version. Summarize
   changes, known issues and what was tested. Identify the ZIP as the Mac
   builder and mention that players supply their own arcade files.
3. Attach only `KI-Builder-macOS.zip` and `SHA256SUMS` from
   `build/builder/dist/`. Keep ROMs, recordings, generated game assets and
   machine-specific files private. GitHub supplies the source archives.
4. Review the draft and publish it as a stable release. Leave the earlier
   builder beta and its tag intact.

## 5. Verify the public download

Download both files without GitHub credentials and compare the public ZIP
with the local build.

```sh
(
  set -e
  url="https://github.com/laphlaw/killer-instinct/releases/download/$tag"
  check=$(mktemp -d)
  for file in KI-Builder-macOS.zip SHA256SUMS; do
    curl -q -fsSL "$url/$file" -o "$check/$file"
    cmp "build/builder/dist/$file" "$check/$file"
  done
  cd "$check"
  shasum -a 256 -c SHA256SUMS
)
```

Switch back to your working branch. In a follow-up PR against `main`, point the [quick start](README.md#quick-start) at the verified ZIP
URL and remove the beta label for a stable release. Keep the filename
`KI-Builder-macOS.zip` consistent across releases.
