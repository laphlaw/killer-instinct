"""Run a little-endian MIPS III boot stub until it jumps out of its ROM.

The Killer Instinct boot ROM (u98) does not hold the arcade program in plain
form. At power-on, a small stub in the ROM decompresses the program into main
RAM and then jumps to it. This module runs that stub unchanged and returns the
RAM it wrote.

It supports only what such a stub needs: integer instructions with 64-bit
registers, branch delay slots, and aligned loads and stores to RAM. Overflow
does not trap. MTC0, MTC1, DMTC1, CTC1, TLBWI, TLBWR and CACHE do nothing,
since they change no state the stub can read back; any other coprocessor
instruction, including every one that reads coprocessor state, stops the run. The TLB is not emulated, so an access through a mapped segment
also stops it. Reads from an address outside RAM and ROM return zero, and
writes there are dropped.

Each straight run of code, up to and including a branch and its delay slot,
is translated once into a Python function, which runs each time execution
reaches it. That is several times faster than decoding each instruction as
it runs.
"""

from dataclasses import dataclass

MASK32 = (1 << 32) - 1
MASK64 = (1 << 64) - 1

# Physical address map of the kinst board.
LOW_RAM_SIZE = 0x80000
MAIN_RAM_BASE = 0x08000000
MAIN_RAM_SIZE = 0x800000
ROM_BASE = 0x1FC00000
RESET_VECTOR = 0xBFC00000


class StubError(RuntimeError):
    """The stub did something this runner does not support."""


@dataclass
class Result:
    main_ram: bytearray
    low_ram: bytearray
    exit_address: int


class Memory:
    """RAM and ROM, seen through the KSEG0 and KSEG1 windows."""

    def __init__(self, rom):
        self.rom = bytes(rom)
        self.low = bytearray(LOW_RAM_SIZE)
        self.main = bytearray(MAIN_RAM_SIZE)

    def region(self, address):
        physical = address & 0x1FFFFFFF
        if MAIN_RAM_BASE <= physical < MAIN_RAM_BASE + MAIN_RAM_SIZE:
            return self.main, physical - MAIN_RAM_BASE
        if ROM_BASE <= physical < ROM_BASE + len(self.rom):
            return self.rom, physical - ROM_BASE
        if physical < LOW_RAM_SIZE:
            return self.low, physical
        return None, 0

    def _locate(self, address, size):
        if not 0x80000000 <= address < 0xC0000000:
            raise StubError(f"access at {address:#x} would go through the TLB")
        if address % size:
            raise StubError(f"unaligned {size}-byte access at {address:#x}")
        data, offset = self.region(address)
        if data is not None and offset + size > len(data):
            raise StubError(f"{size}-byte access at {address:#x} runs past the end of its region")
        return data, offset

    def load(self, address, size):
        data, offset = self._locate(address, size)
        if data is None:
            return 0
        return int.from_bytes(data[offset : offset + size], "little")

    def store(self, address, size, value):
        data, offset = self._locate(address, size)
        if data is not None and data is not self.rom:
            data[offset : offset + size] = (value & ((1 << 8 * size) - 1)).to_bytes(size, "little")

    def in_rom(self, address):
        physical = address & 0x1FFFFFFF
        return address >= 0x80000000 and ROM_BASE <= physical < ROM_BASE + len(self.rom)


def _sx(value):
    """Sign-extend the low 32 bits of value to 64 bits."""
    value &= MASK32
    return value | 0xFFFFFFFF00000000 if value & 0x80000000 else value


def _s64(value):
    return value - (1 << 64) if value >> 63 else value


def _ldl(word, k, old):
    """Little-endian LDL: the low k+1 bytes of word become the top of the register."""
    shift = 8 * (7 - k)
    return ((word << shift) & MASK64) | (old & ((1 << shift) - 1))


def _ldr(word, k, old):
    """Little-endian LDR: the bytes of word from k up become the bottom of the register."""
    shift = 8 * k
    return (word >> shift) | (old & ((MASK64 << (64 - shift)) & MASK64 if shift else 0))


