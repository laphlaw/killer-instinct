"""Prepare a KI image for the 64 MiB CIC-6105 Conker reproduction board."""

from hashlib import sha256
import struct

SIZE = 64 * 1024 * 1024
SAVE_SIZE = 2048
TAIL = 0x1200
IPL = slice(0x40, 0x1000)
CIC_6105 = "04b7bc6717a9f0eb724cf927e74ad3876c381cbb280d841736fc5e55580b756b"
LIBDRAGON_BOOT = "000dc3dd827363d2ea1cadb64935ff40bbbe6dc608852bf7e7c44755b53d944b"
LIBDRAGON = "1d639e5721a5819c25fb44edc33fdd1e9e87ee3aa4916d2cf413c506a473f6e4"
OUTPUT = "Killer-Instinct-Joey.z64"


def check_cart(header):
    if header[:4] != b"\x80\x37\x12\x40" or sha256(header[IPL]).hexdigest() != CIC_6105:
        raise ValueError("Expected a big-endian CIC-6105 cartridge in Joey.")


def checksum(image):
    """N64 header CRC1/CRC2, including the 6105 IPL lookup table."""
    mask = 0xFFFFFFFF
    t1 = t2 = t3 = t4 = t5 = t6 = 0xDF26F436
    table = struct.unpack_from(">64I", image, 0x750)
    for i, (word,) in enumerate(struct.iter_unpack(">I", image[0x1000:0x101000])):
        total = t6 + word
        t4 += total >> 32
        t6 = total & mask
        t3 ^= word
        shift = word & 31
        rotated = ((word << shift) | (word >> (32 - shift))) & mask
        t5 = (t5 + rotated) & mask
        t2 ^= rotated if t2 > word else t6 ^ word
        t1 = (t1 + (table[i % 64] ^ word)) & mask
    return struct.pack(">II", (t6 ^ t4 ^ t3) & mask, (t5 ^ t2 ^ t1) & mask)


def address(value):
    # lui t0,hi / ori t0,t0,lo
    return struct.pack(">II", 0x3C080000 | (value >> 16), 0x35080000 | (value & 0xFFFF))


def trampoline(offset):
    # Run the second stage directly from cart ROM. Restore boot parameters
    # from RDRAM, then copy the original libdragon IPL to SP DMEM and enter it.
    base = 0xB0000000 + offset
    jump = address(base) + struct.pack(">I", 0x01000008)  # jr t0, nop
    loader = (
        struct.pack(
            ">6I",
            0x3C08A000,  # lui t0, 0xa000
            0x8D130304,  # s3 = ROM type
            0x8D140300,  # s4 = TV type
            0x8D15030C,  # s5 = reset type
            0x8D170314,  # s7 = OS version
            0x34160091,  # s6 = 6105 seed
        )
        + address(base + 0x100)
        + struct.pack(
            ">16I",
            0x3C09A400,
            0x35290040,
            0x252A0FC0,  # destination and end
            0x8D0B0000,
            0xAD2B0000,
            0x25080004,
            0x25290004,
            0x152AFFFB,
            0,  # copy
            0x3C0BA400,
            0x357D1FF0,
            0x357F1550,
            0x356B0040,  # sp, ra, entry
            0x00004825,
            0x01600008,
            0x340A0040,  # jr t3, set t2 in delay slot
        )
    )
    return jump.ljust(0x38, b"\0"), loader.ljust(0x100, b"\0")


def check_ki(data):
    if (
        data[:4] != b"\x80\x37\x12\x40"
        or data[0x20:0x30] != b"Killer Instinct\0"
        or data[0x3C:0x40] != b"ED\0."
    ):
        raise ValueError("Select a KI Builder SummerCart64 Z64 with 16K EEPROM.")


def prepare(raw, header):
    check_cart(header)
    check_ki(raw)
    if (
        not 0x101000 <= len(raw) <= SIZE - TAIL
        or len(raw) % 256
        or raw[8:12] != struct.pack(">I", 0x80000400)
        or sha256(raw[0x40:0x1038]).hexdigest() != LIBDRAGON_BOOT
    ):
        raise ValueError("Unsupported KI boot code or ROM size. Use the standard KI build.")
    jump, loader = trampoline(len(raw))
    image = bytearray(raw)
    image[8:12] = struct.pack(">I", 0x80001000)
    image[IPL] = header[IPL]
    image[0x1000:0x1038] = jump
    image.extend((loader + raw[IPL]).ljust(TAIL, b"\0"))
    image.extend(b"\xff" * (SIZE - len(image)))
    image[16:24] = checksum(image)
    return image


def load_image(path):
    if path.stat().st_size != SIZE:
        raise ValueError("Select the prepared 64 MiB Joey image.")
    image = path.read_bytes()
    check_cart(image)
    check_ki(image)
    offset = (
        (struct.unpack_from(">H", image, 0x1002)[0] << 16)
        | struct.unpack_from(">H", image, 0x1006)[0]
    ) - 0xB0000000
    if len(image) != SIZE or not 0x101000 <= offset <= SIZE - TAIL or offset % 256:
        raise ValueError("Invalid Joey image size or boot offset.")
    jump, loader = trampoline(offset)
    if (
        image[8:12] != struct.pack(">I", 0x80001000)
        or image[0x1000:0x1038] != jump
        or image[offset : offset + 0x100] != loader
        or sha256(image[offset + 0x100 : offset + 0x10C0]).hexdigest() != LIBDRAGON
        or image[16:24] != checksum(image)
    ):
        raise ValueError("Invalid Joey image. Prepare a fresh copy before flashing.")
    return image
