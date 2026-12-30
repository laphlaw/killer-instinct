#!/bin/bash
# Build from unmodified distribution archives, without installing system packages.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd -P)
cd "${1:-$here/distfiles}"
sources=$PWD
work=${WORK:-$(mktemp -d /private/tmp/n64-gcc.XXXXXXXX)}
echo "Build directory: $work"
cd "$work"
[[ $(uname -sm) == "Darwin arm64" && "$PWD" == /private/tmp/n64-gcc.* && "$PWD" != *" "* ]]
jobs=${JOBS:-8}
export LC_ALL=C
export PATH="/opt/homebrew/opt/make/libexec/gnubin:/opt/homebrew/opt/gnu-sed/libexec/gnubin:/opt/homebrew/opt/texinfo/bin:/usr/bin:/bin:/usr/sbin:/sbin"
make --version | grep 'GNU Make'
sed --version | grep 'GNU sed'
export TMPDIR="$work/tmp" HOME="$work/home"
mkdir -p "$TMPDIR" "$HOME"
math="$work/math"
prefix="$work/prefix"
export PATH="$prefix/bin:$PATH"
export CC=clang CXX=clang++ CFLAGS="-O2" CXXFLAGS="-O2" LDFLAGS="-Wl,-headerpad_max_install_names"
unpack() {
    local archive checksum
    archive=$(awk -v prefix="/$1.tar." 'index($2,prefix) {sub(".*/","",$2); print $2}' "$here/sources.txt")
    checksum=$(awk -v prefix="/$1.tar." 'index($2,prefix) {print $1}' "$here/sources.txt")
    [[ -n "$archive" && -n "$checksum" ]]
    (cd "$sources" && echo "$checksum  $archive" | shasum -a 256 -c -)
    if [[ ! -d "$1" ]]; then tar -xf "$sources/$archive"; fi
}
build_math() {
    local package=$1
    shift
    unpack "$package"
    (cd "$package"
     ./configure --prefix="$math" --disable-static --enable-shared "$@"
     make -j"$jobs"
     make install)
}
if [[ ! -f math.done ]]; then
    build_math gmp-6.3.0 --build="aarch64-apple-darwin$(uname -r | cut -d. -f1)" --with-pic
    build_math mpfr-4.2.2 --with-gmp="$math"
    build_math mpc-1.4.1 --with-gmp="$math" --with-mpfr="$math"
    build_math isl-0.28 --with-gmp=system --with-gmp-prefix="$math" --disable-dependency-tracking
    touch math.done
fi
target=mips64-elf
common=(--prefix="$prefix" --target="$target" --disable-nls --disable-werror
        --with-system-zlib --without-zstd --with-gmp="$math" --with-mpfr="$math"
        --with-mpc="$math" --with-isl="$math")
mkdir -p build-binutils build-gcc build-newlib
if [[ ! -f binutils.done ]]; then
    unpack binutils-2.44
    (cd build-binutils
     ../binutils-2.44/configure "${common[@]}" --with-cpu=mips64vr4300
     make -j"$jobs"
     make install-strip)
    touch binutils.done
fi
if [[ ! -f gcc.done ]]; then
    unpack gcc-14.2.0
    (cd build-gcc
     ../gcc-14.2.0/configure "${common[@]}" --with-arch=vr4300 --with-tune=vr4300 \
         --enable-languages=c,c++ --without-headers --disable-libssp --disable-multilib \
         --disable-shared --with-gcc --with-newlib --disable-win32-registry
     make -j"$jobs" all-gcc
     make install-gcc
     make -j"$jobs" all-target-libgcc
     make install-target-libgcc)
    touch gcc.done
fi
if [[ ! -f newlib.done ]]; then
    unpack newlib-4.4.0.20231231
    (cd build-newlib
     CC_FOR_TARGET="$target-gcc" CFLAGS_FOR_TARGET="-DHAVE_ASSERT_FUNC -O2 -fpermissive" \
        ../newlib-4.4.0.20231231/configure --prefix="$prefix" --target="$target" \
        --with-cpu=mips64vr4300 --disable-multilib --disable-libssp --disable-werror \
        --enable-newlib-io-c99-formats --enable-newlib-multithread --enable-newlib-retargetable-locking
     make -j"$jobs"
     make install)
    touch newlib.done
fi
(cd build-gcc && make -j"$jobs" all && make install-strip)
echo "Toolchain built in $work"
