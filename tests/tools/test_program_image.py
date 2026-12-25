#!/usr/bin/env python3
"""Check the boot stub runner on small hand-assembled stubs.

With ARCADE_ROM_DIR set to a folder holding the v1.5d boot ROM, also rebuild
the real program image and check its hash. That takes about 15 seconds. If
the folder's ki-l15d.u98 is another dump, that test is skipped and says why.
"""

import hashlib
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/assets"))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

import boot_stub
import build_program_image

ZERO, A0, A1, V0, T0, T1, T2, T3, T4, T5 = 0, 4, 5, 2, 8, 9, 10, 11, 12, 13
S0, S1, S2, T9, RA = 16, 17, 18, 25, 31
ROM_START = 0xBFC00000


def special(fn, rd=0, rs=0, rt=0, sa=0):
    return (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | fn


def immediate(op, rt, rs, value):
    return (op << 26) | (rs << 21) | (rt << 16) | (value & 0xFFFF)


def addiu(rt, rs, value):
    return immediate(0x09, rt, rs, value)


def lui(rt, value):
    return immediate(0x0F, rt, 0, value)


def store(op, rt, offset, base):
    return immediate(op, rt, base, offset)


def branch(op, rs, rt, here, target):
    return immediate(op, rt, rs, (target - here - 4) >> 2)


def jal(target):
    return (0x03 << 26) | ((target >> 2) & 0x3FFFFFF)


NOP = 0
JR_RA = special(0x08, rs=RA)


def assemble(program):
    """program: list of words, or callables taking their own address."""
    words = [
        item(ROM_START + 4 * index) if callable(item) else item
        for index, item in enumerate(program)
    ]
    return struct.pack(f"<{len(words)}I", *words)


def leave(program):
    """Append a jump to 0x88000000, which ends the run."""
    return program + [lui(T9, 0x8800), special(0x08, rs=T9), NOP]


class BootStubTests(unittest.TestCase):
    def run_stub(self, program):
        result = boot_stub.run(assemble(leave(program)))
        self.assertEqual(result.exit_address, 0x88000000)
        return result.main_ram

    def test_loop_with_store_in_delay_slot(self):
        # t2 accumulates 5+4+3+2+1; the delay slot stores each partial sum.
        loop = ROM_START + 12
        ram = self.run_stub(
            [
                lui(T0, 0x8800),
                addiu(T1, ZERO, 5),
                addiu(T2, ZERO, 0),
                special(0x21, rd=T2, rs=T2, rt=T1),  # loop: addu
                addiu(T1, T1, -1),
                lambda here: branch(0x05, T1, ZERO, here, loop),  # bne
                store(0x28, T2, 0, T0),  # sb
            ]
        )
        self.assertEqual(ram[0], 15)

    def test_call_and_return_with_delay_slot_argument(self):
        function = ROM_START + 4 * 8
        ram = self.run_stub(
            [
                lui(T0, 0x8800),
                jal(function),
                addiu(A0, ZERO, 7),  # delay slot: argument
                store(0x2B, V0, 4, T0),  # sw
                lui(T9, 0x8800),
                special(0x08, rs=T9),
                NOP,
                NOP,
                special(0x00, rd=V0, rt=A0, sa=4),  # function: sll
                JR_RA,
                NOP,
            ]
        )
        self.assertEqual(struct.unpack_from("<I", ram, 4)[0], 0x70)

    def test_sign_extension_and_64_bit_operations(self):
        ram = self.run_stub(
            [
                lui(T0, 0x8800),
                lui(T3, 0x8000),  # 0xFFFFFFFF80000000
                special(0x3C, rd=T4, rt=T3, sa=0),  # dsll32: 0x8000000000000000
                special(0x3E, rd=T5, rt=T4, sa=0),  # dsrl32: 0x80000000
                store(0x3F, T4, 8, T0),  # sd
                immediate(0x23, S0, T0, 12),  # lw 0x80000000, sign-extended
                special(0x2B, rd=S1, rs=S0, rt=T5),  # sltu: 0
                special(0x2A, rd=S2, rs=S0, rt=ZERO),  # slt: 1
                store(0x28, S1, 16, T0),
                store(0x28, S2, 17, T0),
                immediate(0x37, T1, T0, 8),  # ld
                special(0x2D, rd=T1, rs=T1, rt=T4),  # daddu wraps to 0
                store(0x3F, T1, 24, T0),
            ]
        )
        self.assertEqual(struct.unpack_from("<Q", ram, 8)[0], 0x8000000000000000)
        self.assertEqual((ram[16], ram[17]), (0, 1))
        self.assertEqual(bytes(ram[24:32]), bytes(8))

    def test_branch_in_delay_slot_takes_either_path(self):
        # bne a1 / beq a1 to the same target: when a1 is zero, the second
        # branch is taken and runs its own delay slot.
        for value, expected in ((0, 0x5A), (1, 0)):
            target = ROM_START + 4 * 7
            ram = self.run_stub(
                [
                    lui(T0, 0x8800),
                    addiu(A1, ZERO, value),
                    lambda here: branch(0x05, A1, ZERO, here, target),
                    lambda here: branch(0x04, A1, ZERO, here, target),
                    addiu(S1, ZERO, 0x5A),
                    NOP,
                    NOP,
                    store(0x28, S1, 0, T0),  # target
                ]
            )
            self.assertEqual(ram[0], expected, value)

    def test_unaligned_doubleword_load_pairs(self):
        memory = bytes(range(0x11, 0x11 + 16))
        for address in range(8):
            low = int.from_bytes(memory[address & ~7 : (address & ~7) + 8], "little")
            last = address + 7
            high = int.from_bytes(memory[last & ~7 : (last & ~7) + 8], "little")
            value = boot_stub._ldr(low, address & 7, 0xDEAD)
            value = boot_stub._ldl(high, last & 7, value)
            self.assertEqual(value, int.from_bytes(memory[address : address + 8], "little"))

    def test_writes_to_rom_and_unmapped_addresses_are_dropped(self):
        program = [
            lui(T0, 0xBFC0),
            lui(S0, 0x8800),
            addiu(T1, ZERO, 0x77),
            store(0x2B, T1, 0, T0),  # sw to the ROM
            immediate(0x23, T3, T0, 0),  # lw the ROM back
            store(0x2B, T3, 0, S0),
            lui(T2, 0xB000),
            store(0x2B, T1, 0, T2),  # sw to nothing
            store(0x2B, T1, 4, S0),
            immediate(0x23, T3, T2, 0),  # lw from nothing
            store(0x2B, T3, 4, S0),
        ]
        ram = self.run_stub(program)
        self.assertEqual(struct.unpack_from("<2I", ram), (lui(T0, 0xBFC0), 0))

    def test_unsupported_instruction_fails(self):
        with self.assertRaisesRegex(boot_stub.StubError, "unsupported instruction"):
            boot_stub.run(assemble(leave([special(0x0C)])))  # syscall

    def test_only_coprocessor_moves_that_write_nothing_are_ignored(self):
        ram = self.run_stub(
            [
                lui(T0, 0x8800),
                addiu(T1, ZERO, 9),
                (0x10 << 26) | (0x04 << 21) | (T1 << 16) | (12 << 11),  # mtc0 t1, status
                (0x11 << 26) | (0x06 << 21) | (T1 << 16) | (31 << 11),  # ctc1 t1, fcsr
                (0x11 << 26) | (0x04 << 21) | (T1 << 16) | (2 << 11),  # mtc1 t1, f2
                (0x11 << 26) | (0x05 << 21) | (T1 << 16) | (2 << 11),  # dmtc1 t1, f2
                0x42000002,  # tlbwi
                0x42000006,  # tlbwr
                0xBC000000,  # cache
                store(0x28, T1, 0, T0),
            ]
        )
        self.assertEqual(ram[0], 9)
        for name, word in (
            ("mfc0", (0x10 << 26) | (0x00 << 21) | (T1 << 16) | (12 << 11)),
            ("dmfc0", (0x10 << 26) | (0x01 << 21) | (T1 << 16) | (12 << 11)),
            ("eret", 0x42000018),
            ("tlbp", 0x42000008),
            ("mfc1", (0x11 << 26) | (0x00 << 21) | (T1 << 16)),
            ("dmfc1", (0x11 << 26) | (0x01 << 21) | (T1 << 16)),
            ("add.s", (0x11 << 26) | (0x10 << 21)),
            ("swc1", store(0x39, 2, 0, T0)),
            ("cfc1", (0x11 << 26) | (0x02 << 21) | (T1 << 16) | (31 << 11)),
            ("bc1f", (0x11 << 26) | (0x08 << 21) | (0 << 16) | 2),
            ("bc1t", (0x11 << 26) | (0x08 << 21) | (1 << 16) | 2),
            ("bc1fl", (0x11 << 26) | (0x08 << 21) | (2 << 16) | 2),
            ("bc1tl", (0x11 << 26) | (0x08 << 21) | (3 << 16) | 2),
        ):
            with self.subTest(name), self.assertRaisesRegex(boot_stub.StubError, "unsupported"):
                boot_stub.run(assemble(leave([word, NOP])))

    def test_unaligned_access_fails(self):
        for word in (
            immediate(0x23, T1, T0, 2),  # lw
            immediate(0x21, T1, T0, 1),  # lh
            immediate(0x37, T1, T0, 4),  # ld
            store(0x29, T1, 1, T0),  # sh
            store(0x2B, T1, 2, T0),  # sw
            store(0x3F, T1, 4, T0),  # sd
        ):
            with (
                self.subTest(f"{word:#010x}"),
                self.assertRaisesRegex(boot_stub.StubError, "unaligned"),
            ):
                boot_stub.run(assemble(leave([lui(T0, 0x8800), word])))

    def test_access_through_the_tlb_fails(self):
        with self.assertRaisesRegex(boot_stub.StubError, "through the TLB"):
            boot_stub.run(assemble(leave([lui(T0, 0x0800), store(0x2B, T1, 0, T0)])))

    def test_access_past_the_end_of_a_region_fails(self):
        memory = boot_stub.Memory(bytes(12))
        with self.assertRaisesRegex(boot_stub.StubError, "past the end"):
            memory.load(ROM_START + 8, 8)
        memory.main = bytearray(16)
        with self.assertRaisesRegex(boot_stub.StubError, "past the end"):
            memory.store(0x88000010, 4, 1)
        self.assertEqual(len(memory.main), 16)

    def test_stub_that_never_leaves_fails(self):
        forever = [lambda here: branch(0x04, ZERO, ZERO, here, here), NOP]
        with self.assertRaisesRegex(boot_stub.StubError, "did not leave"):
            boot_stub.run(assemble(forever), limit=1000)


class RomIdentityTests(unittest.TestCase):
    def test_missing_rom_names_the_file_and_what_was_found(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "ki-l99.u98").write_bytes(b"not a rom")
            with self.assertRaises(build_program_image.InputError) as caught:
                build_program_image.find_rom(Path(folder))
        message = str(caught.exception)
        self.assertIn("ki-l15d.u98", message)
        self.assertIn("ki-l99.u98 is an unknown file", message)

    def test_wrong_rom_is_rejected_with_its_hash(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ki-l15d.u98"
            path.write_bytes(bytes(0x80000))
            with self.assertRaisesRegex(build_program_image.InputError, "needs v1.5d"):
                build_program_image.read_rom(path)


def private_rom():
    folder = os.environ.get("ARCADE_ROM_DIR")
    path = Path(folder).expanduser() / build_program_image.ROM_NAME if folder else None
    return path if path and path.is_file() else None


@unittest.skipIf(private_rom() is None, "ARCADE_ROM_DIR has no v1.5d boot ROM")
class ProgramImageTests(unittest.TestCase):
    def test_program_image_matches_v15d(self):
        data = private_rom().read_bytes()
        if hashlib.sha1(data).hexdigest() in build_program_image.OTHER_ROMS:
            self.skipTest(f"ARCADE_ROM_DIR holds {build_program_image.describe(data)}, not v1.5d")
        # A damaged or unknown dump is an error, not a skip.
        rom = build_program_image.read_rom(private_rom())
        image = build_program_image.program_image(rom)
        self.assertEqual(len(image), 0x849F4)
        self.assertEqual(hashlib.sha256(image).hexdigest(), build_program_image.PROGRAM_SHA256)


if __name__ == "__main__":
    unittest.main()
