#!/usr/bin/env python3
"""Read the current KI crash log before restarting or uploading another ROM."""

import argparse
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from hardware.cartridge_lock import CartridgeBusy, CartridgeLock
from hardware.sc64_config import add_connection_arguments


PAGE_BYTES = 4096
HISTORY_SLOTS = 32
HISTORY_RECORD = struct.Struct(">17I48s")
STACK_OFFSET = 3840
STACK_RECORD = struct.Struct(">12I64s32I")
CONTEXT_HEADER = struct.Struct(">3I")
CONTEXT_VM = struct.Struct(">11I")
CONTEXT_TICK = struct.Struct(">7I")
CONTEXT_TICKS = 120
RSP_SLOT = struct.Struct(">I28s")
RSP_EVENT = struct.Struct(">7I28s")
RSP_SLOTS = 15
RSP_EVENTS = 64
CHECKPOINTS = (
    "boot",
    "before UI release",
    "after UI release",
    "before audio handoff",
    "after audio handoff",
    "arena open",
    "arena ready",
    "allocation failed",
)


def read_pages(deployer, port):
    with tempfile.TemporaryDirectory() as directory:
        output = Path(directory) / "crash.bin"
        subprocess.run(
            [str(deployer), "-p", port, "dump", "0x03feb000", str(4 * PAGE_BYTES), str(output)],
            check=True,
            stdout=subprocess.DEVNULL,
            timeout=15,
        )
        data = output.read_bytes()
    if len(data) != 4 * PAGE_BYTES:
        raise ValueError("Incomplete SummerCart memory read")
    return tuple(data[i : i + PAGE_BYTES] for i in range(0, len(data), PAGE_BYTES))


def decode_crash(data):
    if data[:4] != b"KICR":
        return None
    (size,) = struct.unpack_from(">I", data, 4)
    if not 0 < size <= len(data) - 8:
        raise ValueError("Invalid KI crash log length")
    return data[8 : 8 + size].decode("utf-8", errors="replace").rstrip()


def read_crash(deployer, port):
    rsp_page, crash_page, history_page, context_page = read_pages(deployer, port)
    crash = decode_crash(crash_page)
    history = decode_history(history_page)
    stack = decode_stack(history_page)
    if not (crash or stack):
        return None
    return "\n\n".join(
        filter(
            None,
            (
                crash,
                format_stack(stack) if stack else None,
                format_rsp_overlays(rsp_page, history_page),
                format_context(context_page) if stack else None,
                format_history(history) if history else None,
            ),
        )
    )


def decode_stack(data):
    if data[STACK_OFFSET : STACK_OFFSET + 4] not in (b"KIS2", b"KIS3"):
        return None
    _, kind, pc, count, *rest = STACK_RECORD.unpack_from(data, STACK_OFFSET)
    if kind not in (1, 2) or count > 32:
        raise ValueError("Invalid saved KI stack record")
    return (
        kind,
        pc,
        rest[:8],
        rest[8].split(b"\0", 1)[0].decode("utf-8", errors="replace"),
        rest[9 : 9 + count],
    )


def format_stack(stack, elf=None, addr2line=None):
    kind, pc, match, expression, frames = stack
    arena, old_phase, phase, mode, bout, tick, p1, p2 = match
    label = "assertion" if kind == 1 else "CPU exception"
    lines = [
        f"Last saved stack ({label})",
        f"arena={arena} phases={old_phase}->{phase} mode={mode} bout={bout} tick={tick} fighters={p1}/{p2}",
    ]
    if expression:
        lines.append(f"Assertion: {expression}")
    addresses = ([pc] if pc else []) + frames
    if elf and addresses:
        lines.append(
            subprocess.check_output(
                [addr2line, "-a", "-f", "-i", "-C", "-e", str(elf), *[hex(a) for a in addresses]],
                text=True,
                timeout=15,
            ).rstrip()
        )
    else:
        lines.extend(f"  0x{address:08x}" for address in addresses)
    if not frames:
        lines.append("Stack unwinding did not complete.")
    return "\n".join(lines)


def format_rsp_overlays(data, history_page, elf=None, addr2line=None):
    if history_page[STACK_OFFSET : STACK_OFFSET + 4] != b"KIS3" or data[:4] != b"KIR1":
        return None
    (count,) = struct.unpack_from(">I", data, 4)
    if count > RSP_EVENTS:
        return "Invalid saved RSP overlay history."

    slots = ["reserved"] + ["free"] * RSP_SLOTS
    offset = 8
    for slot in range(1, RSP_SLOTS + 1):
        span, name = RSP_SLOT.unpack_from(data, offset)
        offset += RSP_SLOT.size
        if not span:
            continue
        if slot + span > len(slots) or any(owner != "free" for owner in slots[slot : slot + span]):
            return "Invalid saved RSP overlay slot table."
        owner = name.split(b"\0", 1)[0].decode("utf-8", errors="replace") or "<unnamed>"
        slots[slot : slot + span] = [owner] * span

    events = list(RSP_EVENT.iter_unpack(data[offset : offset + count * RSP_EVENT.size]))
    call_sites = {}
    if elf:
        callers = sorted({caller for *_, caller, _name in events if caller})
        if callers:
            # On MIPS the return address follows both the call and its delay slot.
            locations = subprocess.check_output(
                [addr2line, "-f", "-C", "-e", str(elf), *[hex(pc - 8) for pc in callers]],
                text=True,
                timeout=15,
            ).splitlines()
            call_sites = dict(zip(callers, zip(locations[::2], locations[1::2])))
    lines = [
        "RSP overlay snapshot",
        *(f"  slot {slot:2}: {owner}" for slot, owner in enumerate(slots)),
    ]
    operations = (
        "registration interrupted",
        "registered",
        "release interrupted",
        "released",
        "closed",
    )
    lines.append(f"RSP overlay history ({count} events, oldest first)")
    for operation, slot, span, arena, bout, tick, caller, name in events:
        if not 1 <= operation <= len(operations) or slot > RSP_SLOTS or span > RSP_SLOTS:
            return "Invalid saved RSP overlay event."
        name = name.split(b"\0", 1)[0].decode("utf-8", errors="replace")
        detail = (
            f" {name or '<unnamed>'} slot={slot or 'auto'} span={span}" if operation != 5 else ""
        )
        location = " ".join(call_sites[caller]) if caller in call_sites else ""
        lines.append(
            f"  {operations[operation - 1]}{detail} "
            f"arena={arena} bout={bout} tick={tick} caller=0x{caller:08x}"
            + (f" {location}" if location else "")
        )
    return "\n".join(lines)


