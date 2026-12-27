# Tiny3D in the N64 port

Tiny3D draws the opening logos, the spinning Rare badge during stage loads,
and the buildings during a Chicago Rooftop fall. All three share one patched
library. **Only the fall uses the custom rendering mode.**

## Why the fall needs a patch

As the camera follows a falling fighter, the tower walls repeat up to nine
times. Projecting all those walls on the CPU was slow. Tiny3D moves that work
to the N64's Reality Signal Processor (RSP).

The [rooftop renderer](../../src/arenas/chicago_rooftop/chicago_rooftop_painter.c)
groups surfaces by texture for speed. To preserve which surfaces appear in
front, it stores the arcade game's draw order in each vertex's normal field.
The patched RSP code uses that order as depth, preserves it when clipping
triangles, and applies textures without perspective correction.

The renderer enables this mode with the high bit of the RSP depth offset.
It clears the flag on release so the logos can use normals for lighting again.

## How the build applies the patch

When `gmake n64` builds or rebuilds Tiny3D, the [build rule](../../mk/logo3d.mk)
applies the patch automatically. The SDK sources stay unchanged.

1. Copies `Makefile` and `src/` from `T3D_SRC` (default `$(N64_SDK_ROOT)/src/tiny3d`)
   into `build/n64-game/opening-t3d/`.
2. Applies [chicago_rooftop.patch](chicago_rooftop.patch) to that copy with
   `patch -s -f -p1 -F 0`. The build stops if the patch context doesn't match.
3. Builds `libt3d.a` from the patched copy. [opening.mk](../../mk/opening.mk)
   links it into the game.

The patch edits the generated RSP assembly directly, so the build needs no
RSPL compiler. It also disables small data sections (`-G 0`) and allows
compiler warnings (`-Wno-error`) when building Tiny3D.

[Tiny3D revision `222c3f13`](https://github.com/HailToDodongo/tiny3d/tree/222c3f13ed1bf99e91b83604385d9d4b864946d9)
© 2023 Max Bebök · [MIT license](LICENSE)
