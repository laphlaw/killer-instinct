# Tiny3D changes

The opening logos and the Chicago Rooftop fall use Tiny3D from the SDK folder.
The game build copies it and applies [chicago_rooftop.patch](chicago_rooftop.patch)
exactly, so a Tiny3D that differs in those lines stops the build.

Upstream: https://github.com/HailToDodongo/tiny3d at
`222c3f13ed1bf99e91b83604385d9d4b864946d9`. Copyright Max Bebök; MIT, see LICENSE.

| File | Change |
| --- | --- |
| `Makefile` | Compile without small data sections, and do not stop on warnings |
| `rsp_tiny3d.S` | In a marked viewport, take vertex depth from the packed BSP rank in the normal field |
| `rsp_tiny3d_clipping.S` | Keep that rank on clipped vertices |
| `rspq_triangle_rspl.inc` | In a marked viewport, write affine texture terms |

The high bit of the RSP depth offset selects the rooftop painter. The painter
resets it on release because the offset survives `t3d_destroy()` and `t3d_init()`.

The `.S` and `.inc` files are RSPL compiler output. Tiny3D's build uses
them as they are.
