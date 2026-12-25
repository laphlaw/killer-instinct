#!/usr/bin/env python3
"""Execute original working-input instruction words and emit a selector corpus.

Interprets the retained image's own little-endian words (not listing text) for
02870..02994 save/selector/replacement, 02a6c..02a78 freeze gate and
02088..0209c normal exit. Only the MIPS subset these ranges use is decoded; any
other opcode, out-of-range fetch or unexpected store aborts. Output lines:

  S gp v9f10 v84f8 a54 aE4 v9f2c d61f4 v8520 v8523 r6228 r6229 r622a f24 \
    stop replaced word aux_cleared saved n field...
  F freeze target
  R gp saved stored(0/1) word

Fields are the original read addresses mapped to KiWorkingGateField indices.
--domain native restricts bound fields to values the native owners represent.
"""

import argparse
import hashlib
import random
import struct
import sys

BASE = 0x88000000
K1 = 0x88087280
FP = 0x8808BC00
FIELDS = [  # KiWorkingGateField order.
    ("9f10", 1),
    ("84f8", 4),
    ("a54", 2),
    ("aE4", 1),
    ("9f2c", 2),
    ("61f4", 4),
    ("8520", 1),
    ("8523", 1),
    ("6228", 1),
    ("6229", 1),
    ("622a", 1),
    ("f24", 1),
]


def field_address(name, gp):
    # Signed LUI8809 offsets: 8809:9f10 is 88089f10, 8809:84f8 is 880884f8.
    fixed = {
        "9f10": 0x88089F10,
        "84f8": 0x880884F8,
        "9f2c": 0x88089F2C,
        "61f4": 0x880861F4,
        "8520": 0x88088520,
        "8523": 0x88088523,
        "6228": 0x88086228,
        "6229": 0x88086229,
        "622a": 0x8808622A,
    }
    if name in fixed:
        return fixed[name]
    actor = FP + gp * 0x100
    return actor + {"a54": 0x54, "aE4": 0xE4, "f24": 0x24}[name]


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v):
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class Machine:
    def __init__(self, image, memory, gp, start, stops):
        self.image, self.mem, self.reg = image, memory, [0] * 32
        self.reg[27] = K1 + 4 * gp
        self.reg[30] = FP + 0x100 * gp
        self.reg[28] = gp
        self.pc, self.stops = start, stops
        self.reads, self.stores = [], []

    def fetch(self, address):
        offset = address - BASE
        if not 0x2000 <= offset < 0x3000:
            raise SystemExit(f"fetch outside audited range {address:#x}")
        return struct.unpack_from("<I", self.image, offset)[0]

    def load(self, address, width, signed):
        if address not in self.mem:
            raise SystemExit(f"unmodelled read {address:#x}")
        value = 0
        for i in range(width):
            value |= self.mem.get(address + i, 0) << (8 * i)
        self.reads.append(address)
        if signed:
            value = {1: lambda v: v - 0x100 if v & 0x80 else v, 2: s16, 4: s32}[width](value)
        return value & 0xFFFFFFFF

    def run(self):
        delay_target = None
        while True:
            if delay_target is None and self.pc in self.stops:
                return self.pc
            word = self.fetch(self.pc)
            next_pc = self.pc + 4
            branch = self.execute(word)
            if delay_target is not None:
                self.pc, delay_target = delay_target, None
                continue
            if branch is not None:
                taken, target = branch
                # Execute the delay slot, then transfer.
                self.pc = next_pc
                delay_target = target if taken else next_pc + 4
                continue
            self.pc = next_pc

    def execute(self, word):
        r, op = self.reg, word >> 26
        rs, rt, rd = (word >> 21) & 31, (word >> 16) & 31, (word >> 11) & 31
        imm, simm = word & 0xFFFF, s16(word)
        target = (self.pc + 4 + (simm << 2)) & 0xFFFFFFFF

        def setr(index, value):
            if index:
                r[index] = value & 0xFFFFFFFF

        if op == 0:
            funct, shamt = word & 63, (word >> 6) & 31
            if funct == 0:
                setr(rd, r[rt] << shamt)
            elif funct == 0x21:
                setr(rd, r[rs] + r[rt])
            elif funct == 0x23:
                setr(rd, r[rs] - r[rt])
            elif funct == 0x25:
                setr(rd, r[rs] | r[rt])
            elif funct == 0x2A:
                setr(rd, int(s32(r[rs]) < s32(r[rt])))
            else:
                raise SystemExit(f"unsupported special {word:#010x} at {self.pc:#x}")
            return None
        if op == 1 and rt == 1:
            return (s32(r[rs]) >= 0, target)
        if op == 2:
            return (True, ((self.pc + 4) & 0xF0000000) | ((word & 0x3FFFFFF) << 2))
        if op == 4:
            return (r[rs] == r[rt], target)
        if op == 5:
            return (r[rs] != r[rt], target)
        if op == 9:
            setr(rt, r[rs] + simm)
        elif op == 0x0A:
            setr(rt, int(s32(r[rs]) < simm))
        elif op == 0x0D:
            setr(rt, r[rs] | imm)
        elif op == 0x0F:
            setr(rt, imm << 16)
        elif op in (0x20, 0x21, 0x23, 0x24, 0x25):
            width = {0x20: 1, 0x24: 1, 0x21: 2, 0x25: 2, 0x23: 4}[op]
            setr(rt, self.load((r[rs] + simm) & 0xFFFFFFFF, width, op in (0x20, 0x21)))
        elif op == 0x2B:
            self.stores.append(((r[rs] + simm) & 0xFFFFFFFF, r[rt]))
        else:
            raise SystemExit(f"unsupported opcode {word:#010x} at {self.pc:#x}")
        return None


