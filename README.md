# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

## Quick Start

The `ki-build` command and KI Builder UI **only build N64 ROMs**. To build the game for macOS, Windows or Linux, follow the [PC port build guide](BUILD.md).

1. [Download KI Builder](tools/ki-builder/README.md#download) for your platform and extract it.
2. Put your Killer Instinct v1.5d arcade files (`kinst.zip` and `kinst.chd`) in one folder and copy the folder’s path.
3. **Optional** — For the [KI 2013 announcer](N64.md#announcer-recordings), put your recordings in that same folder.
4. Open a terminal in the extracted folder and run the command for your platform using your arcade folder’s path.

**Mac/Linux**

```sh
./ki-build --target summercart --assets "/path/to/arcade_roms"
```

**Windows (PowerShell)**

```powershell
.\ki-build.exe --target summercart --assets "C:\path\to\arcade_roms"
```

For **EverDrive 64 v2.5**, replace `summercart` with `everdrive` and follow the [save setup](platform/n64/cartridges.md#save-on-an-everdrive-64-v25).

If you prefer a UI, it’s included in the [KI Builder download](tools/ki-builder/README.md#download).

See the [full N64 build guide](N64.md) for requirements and options.

## PC Port

Follow the [native PC port build guide](BUILD.md) for macOS, Windows and Linux.

## License

The project's own code is released under the [MIT License](LICENSE). The
license covers only the original code in this repository. It does not cover
Killer Instinct game data, which you must supply yourself, or third-party code,
which keeps its own license. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Killer Instinct is a trademark of its owners. This project is not affiliated
with or endorsed by them.

[Contributing](CONTRIBUTING.md)
