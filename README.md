# Killer Instinct port

A native port of the arcade game Killer Instinct for macOS, Linux, Windows and... yes, the Nintendo Ultra 64.

## Quick start

To build an N64 ROM, put your Killer Instinct v1.5d `kinst.zip` and `kinst.chd`
(or `kinst.raw`) in one folder. From the root of your Git clone, run the
command for your platform with your folder's path.

**macOS or Linux**

```sh
./ki-build --assets "/path/to/KI Assets"
```

**Windows x64 (PowerShell)**

```powershell
.\ki-build.cmd --assets "C:\KI Assets"
```

The ROM goes in `build/native/`.

You can also build the ROM using a graphical interface. [Download KI Builder](tools/ki-builder/README.md#download).

## Build guides

- [Nintendo 64 port](N64.md)
- [Native PC port](BUILD.md) (macOS, Windows and Linux)

## License

The project's own code is released under the [MIT License](LICENSE). The
license covers only the original code in this repository. It does not cover
Killer Instinct game data, which you must supply yourself, or third-party code,
which keeps its own license. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Killer Instinct is a trademark of its owners. This project is not affiliated
with or endorsed by them.

[Contributing](CONTRIBUTING.md)
