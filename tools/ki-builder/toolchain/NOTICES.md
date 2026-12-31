# Third-party software notices

This macOS arm64 package targets mips64-elf. The included software comes with
no warranty to the extent permitted by law. Each component keeps its own terms.
The top-level MIT license applies to the packaging scripts and their documentation.
Copyright and license notices in upstream code remain in the accompanying source
archives. See also the component directories in `licenses/`.

## Corresponding source

The matching archive is **n64-gcc-16.2.0-macos-arm64-r1-source.tar**.
Distributors using the paired download arrangement should make that archive
available alongside **n64-gcc-16.2.0-macos-arm64-r1.tar.gz** at no additional
charge. Preserve the notices and source access for as long as offering the
binaries. The source kit contains the original compressed source distributions,
a SHA-256 list, the build and installation commands, packaging scripts and
instructions for rebuilding or modifying these components. General-purpose
build tools and macOS system libraries are supplied separately by the system
or tool vendors. No Apple SDK is included.

## Compiler, assembler and linker

- GNU GCC 16.2.0 including the C and C++ drivers, compiler programs, LTO
  components and support tools. Copyright (C) 1987–2026 Free Software Foundation,
  Inc. and other contributors as credited in the sources. The compiler is
  distributed under the GNU GPL version 3 or later. See
  `licenses/gcc-16.2.0/COPYING3`.
- GNU Binutils 2.45 including the assembler, linker and object tools.
  Copyright (C) 2025 Free Software Foundation, Inc. and contributors. The
  tools are distributed under the GNU GPL version 3 or later. See
  `licenses/binutils-2.45/COPYING3`.
- Supporting code includes libiberty, libbacktrace, Unicode data and libcody.
  Individual files include LGPL, BSD, Unicode and Apache terms. See
  `libiberty/COPYING.LIB`, `libcody/LICENSE` and `Additional-notices.txt`
  under the applicable component. The latter preserves supplementary notices
  from source files and can include files for other configurations.
  Original notices in each source archive govern the individual files.

## Target support files

- GCC libraries and headers, including libgcc and libstdc++, retain their
  file-specific terms. Where granted, the GCC Runtime Library Exception 3.1
  applies to eligible compilations. Read `licenses/gcc-16.2.0/COPYING.RUNTIME`
  together with `COPYING3`. The parallel STL includes the LLVM project license
  in `libstdc++-v3/include/pstl/LICENSE.txt`.
- Newlib and libgloss 4.4.0.20231231 include software by Red Hat, the
  Regents of the University of California and many other authors.
  See `licenses/newlib-4.4.0.20231231/COPYING.NEWLIB`,
  `COPYING.LIBGLOSS`, `Additional-notices.txt` and the individual headers.
  The top-level GPL files in the upstream tree cover other components
  such as build infrastructure. The C library has multiple licenses.

## Dynamically linked host libraries

This package uses the following libraries. For the LGPL libraries see the
GNU GPL v3 text in `licenses/gcc-16.2.0/COPYING3` together with the applicable
LGPL text below.

- GNU GMP 6.3.0, Free Software Foundation, Inc. and contributors.
  Distributed here under LGPL version 3 or later. See
  `licenses/gmp-6.3.0/COPYING.LESSERv3` and the alternative GPL grants in source.
- GNU MPFR 4.2.2, Free Software Foundation, Inc. and contributors.
  LGPL version 3 or later, `licenses/mpfr-4.2.2/COPYING.LESSER`.
- GNU MPC 1.4.1, INRIA and contributors.
  LGPL version 3 or later, `licenses/mpc-1.4.1/COPYING.LESSER`.
- isl 0.28 by Sven Verdoolaege and contributors, MIT license.
  See `licenses/isl-0.28/LICENSE`, `AUTHORS` and `Additional-notices.txt`
  for the copyright and permission notices.

You may modify these libraries, replace them with interface-compatible
versions and reverse engineer the combined work for debugging those changes.
The corresponding source also permits rebuilding and relinking the tools.
Keep the same library filenames in `lib/`, use loader-relative dependency
paths as in `package.py`, and refresh ad-hoc signatures on changed Mach-O
files with `codesign --force --sign - FILE`. No publisher signing key is
needed for a local rebuild. Changes invalidate the original checksums.

## Build and packaging changes

The source kit contains unmodified downloads. During the build, `build.sh`
adds VR4300 driver defaults to GCC's `gcc/config/mips/elf.h`. The compiler
enables the VR4300 multiply workaround and selects the floating-point mode
from the target architecture. The recipe also updates Newlib's
`newlib/Makefile.in` to emit library members in input order on macOS.
This build selects C and C++, a single
big-endian target configuration, system zlib and the included math
libraries. The packager selects the runtime files, changes
Mach-O load commands to use the libraries inside this folder, replaces
the temporary build prefix with a fixed fallback under `/opt/n64-gcc`
in tools, metadata and target files, and applies ad-hoc signatures.
No installation under `/opt` is needed. See `BUILD.txt` for the packaging
date and host details. The target defaults follow the RealityDevKit
[toolchain recipe](https://github.com/n64brew/realitydevkit/blob/1b4bb921c852cdcedd947973308b47f1249f4cb7/tools/build-toolchain.sh)
by DragonMinded and RDK contributors (2012–2024).
