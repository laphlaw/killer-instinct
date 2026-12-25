"""Decode Fulgore's additive hair and blade glow, for tools/verify/verify_native_frame.py."""

import struct


def additive(src, dst):
    # Original 1193c–11954 preserves carries before saturating packed channels.
    total = src + dst
    carry = ((src ^ dst) ^ total) & 0x8420
    return (total | (carry - (carry >> 5))) & 0x7FFF


def effect_pixels(ram, frame):
    base = 0x58C42C
    p = base + struct.unpack_from("<I", ram, base + 4 + frame * 4)[0]
    ox, oy, w, h = struct.unpack_from("<hhhh", ram, p)
    p += 8
    pixels = []
    for row in range(h):
        end = p + ram[p]
        p += 1
        x = 0
        while p < end:
            x += ram[p]
            p += 1
            while p < end:
                code = ram[p]
                p += 1
                if code == 0:
                    break
                n = (code & 7) + 1
                c = struct.unpack_from("<H", ram, 0x34B0C + (code >> 3) * 2)[0] & 0x7FFF
                for j in range(n):
                    pixels.append((x + j, row, c))
                x += n
        assert p == end
    return ox, oy, w, h, pixels
