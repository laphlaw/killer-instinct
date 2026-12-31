# Rebuild the Apple Silicon N64 toolchain

This recipe builds GCC and G++ 16.2.0, Binutils 2.45 and Newlib
4.4.0.20231231 for `mips64-elf`. It includes the source of all four
non-system macOS libraries used by the packaged compiler. It never copies an
installed SDK or compiler. The [runtime guide](USAGE.md) explains how to use
the extracted binary. See [NOTICES.md](NOTICES.md) for the license inventory.

The recipe configures the same VR4300 multiply workaround and hardware
floating-point defaults used by RealityDevKit for the o64 ABI. Stock GCC
16.2.0 without these defaults produces a different libdragon archive.
The Newlib configuration follows the shipped Linux and Windows headers.
It supports long long integers and omits the optional C99 format extensions.

## Rebuild from the source archive

Use a native Apple Silicon shell, Apple developer tools with Clang and macOS SDK,
Python 3.12 or newer, GNU Make, GNU sed and Texinfo. The build looks for the
three GNU utilities under the default Apple Silicon Homebrew prefix. The tools
can be installed separately with `brew install make gnu-sed texinfo`.
Build on macOS 26 with several GB of temporary space. The source kit records
the original system and tool versions in `BUILD.txt`.

From the extracted source kit, run the following in one shell. These steps
work offline with the prerequisites in place. Use a new output directory.

```sh
shasum -a 256 -c SHA256SUMS
work=$(mktemp -d /private/tmp/n64-gcc.XXXXXXXX)
env -i PATH=/usr/bin:/bin WORK="$work" /bin/bash ./build.sh
python3 package.py "$work" distfiles ./output
(cd output && shasum -a 256 -c SHA256SUMS)
```

The work directory contains the extracted projects, build products and a
private installation under `prefix/`. Run the packaging command only after
the build succeeds. The package step changes Mach-O library paths, signs
locally, checks dependencies and runs the compile/link test. It creates a
runtime tarball, a matching source tar and SHA-256 file. Unpack the runtime
and follow its README to test it after moving it. You may remove the private
build directory afterwards. Timestamps, signatures, tool versions, build
prefixes and debug metadata can vary between builds.

For local library modifications, edit the relevant source, repack the
distfile and update its hash in `sources.txt`. Use a fresh build directory
and the same build and package commands. This also rebuilds dependent
binaries. Keep the original licenses and document modifications. If updating
versions, review the pinned filenames, library IDs, notices and compatibility
checks in the scripts. The build does not fetch missing files.

## Prepare from this Git checkout

From the repository root use an empty directory under the ignored build tree.
The fetch step checks the upstream hashes in `sources.txt`. It is unnecessary
when starting from the complete source archive.

```sh
recipe=tools/ki-builder/toolchain
python3 "$recipe/fetch.py" build/gcc-kit/distfiles
work=$(mktemp -d /private/tmp/n64-gcc.XXXXXXXX)
env -i PATH=/usr/bin:/bin WORK="$work" /bin/bash "$recipe/build.sh" "$PWD/build/gcc-kit/distfiles"
python3 "$recipe/package.py" "$work" build/gcc-kit/distfiles build/gcc-kit/output
```

Keep the runtime and source archives together for review. Check them with
`shasum -a 256 -c SHA256SUMS` from the output directory. A checksum detects
changes against a trusted reference and does not authenticate the publisher.
The scripts do not upload, notarize or publish anything.
