# N64 development setup

[N64 overview](README.md)

For a playable ROM, use [KI Builder](../../tools/ki-builder/README.md) or
[the CLI](../../docs/native-builder.md). They prepare their own tools.
The steps below install a separate SDK for development with Make.

## Local prerequisites

Needs macOS or Linux, Python 3.12+, Git, `curl`, `patch`, host C/C++, and GNU Make 4.3+:

- **macOS:** Xcode CLT, Homebrew, `brew install make` (`gmake`). Libdragon's script installs remaining GCC deps via Homebrew.
- **Ubuntu 24.04:** `sudo apt install build-essential bzip2 ca-certificates curl file git libmpc-dev libmpfr-dev patch perl python3 texinfo zlib1g-dev`.
- **Assets/ROM:** also install NumPy, `liblz4`, `libzstd`, and [FFmpeg 8.0 with libx264](../../BUILD.md#make-the-assets).

Install the toolchain and SDK (run from repo root; `-j4` limits parallelism):

```sh
python3 tools/setup_n64.py
```

- Pinned versions: GCC `14.2.0`, libdragon `39d0d6096130836a65710da6730290701d060272`, Tiny3D `222c3f13ed1bf99e91b83604385d9d4b864946d9`.
- Default root: `~/.local/share/libdragon` (keep outside the repo). Re-running reuses compatible installs and stops on version conflicts or dirty checkouts.
- Override root with an absolute, spaceless `N64_SDK_ROOT` (Make also honors `N64_INST`, `N64_GCCPREFIX`, `LIBDRAGON_SRC`, `T3D_SRC`; see [sdk.mk](mk/sdk.mk)).

| Directory | Contents |
| --- | --- |
| `toolchain/` | Cross-compiler + binutils (`bin/mips64-elf-gcc`) |
| `sdk/` | Installed libdragon SDK (`include/n64.mk`) |
| `src/libdragon/` | Matching libdragon source |
| `src/tiny3d/` | [Tiny3D](third_party/tiny3d/README.md) source (logos, Chicago Rooftop falls) |

## Build the game

See [BUILD.md](../../BUILD.md#n64), [media.md](media.md), and [testing.md](testing.md).
