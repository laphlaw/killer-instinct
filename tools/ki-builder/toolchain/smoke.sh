#!/bin/bash
# Link a tiny big-endian VR4300 executable, without the SDK or game inputs.
set -euo pipefail
root=$(cd "$1" && pwd -P)
export PATH="$root/bin:/usr/bin:/bin" LC_ALL=C
[[ $(mips64-elf-gcc -dumpmachine) == mips64-elf ]]
[[ $(mips64-elf-gcc -dumpfullversion) == 16.2.0 ]]
defaults=$(mips64-elf-gcc -### -c -x c - </dev/null 2>&1)
[[ "$defaults" == *-mfix4300* && "$defaults" == *-mhard-float* ]]
mips64-elf-ld --version | grep 'GNU ld .*2\.45$'
grep -F '#define _NEWLIB_VERSION "4.4.0"' "$root/mips64-elf/include/_newlib_version.h"
grep -q '^#define _WANT_IO_LONG_LONG 1$' "$root/mips64-elf/include/newlib.h"
if grep -q '^#define _WANT_IO_C99_FORMATS' "$root/mips64-elf/include/newlib.h"; then
    echo "Expected the RealityDevKit GCC 16.2 Newlib format settings" >&2
    exit 1
fi
for name in libc.a libstdc++.a libgcc.a; do
    path=$(mips64-elf-g++ -print-file-name="$name")
    [[ "$path" == "$root/"* && -s "$path" ]]
done
scratch=$(mktemp -d)
trap 'rm -f "$scratch"/{test.o,libtest.a,test.elf,header.txt,libc.a,libm.a}; rmdir "$scratch"' EXIT
cd "$scratch"
# Compare code, data and member order with the GCC 16.2 reference builds.
for library in libc.a libm.a; do
    mips64-elf-objcopy -D -g "$root/mips64-elf/lib/$library" "$library"
done
shasum -a 256 -c - <<'SHA256'
d8a89eabb79c6ae46bd599273a677f327e9313f7d811015674c744fd07041f84  libc.a
0c21c0e8a240c3f4e95d129a1b19c2fbc76d97855364156716c76a6f5fa33fe8  libm.a
SHA256
flags=(-march=vr4300 -mtune=vr4300 -mabi=o64 -G0 -O2)
mips64-elf-gcc "${flags[@]}" -fno-builtin -x c -c -o test.o - <<'C'
#include <string.h>
unsigned long long quotient(char *p, unsigned long long a, unsigned long long b) {
    memcpy(p, "N64", 4);
    return a / b;
}
C
mips64-elf-gcc-ar rcs libtest.a test.o
mips64-elf-g++ "${flags[@]}" -std=gnu++17 -nostartfiles -Wl,-e,_start -x c++ - -x none libtest.a -lc -o test.elf <<'CPP'
#include <array>
extern "C" unsigned long long quotient(char *, unsigned long long, unsigned long long);
std::array<char, 4> buffer;
volatile unsigned long long value = 42;
extern "C" void _start() { value = quotient(buffer.data(), value, 3); }
CPP
mips64-elf-readelf -h test.elf > header.txt
grep 'Class:.*ELF32' header.txt
grep 'Data:.*big endian' header.txt
grep 'Machine:.*MIPS' header.txt
mips64-elf-size test.elf