def put(memory, address, width, value):
    for i in range(width):
        memory[address + i] = (value >> (8 * i)) & 0xFF


VALUES = {
    "9f10": [0, 0x5A, 1, 0xFF],
    "84f8": [0, 1, 0x90531, 0xFFFFFFFF],
    "a54": [0, 1, 0x2000, 0xFFFF],
    "aE4": [0, 1, 0xFF],
    "9f2c": [0, 1, 0x100, 0xFFFF],
    "61f4": [
        -0x80000000,
        -1,
        0,
        0x8FFF,
        0x9000,
        0x9FFF,
        0xA000,
        0xBFFF,
        0xC000,
        0xC001,
        0x7FFFFFFF,
    ],
    "8520": [0, 43, 0xFF],
    "8523": [0, 1, 0xFF],
    "6228": [0, 0x1F, 0x20, 0x21, 0xFF],
    "6229": [0, 1, 0xFF],
    "622a": [0, 1, 2, 0xFF],
    "f24": [0, 1, -1, 0x7F, -0x80],
}
# Values the bound native owners can hold (ki_game_working_input_gates): facing
# 02/FE, loser slot0/1, unsaturated9f2c, non-negative live distance.
NATIVE_VALUES = dict(
    VALUES,
    **{
        "a54": [0, 1, 0x2000, 0x7800, 0xFFFF],
        "9f2c": [0, 1, 0x100, 0xFFFE],
        "622a": [0, 1],
        "f24": [2, -2],
        "61f4": [0, 0x8FFF, 0x9000, 0x9FFF, 0xA000, 0xBFFF, 0xC000, 0xC001, 0x7FFFFFFF],
    },
)


def selector_case(image, gp, values, word, aux):
    memory = {}
    for name, width in FIELDS:
        put(memory, field_address(name, gp), width, values[name] & ((1 << (8 * width)) - 1))
    put(memory, 0x88088524, 1, 0xA5)  # Dead02928 read.
    put(memory, K1 + 4 * gp, 4, word)
    put(memory, K1 + 4 * gp + 8, 4, aux)
    machine = Machine(image, memory, gp, 0x88002870, {0x88002994})
    stop = machine.run()
    by_address = {field_address(name, gp): index for index, (name, _) in enumerate(FIELDS)}
    reads = [by_address[a] for a in machine.reads if a not in (K1 + 4 * gp, 0x88088524)]
    saved, replaced, new_word, cleared = None, 0, word, 0
    for address, value in machine.stores:
        if address == 0x8808851C:
            saved = value
        elif address == K1 + 4 * gp:
            replaced, new_word = 1, value
        elif address == K1 + 4 * gp + 8 and value == 0:
            cleared = 1
        else:
            raise SystemExit(f"unexpected store {address:#x}")
    if saved != word or machine.reads[0] != K1 + 4 * gp:
        raise SystemExit("save prefix mismatch")
    if 0x88088524 in machine.reads:
        dead = machine.reads.index(0x88088524)
        if machine.reads[dead + 1] != 0x88086228:
            raise SystemExit("dead8524 read not immediately overwritten by6228")
    return stop, replaced, new_word, cleared, saved, reads


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--image", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--cases", type=int, default=60000)
    parser.add_argument("--seed", type=int, default=0x851C)
    parser.add_argument("--domain", choices=("source", "native"), default="source")
    args = parser.parse_args()
    domain = NATIVE_VALUES if args.domain == "native" else VALUES
    image = open(args.image, "rb").read()
    rng = random.Random(args.seed)
    lines, decisions = [], set()
    names = [name for name, _ in FIELDS]
    for case in range(args.cases):
        gp = case & 1
        values = {name: rng.choice(domain[name]) for name in names}
        word = rng.getrandbits(32)
        aux = rng.getrandbits(32) | 1
        stop, replaced, new_word, cleared, saved, reads = selector_case(
            image, gp, values, word, aux
        )
        decisions.add((replaced, new_word if replaced else None, tuple(reads)))
        fields = " ".join(str(values[name]) for name in names)
        lines.append(
            f"S {gp} {fields} {word} {aux} {stop} {replaced} {new_word} {cleared} "
            f"{saved} {len(reads)} {' '.join(map(str, reads))}"
        )
    for freeze in (0, 1, 0x80, 0xFF):
        memory = {}
        put(memory, 0x88087AEC, 1, freeze)
        machine = Machine(image, memory, 0, 0x88002A6C, {0x880021C8, 0x88002A7C})
        lines.append(f"F {freeze} {machine.run()}")
    for gp in (0, 1, 2, 31):
        memory = {}
        saved = 0x80000000 | (gp * 0x01010101) | 0x00020180
        put(memory, 0x8808851C, 4, saved)
        machine = Machine(image, memory, gp, 0x88002088, {0x880021C8, 0x880020A0})
        machine.run()
        stored = [v for a, v in machine.stores if a == K1 + 4 * gp]
        if len(machine.stores) != len(stored):
            raise SystemExit("unexpected exit store")
        lines.append(f"R {gp} {saved} {int(bool(stored))} {stored[0] if stored else 0}")
    text = "\n".join(lines) + "\n"
    open(args.out, "w").write(text)
    code = b"".join(
        image[a - BASE : b - BASE]
        for a, b in ((0x88002870, 0x88002994), (0x88002A6C, 0x88002A7C), (0x88002088, 0x880020A0))
    )
    print(
        f"cases={args.cases} distinct_paths={len(decisions)} "
        f"code_sha256={hashlib.sha256(code).hexdigest()} "
        f"corpus_sha256={hashlib.sha256(text.encode()).hexdigest()}"
    )


if __name__ == "__main__":
    sys.exit(main())
