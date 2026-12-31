# GCC 16.2.0 for N64 on Apple Silicon

This is a stand-alone C/C++ cross-compiler for the VR4300, with GNU Binutils
2.45 and Newlib 4.4.0.20231231. Use macOS 26 or later on Apple Silicon.
The build has a single big-endian configuration. No game, libdragon SDK,
graphics library, package manager, emulator or system compiler is included.
See [notices and corresponding source](NOTICES.md).

## Use

Extract the archive into a new directory. Keep the folder intact. From its
root, verify the files and compile a tiny C/C++ example in temporary storage.

```sh
shasum -a 256 -c SHA256SUMS
./smoke.sh "$PWD"
export N64_GCCPREFIX="$PWD"
export PATH="$N64_GCCPREFIX/bin:$PATH"
mips64-elf-gcc -dumpmachine
```

The expected target is `mips64-elf`. The smoke test creates a big-endian MIPS
ELF. Producing a cartridge image requires the project's SDK and build
tools. Use a path without spaces for Make-based SDK builds. The exports
above affect only the current shell. Removing the extracted directory
uninstalls this compiler. Keep the matching source archive and notices with
the package if redistributing it. The ad-hoc signatures do not authenticate
the publisher. Compare checksums against a trusted copy before use.