# Templates for the value an instruction writes. {a} and {b} stand for the rs
# and rt registers, {sa} for the shift amount, {s} and {u} for the sign- and
# zero-extended immediate. 32-bit results are sign-extended, as on MIPS III.
SPECIAL = {
    0x00: "_sx({b} << {sa})",  # sll
    0x02: "_sx(({b} & 0xFFFFFFFF) >> {sa})",  # srl
    0x03: "_sx(_s64(_sx({b})) >> {sa})",  # sra
    0x04: "_sx({b} << ({a} & 31))",  # sllv
    0x06: "_sx(({b} & 0xFFFFFFFF) >> ({a} & 31))",  # srlv
    0x07: "_sx(_s64(_sx({b})) >> ({a} & 31))",  # srav
    0x14: "({b} << ({a} & 63)) & MASK64",  # dsllv
    0x16: "{b} >> ({a} & 63)",  # dsrlv
    0x17: "(_s64({b}) >> ({a} & 63)) & MASK64",  # dsrav
    0x20: "_sx({a} + {b})",  # add
    0x21: "_sx({a} + {b})",  # addu
    0x22: "_sx({a} - {b})",  # sub
    0x23: "_sx({a} - {b})",  # subu
    0x24: "{a} & {b}",  # and
    0x25: "{a} | {b}",  # or
    0x26: "{a} ^ {b}",  # xor
    0x27: "~({a} | {b}) & MASK64",  # nor
    0x2A: "int(_s64({a}) < _s64({b}))",  # slt
    0x2B: "int({a} < {b})",  # sltu
    0x2C: "({a} + {b}) & MASK64",  # dadd
    0x2D: "({a} + {b}) & MASK64",  # daddu
    0x2E: "({a} - {b}) & MASK64",  # dsub
    0x2F: "({a} - {b}) & MASK64",  # dsubu
    0x38: "({b} << {sa}) & MASK64",  # dsll
    0x3A: "{b} >> {sa}",  # dsrl
    0x3B: "(_s64({b}) >> {sa}) & MASK64",  # dsra
    0x3C: "({b} << ({sa} + 32)) & MASK64",  # dsll32
    0x3E: "{b} >> ({sa} + 32)",  # dsrl32
    0x3F: "(_s64({b}) >> ({sa} + 32)) & MASK64",  # dsra32
}
IMMEDIATE = {
    0x08: "_sx({a} + {s})",  # addi
    0x09: "_sx({a} + {s})",  # addiu
    0x0A: "int(_s64({a}) < {s})",  # slti
    0x0B: "int({a} < ({s} & MASK64))",  # sltiu
    0x0C: "{a} & {u}",  # andi
    0x0D: "{a} | {u}",  # ori
    0x0E: "{a} ^ {u}",  # xori
    0x0F: "_sx({u} << 16)",  # lui
    0x18: "({a} + {s}) & MASK64",  # daddi
    0x19: "({a} + {s}) & MASK64",  # daddiu
}
# Loads, as templates of the effective address {e}.
LOAD = {
    0x1A: "_ldl(load({e} & ~7, 8), {e} & 7, {b})",  # ldl
    0x1B: "_ldr(load({e} & ~7, 8), {e} & 7, {b})",  # ldr
    0x20: "((load({e}, 1) ^ 0x80) - 0x80) & MASK64",  # lb
    0x21: "((load({e}, 2) ^ 0x8000) - 0x8000) & MASK64",  # lh
    0x23: "_sx(load({e}, 4))",  # lw
    0x24: "load({e}, 1)",  # lbu
    0x25: "load({e}, 2)",  # lhu
    0x27: "load({e}, 4)",  # lwu
    0x37: "load({e}, 8)",  # ld
}
STORE = {0x28: 1, 0x29: 2, 0x2B: 4, 0x3F: 8}  # sb, sh, sw, sd
CACHE = 0x2F
# Coprocessor instructions that write nothing the stub can read back: MTC0,
# MTC1, DMTC1, CTC1, and the TLB writes TLBWI and TLBWR. Everything that reads
# coprocessor state is unsupported, among them MFC0, DMFC0, MFC1, CFC1, ERET,
# TLBR, TLBP, the BC1 branches and the FPU loads, stores and arithmetic.
IGNORED_MOVES = {(0x10, 0x04), (0x11, 0x04), (0x11, 0x05), (0x11, 0x06)}
IGNORED_TLB_WRITES = {0x02, 0x06}
BRANCH = {
    0x04: "{a} == {b}",  # beq
    0x05: "{a} != {b}",  # bne
    0x06: "_s64({a}) <= 0",  # blez
    0x07: "_s64({a}) > 0",  # bgtz
}
REGIMM = {0: "_s64({a}) < 0", 1: "_s64({a}) >= 0"}  # bltz, bgez


def _decode(word):
    imm = word & 0xFFFF
    signed = imm - 0x10000 if imm & 0x8000 else imm
    rs, rt = (word >> 21) & 31, (word >> 16) & 31
    return dict(
        op=word >> 26,
        rs=rs,
        rt=rt,
        rd=(word >> 11) & 31,
        fn=word & 63,
        values=dict(a=f"r[{rs}]", b=f"r[{rt}]", sa=(word >> 6) & 31, s=signed, u=imm),
    )


def _set(register, expression):
    return [f"r[{register}] = {expression}"] if register else []


def _unsupported(word, address):
    return [f"raise StubError('unsupported instruction {word:#010x} at {address:#x}')"]


