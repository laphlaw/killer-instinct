#!/bin/bash
# Build from verified distribution archives, without installing system packages.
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
    unpack binutils-2.45
    (cd build-binutils
     ../binutils-2.45/configure "${common[@]}" --with-cpu=mips64vr4300 --enable-targets=mips64-sgi-irix6
     make -j"$jobs"
     make install-strip)
    touch binutils.done
fi
if [[ ! -f gcc.done ]]; then
    unpack gcc-16.2.0
    # Match RealityDevKit's VR4300 driver defaults, including when GCC
    # builds its own runtime and Newlib. Only the o64 libraries are needed.
    header=gcc-16.2.0/gcc/config/mips/elf.h
    if ! grep -q KI_VR4300_DEFAULTS "$header"; then
        cat >> "$header" <<'EOF'

/* KI_VR4300_DEFAULTS: N64 target configuration added by the KI builder. */
#undef DRIVER_SELF_SPECS
#define DRIVER_SELF_SPECS \
    "%{march=vr4300:%{!mno-fix4300:%{!mfix4300:-mfix4300}}}", \
    MIPS_ARCH_FLOAT_SPEC, BASE_DRIVER_SELF_SPECS
EOF
    fi
    (cd build-gcc
     ../gcc-16.2.0/configure "${common[@]}" --with-arch=vr4300 --with-tune=vr4300 \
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
    # Newlib deduplicates object names from right to left, then expects
    # awk to emit them in input order. macOS awk iterates sparse arrays
    # in hash order, changing the archive order and linked ROM addresses.
    rules=newlib-4.4.0.20231231/newlib/Makefile.in
    sed -i 's/for (i in objs)/for (i = 1; i <= NF; ++i) if (i in objs)/' "$rules"
    grep -Fq 'for (i = 1; i <= NF; ++i) if (i in objs)' "$rules"
    # Match newlib.h in the pinned Linux and Windows GCC 16.2 binaries.
    # C99 format extensions change the printf/scanf objects in the ROM.
    (cd build-newlib
     CC_FOR_TARGET="$target-gcc" CFLAGS_FOR_TARGET="-DHAVE_ASSERT_FUNC -O2 -fpermissive" \
        ../newlib-4.4.0.20231231/configure --prefix="$prefix" --target="$target" \
        --with-cpu=mips64vr4300 --disable-multilib --disable-libssp --disable-werror \
        --disable-newlib-io-c99-formats --enable-newlib-io-long-long \
        --enable-newlib-multithread --enable-newlib-retargetable-locking
     make -j"$jobs"
     make install)
    touch newlib.done
fi
(cd build-gcc && make -j"$jobs" all && make install-strip)
echo "Toolchain built in $work"
