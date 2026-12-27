# N64 development setup

[N64 overview](README.md)

Run commands from the repository root. For a cartridge build, see the
[Windows](../../N64-Windows.md) or [Mac](../../N64.md) instructions.

## Local prerequisites

Run `python3 tools/setup_n64.py` from the repository root on macOS or Linux.
It needs Python 3.12 or newer, Git, curl, patch, a host C/C++ compiler and
GNU Make 4.3 or newer.

- On macOS, install Xcode Command Line Tools and Homebrew. Run
  `brew install make` first. When building GCC, libdragon's toolchain script
  uses Homebrew to install its other build dependencies.
- On Ubuntu 24.04, install the build dependencies with
  `sudo apt install build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 texinfo zlib1g-dev`.
  Use `make` wherever this guide says `gmake` if that is the name of GNU Make.

The installer fetches the pinned libdragon and Tiny3D sources, downloads
and verifies the compiler sources, then builds the cross-compiler and SDK.
The first run can take a while. Use `python3 tools/setup_n64.py -j4` to limit
parallel builds to four jobs. Repeating setup reuses compatible installations.
If a version conflicts or a checkout has tracked edits, setup stops. To keep
both installations, export a different absolute `N64_SDK_ROOT` without spaces
before running setup and building the game.

For the game assets and ROM, also install NumPy, liblz4, libzstd and
[FFmpeg with libx264](../../BUILD.md#make-the-assets).

The installer and build use `~/.local/share/libdragon` by default.

| Directory | Contents |
| --- | --- |
| `toolchain/` | The N64 cross-compiler and binutils, including `bin/mips64-elf-gcc` |
| `sdk/` | The installed libdragon SDK, including `include/n64.mk` |
| `src/libdragon/` | Libdragon source matching the installed SDK |
| `src/tiny3d/` | [Tiny3D](third_party/tiny3d/README.md) source for logos and Chicago Rooftop falls |

Use GCC 14.2.0, libdragon revision
`39d0d6096130836a65710da6730290701d060272`, and Tiny3D revision
`222c3f13ed1bf99e91b83604385d9d4b864946d9`. Keep the installed files
outside the repository.

The Makefiles and N64 tools use the same layout. Set the `N64_SDK_ROOT`
environment variable to an absolute path to use another install. Override
`N64_INST`, `N64_GCCPREFIX`, `LIBDRAGON_SRC`, or `T3D_SRC` to select an
individual directory for the build. The installer uses only `N64_SDK_ROOT`.
The Make defaults are in [sdk.mk](mk/sdk.mk).

## Build the game

Follow the [N64 build steps](../../BUILD.md#n64) to prepare the
[game assets and cartridge media](media.md) and build the ROM.
Use [Ares](testing.md) to verify the build.