def straight_line(word, address):
    """Python lines for an instruction that does not change the flow of control."""
    i = _decode(word)
    op, values = i["op"], i["values"]
    if op == 0 and i["fn"] in SPECIAL:
        return _set(i["rd"], SPECIAL[i["fn"]].format(**values))
    if op in IMMEDIATE:
        return _set(i["rt"], IMMEDIATE[op].format(**values))
    effective = f"(r[{i['rs']}] + {values['s']}) & 0xFFFFFFFF"
    if op in LOAD:
        return ["e = " + effective] + _set(i["rt"], LOAD[op].format(e="e", **values))
    if op in STORE:
        return [f"store({effective}, {STORE[op]}, r[{i['rt']}])"]
    if op == CACHE or (op, i["rs"]) in IGNORED_MOVES:
        return []
    if op == 0x10 and i["rs"] == 0x10 and i["fn"] in IGNORED_TLB_WRITES:
        return []
    return _unsupported(word, address)


def branch(word, address):
    """Describe an instruction that changes the flow of control, or return None.

    Returns (lines to run before the delay slot, condition or None if the
    transfer always happens, target expression).
    """
    i = _decode(word)
    op, fn, values = i["op"], i["fn"], i["values"]
    if op == 0 and fn in (0x08, 0x09):  # jr, jalr
        link = _set(i["rd"], _sx(address + 8)) if fn == 0x09 else []
        return [f"target = r[{i['rs']}]"] + link, None, "target"
    if op in (0x02, 0x03):  # j, jal
        target = ((address + 4) & 0xF0000000) | ((word & 0x3FFFFFF) << 2)
        return (_set(31, _sx(address + 8)) if op == 0x03 else []), None, str(_sx(target))
    if op in BRANCH or (op == 0x01 and i["rt"] in REGIMM):
        condition = (BRANCH[op] if op in BRANCH else REGIMM[i["rt"]]).format(**values)
        return [f"taken = {condition}"], "taken", str(_sx(address + 4 + (values["s"] << 2)))
    if op == 0x01 or 0x14 <= op <= 0x17 or (op == 0 and fn in (0x0C, 0x0D)):
        # Branch-likely, link and trap forms, SYSCALL and BREAK.
        return _unsupported(word, address), None, "0"
    return None


def _transfer(memory, address):
    """Lines for the branch at address and its delay slot, ending in a return."""
    before, condition, target = branch(memory.load(address, 4), address)
    slot = memory.load(address + 4, 4)
    nested = branch(slot, address + 4)
    following = _sx(address + 8)
    if nested is None:
        lines = before + straight_line(slot, address + 4)
        if condition is None:
            return lines + [f"return {target}"]
        return lines + [f"return {target} if {condition} else {following}"]
    # A branch in a delay slot. The stub uses this to branch whichever way a
    # test goes: when the first branch is taken, the second must not be, and
    # when it is not taken, the second is an ordinary branch.
    nested_before, nested_condition, _ = nested
    if nested_condition is None or len(nested_before) != 1:
        return _unsupported(slot, address + 4)
    check = [
        nested_before[0],
        f"if {nested_condition}: raise StubError('two branches taken at {address:#x}')",
        f"return {target}",
    ]
    if condition is None:
        return before + check
    return (
        before
        + [f"if {condition}:"]
        + [f"    {line}" for line in check]
        + [f"return {_sx(address + 4)}"]
    )


RUNTIME = dict(_sx=_sx, _s64=_s64, _ldl=_ldl, _ldr=_ldr, MASK64=MASK64, StubError=StubError)


def translate(memory, address):
    """Compile the code from address through the next branch's delay slot.

    The compiled function takes the register list and returns the address
    to continue at.
    """
    lines = []
    cursor = address
    while True:
        if not memory.in_rom(cursor + 4):
            raise StubError(f"execution runs off the end of the ROM at {cursor:#x}")
        word = memory.load(cursor, 4)
        if branch(word, cursor) is not None:
            lines += _transfer(memory, cursor)
            break
        lines += straight_line(word, cursor)
        cursor += 4
    source = "def block(r):\n" + "".join(f"    {line}\n" for line in lines)
    namespace = dict(RUNTIME, load=memory.load, store=memory.store)
    exec(compile(source, f"<stub code at {address:#x}>", "exec"), namespace)
    return namespace["block"]


def run(rom, *, entry=RESET_VECTOR, limit=100_000_000):
    """Run the stub from entry until it jumps out of the ROM.

    limit bounds the number of translated blocks run, so a stub that never
    leaves the ROM fails instead of running forever.
    """
    memory = Memory(rom)
    registers = [0] * 32
    blocks = {}
    address = entry
    for _ in range(limit):
        if not memory.in_rom(address):
            return Result(memory.main, memory.low, address)
        if address & 3:
            raise StubError(f"jump to unaligned address {address:#x}")
        block = blocks.get(address)
        if block is None:
            block = blocks[address] = translate(memory, address)
        address = block(registers) & MASK32
    raise StubError(f"the stub did not leave the ROM within {limit} blocks")