def format_context(data):
    if data[:4] != b"KIV1":
        return None
    _, count, has_vm = CONTEXT_HEADER.unpack_from(data)
    if count > CONTEXT_TICKS or has_vm not in (0, 1):
        return "Invalid saved KI crash context."
    lines = []
    if has_vm:
        (
            tick,
            stage,
            player,
            character,
            action,
            script,
            opcode,
            target,
            target_character,
            index,
            operand,
        ) = CONTEXT_VM.unpack_from(data, CONTEXT_HEADER.size)
        reason = "index out of range" if index >= 25 else "cinematic body missing"
        lines.append(
            f"Combat VM failure: tick={tick} stage={stage} player={player + 1} "
            f"fighter={character} action={action} script=0x{script:08x} opcode={opcode}"
        )
        lines.append(
            f"Cinematic lookup: target_player={target + 1} fighter={target_character} "
            f"index={index} operand_y={operand} reason={reason}"
        )
    if count:
        lines.append(f"Pre-crash input history ({count} ticks, oldest first)")
        start = CONTEXT_HEADER.size + CONTEXT_VM.size
        for n in range(count):
            tick, stage, p1, p2, a1, a2, hit = CONTEXT_TICK.unpack_from(
                data, start + n * CONTEXT_TICK.size
            )
            lines.append(
                f"  tick={tick} stage={stage} inputs={p1:08x}/{p2:08x} actions={a1}/{a2} hit={hit}"
            )
    return "\n".join(lines)


def decode_history(data):
    if data[:4] != b"KIH1":
        return []
    records = []
    for slot in range(HISTORY_SLOTS):
        row = HISTORY_RECORD.unpack_from(data, 4 + slot * HISTORY_RECORD.size)
        sequence, checkpoint = row[:2]
        if (
            sequence
            and (sequence - 1) % HISTORY_SLOTS == slot
            and 1 <= checkpoint <= len(CHECKPOINTS)
        ):
            records.append(row)
    return sorted(records)


def format_history(records):
    lines = ["Pre-crash history (oldest first)"]
    for row in records:
        (
            sequence,
            checkpoint,
            arena,
            old_phase,
            phase,
            mode,
            bout,
            tick,
            p1,
            p2,
            free,
            fragmented,
            used,
            bank,
            audio_load,
            detail,
            alignment,
            path,
        ) = row
        asset = path.split(b"\0", 1)[0].decode("utf-8", errors="replace")
        label = CHECKPOINTS[checkpoint - 1]
        line = f"{sequence:3} {label}: free={free} fragmented={fragmented} used={used}"
        if checkpoint != 1:
            line += (
                f" arena={arena} phases={old_phase}->{phase} mode={mode} bout={bout} "
                f"tick={tick} fighters={p1}/{p2} audio_handoff={audio_load}"
            )
        if asset:
            line += f" asset={asset} bank_bytes={bank}"
        if checkpoint == 7:
            line += f" decoded_bytes={detail}"
        elif checkpoint == 8:
            line += f" requested_bytes={detail} alignment={alignment}"
        lines.append(line)
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_connection_arguments(parser)
    parser.add_argument(
        "--history", action="store_true", help="Show recent checkpoints even without a crash"
    )
    parser.add_argument("--elf", type=Path, help="Resolve addresses using the exact build ELF")
    parser.add_argument("--addr2line", default="mips64-elf-addr2line")
    args = parser.parse_args()
    try:
        with CartridgeLock(args.port, "crash read"):
            rsp_page, crash_page, history_page, context_page = read_pages(args.deployer, args.port)
        crash = decode_crash(crash_page)
        history = decode_history(history_page)
        stack = decode_stack(history_page)
        stack_text = format_stack(stack, args.elf, args.addr2line) if stack else None
        overlays = format_rsp_overlays(rsp_page, history_page, args.elf, args.addr2line)
    except (OSError, ValueError, CartridgeBusy, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")
    if crash is None and stack_text is None:
        if args.history and history:
            print("No saved KI crash log.\n")
            print(format_history(history))
            return
        parser.exit(1, "No saved KI crash log in SummerCart memory.\n")
    if crash:
        print(crash)
    if stack_text:
        if crash:
            print()
        print(stack_text)
        if overlays:
            print("\n" + overlays)
        context = format_context(context_page)
        if context:
            print("\n" + context)
    if history:
        print("\n" + format_history(history))


if __name__ == "__main__":
    main()
