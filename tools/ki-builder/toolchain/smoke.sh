#!/bin/bash
# Link a tiny big-endian VR4300 executable, without the SDK or game inputs.
set -euo pipefail
root=$(cd "$1" && pwd -P)
export PATH="$root/bin:/usr/bin:/bin" LC_ALL=C
[[ $(mips64-elf-gcc -dumpmachine) == mips64-elf ]]
[[ $(mips64-elf-gcc -dumpfullversion) == 14.2.0 ]]
mips64-elf-ld --version | grep 'GNU ld .*2\.44$'
grep -F '#define _NEWLIB_VERSION "4.4.0"' "$root/mips64-elf/include/_newlib_version.h"
for name in libc.a libstdc++.a libgcc.a; do
    path=$(mips64-elf-g++ -print-file-name="$name")
    [[ "$path" == "$root/"* && -s "$path" ]]
done
scratch=$(mktemp -d)
trap 'rm -f "$scratch"/{test.o,libtest.a,test.elf,header.txt}; rmdir "$scratch"' EXIT
cd "$scratch"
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
