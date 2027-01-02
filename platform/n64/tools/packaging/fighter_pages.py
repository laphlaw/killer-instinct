"""Place independently decodable cinematic pages within the existing ROM budget."""

from collections import Counter
from functools import cache
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT))
from tools.verify.audit_cinematic_coverage import FIGHTERS, combat_tables, command_inventory, walk  # noqa: E402

PAGE_BYTES = 16384
LZ4_GUARD = 8
LZ4_FLAG = 1 << 31
ROWS_FLAG = 1 << 30
# Leave room for the runtime decoder and the SummerCart archive relocation.
ARCHIVE_RESERVE = 4096
# Give each measured high-overrun finisher the same share of the priority.
# Each action is evaluated against every opponent, as are the other finishers.
PRIORITY_ACTIONS = {("Fulgore", 98), ("Orchid", 97), ("Spinal", 97)}
PRIORITY_SHARE = 0.85


def descriptor_table(header):
    entries = re.findall(r"^\s*\{\d+,\d+,\d+,\{([\d,]+)\},\{([\d,]+)\}\},$", header, re.M)
    assert len(entries) == len(FIGHTERS) * 25
    return {
        divmod(i, 25): tuple(tuple(map(int, values.split(",")[:3])) for values in groups)
        for i, groups in enumerate(entries)
    }


def pose_reads(raw, group):
    at, extent, count = group
    if not extent:
        return None, []
    header = 8 + count * 4
    size, *offsets = struct.unpack_from(f"<{count + 1}I", raw, at + 4)
    assert header <= size <= extent and all(header <= offset <= size for offset in offsets)
    points = sorted(set(offsets) | {size})
    lengths = {start: end - start for start, end in zip(points, points[1:])}
    previous = 0
    frames = []
    for offset in offsets:
        if offset == size:
            offset = previous
        assert lengths[offset] >= 8
        frames.append((at + offset, lengths[offset]))
        previous = offset
    return (at, header), frames


def max_whole_cinematic_glow_bytes(raw, header):
    # Mirror the limits of effect_frame_cache.h. The cache otherwise falls
    # back to loading a whole glow group.
    largest = 0
    for _, glow in descriptor_table(header).values():
        _, group_bytes, frame_count = glow
        if group_bytes:
            _, poses = pose_reads(raw, glow)
            if frame_count > 128 or any(frame_bytes > 12288 for _, frame_bytes in poses):
                largest = max(largest, group_bytes)
    return largest


def covered_pages(prefix, start, size):
    if start + size <= prefix:
        return range(0)
    return range(
        (max(start, prefix) - prefix) // PAGE_BYTES, 1 + (start + size - 1 - prefix) // PAGE_BYTES
    )


def stream_reads(banks, descriptors):
    """Estimate page misses under the shared single-page decoder."""
    (body_head, body), (glow_head, glow) = (
        pose_reads(raw, desc) for (raw, _), desc in zip(banks, descriptors, strict=True)
    )
    misses = Counter()
    last = None

    def read(bank, span):
        nonlocal last
        if span:
            for page in covered_pages(banks[bank][1], *span):
                current = (bank, page)
                if current != last:
                    misses[current] += 1
                    last = current

    read(0, body_head)
    glow_bytes = descriptors[1][1]
    if 0 < glow_bytes <= 8192:
        read(1, descriptors[1][:2])
        glow = []
    for i in range(max(len(body), len(glow))):
        if i < len(body):
            read(0, body[i])
        if i < len(glow):
            read(1, glow_head)
            read(1, glow[i])
    return misses


def page_priorities(banks, header):
    generated = ROOT / "build/generated"
    combat = (generated / "combat_data.h").read_text()
    commands = (generated / "command_data.h").read_text()
    groups = descriptor_table(header)
    scripts, roots = combat_tables(combat)
    inputs = command_inventory(commands)
    scores = Counter()
    priority = Counter()

    @cache
    def reads(descriptors):
        return stream_reads(banks, descriptors)

    for character, actions in enumerate(roots):
        for kind, action, target in actions:
            key = FIGHTERS[character], action
            if kind != "action" or key not in inputs:
                continue
            requests, _, markers = walk(scripts, target)
            if not any(op in (73, 74, 75) for _, op, _ in markers):
                continue
            requests = {(owner, index) for _, op, owner, index in requests if op != 80}
            for opponent in range(len(FIGHTERS)):
                needed = {
                    groups[character if owner == "self" else opponent, index]
                    for owner, index in requests
                }
                for desc in needed:
                    scores.update(reads(desc))
            if key in PRIORITY_ACTIONS:
                primary = Counter()
                for index in sorted(
                    index for owner, index in requests if owner == "self" and index
                ):
                    desc = groups[character, index]
                    primary.update(reads(desc))
                    # An effect actor can request the complete body group in one draw.
                    burst = covered_pages(banks[0][1], *desc[0][:2])
                    for page in burst:
                        primary[0, page] += len(burst)
                total = primary.total()
                priority.update({page: misses / total for page, misses in primary.items()})

    total = scores.total()
    preferred = priority.total()
    return {
        page: (1 - PRIORITY_SHARE) * scores[page] / total
        + (PRIORITY_SHARE * priority[page] / preferred if preferred else 0)
        for page in scores.keys() | priority.keys()
    }


def padded(record):
    return (len(record) + 15) & ~15


def finisher_reads(raw, group, *, header=False, poses=(), tails=()):
    """Resolve one-based pose numbers to byte spans before splitting the bank into pages."""
    offset, size, count = group
    if not size or offset + size > len(raw):
        raise ValueError(f"Missing or out-of-bounds cinematic group at offset {offset}")
    if not (header or poses or tails):
        yield offset, size
        return

    for frame in (*poses, *tails):
        if not 1 <= frame <= count:
            raise ValueError(f"Pose {frame} outside cinematic range 1..{count}")
    head, frames = pose_reads(raw, group)
    if header:
        yield head
    for frame in poses:
        yield frames[frame - 1]
    # During sequential playback the preceding pose has already loaded the
    # start of a split pose. Only its last page incurred a cold read.
    for frame in tails:
        start, length = frames[frame - 1]
        yield start + length - 1, 1


def finisher_pages(banks, header):
    """Prioritize measured animation reads, including simultaneous victim reactions."""
    groups = descriptor_table(header)
    body, glow = 0, 1

    def pages(fighter, stream, bank, **reads):
        raw, prefix = banks[bank]
        group = groups[FIGHTERS.index(fighter), stream][bank]
        try:
            for span in finisher_reads(raw, group, **reads):
                for page in covered_pages(prefix, *span):
                    yield bank, page
        except ValueError as error:
            kind = "body" if bank == body else "glow"
            raise ValueError(f"{fighter} {kind} stream {stream}: {error}") from error

    # Axe Uppercut revisits both streams in reverse.
    yield from pages("Thunder", 11, body)
    yield from pages("Thunder", 11, glow)
    # Ice Pick opens with a glow and loads a reaction at impact.
    yield from pages("Glacius", 11, body, header=True, tails=(36,))
    yield from pages("Glacius", 11, glow, poses=(1,))
    yield from pages("Cinder", 12, body, tails=(4,))
    # Rain Dance starts the lightning, glow and reaction together.
    yield from pages("Thunder", 8, body)
    yield from pages("Thunder", 8, glow)
    yield from pages("Thunder", 1, body, tails=(47,))
    yield from pages("Thunder", 1, glow)
    yield from pages("Glacius", 5, body, header=True)
    # Sword Stab and its Ultimate share the first glow and victim reads.
    yield from pages("Jago", 1, glow)
    yield from pages("Orchid", 2, body, header=True)
    yield from pages("Combo", 2, body, header=True, tails=(4,))
    # Falling Car crosses two page boundaries during the impact.
    yield from pages("Jago", 8, body, tails=(12,))
    yield from pages("Orchid", 4, body, header=True, poses=(2, 19))
    # Lava Pool pairs the expanding pool with the victim's first pose.
    yield from pages("Cinder", 1, body, tails=(27,))
    yield from pages("Riptor", 4, body, header=True, poses=(1,))
    # Tail Stab reads a reaction header and a split pose on the same tick.
    yield from pages("Spinal", 2, body, header=True, poses=(18,))
    # Deadly Venom revisits its opening poses after they leave the cache.
    yield from pages("Riptor", 1, body, header=True, poses=(2, 5))


def body_row_spans(bank, header):
    """Find contiguous whole rows per page. Leave split rows and headers literal."""
    raw, prefix = bank
    pages = {}
    groups = {body for body, _ in descriptor_table(header).values() if body[1]}
    for group in sorted(groups):
        _, poses = pose_reads(raw, group)
        for start, size in sorted(set(poses)):
            rows = struct.unpack_from("<H", raw, start + 6)[0]
            pos = start + 8
            for _ in range(rows):
                length = raw[pos]
                assert length and pos + length <= start + size
                number, at = divmod(pos - prefix, PAGE_BYTES)
                if at + length <= PAGE_BYTES:
                    spans = pages.setdefault(number, [])
                    if spans and spans[-1][1] == at:
                        spans[-1] = spans[-1][0], at + length
                    else:
                        spans.append((at, at + length))
                pos += length
    return pages


def pack_body_rows(page, spans, compress):
    """Two concatenated Zstd frames give row fields and colors separate alphabets."""
    counts, flags, skips, widths, pixels = (bytearray() for _ in range(5))
    pos = last_skip = last_width = 0
    for start, end in spans:
        assert pos <= start < end <= len(page)
        pixels.extend(page[pos:start])
        pos = start
        while pos < end:
            stop = pos + page[pos]
            pos += 1
            count = 0
            while pos < stop:
                flag, skip, width = page[pos : pos + 3]
                flags.append(flag)
                # The first run usually moves only a few pixels between rows.
                skips.append(skip if count else (skip - last_skip) & 255)
                widths.append(width if count else (width - last_width) & 255)
                if not count:
                    last_skip, last_width = skip, width
                count += 1
                pos += 3
                pixels.extend(page[pos : pos + width])
                pos += width
            assert pos == stop <= end
            counts.append(count)
    pixels.extend(page[pos:])
    header = struct.pack(">3H", len(spans), len(counts), len(flags))
    header += b"".join(struct.pack(">2H", *span) for span in spans)
    fields = header + counts + flags + skips + widths
    assert len(fields) + len(pixels) == len(page) + len(header)
    # The decoder has 64 spare bytes at the end of each page.
    if len(header) > 64 or not pixels:
        return None
    a = compress(bytes(fields), (12, 19))
    b = compress(bytes(pixels), (12, 19))
    if len(a) < len(fields) and len(b) < len(pixels):
        return a + b
    return None


def pack_fighter_tails(
    banks,
    weights,
    compress_zstd,
    compress_lz4,
    *,
    row_spans=None,
    fast_page_budget=None,
    bonus_pages=(),
    bonus_bytes=0,
    direct_prefixes=None,
):
    records = []
    candidates = []
    extra = -ARCHIVE_RESERVE
    for bank, (raw, prefix) in enumerate(banks):
        records.append([])
        for number, at in enumerate(range(prefix, len(raw), PAGE_BYTES)):
            page = raw[at : at + PAGE_BYTES]
            original = compress_zstd(page, (12,))
            tighter = compress_zstd(page, (15, 19, 22))
            stock = tighter if padded(tighter) < padded(original) else original
            extra += padded(original) - padded(stock)
            flag = 0
            if bank == 0 and row_spans and number in row_spans:
                rows = pack_body_rows(page, row_spans[number], compress_zstd)
                if rows and padded(rows) < padded(stock):
                    stock, flag = rows, ROWS_FLAG
            records[bank].append((stock, flag))
            if importance := weights.get((bank, number)):
                fast = compress_lz4(page, PAGE_BYTES - LZ4_GUARD)
                if fast:
                    cost = padded(fast) - padded(stock)
                    benefit = importance * len(page)
                    candidates.append((benefit / max(1, cost), cost, bank, number, fast))

    # A measured cartridge can spend its remaining ROM room on these faster reads.
    if fast_page_budget is not None:
        extra = fast_page_budget
    for _, cost, bank, number, fast in sorted(candidates, reverse=True):
        if cost <= extra:
            records[bank][number] = fast, LZ4_FLAG
            extra -= cost

    # Never evict an existing fast page to accelerate another finisher.
    for bank, number in dict.fromkeys(bonus_pages):
        stock, flag = records[bank][number]
        if flag == LZ4_FLAG:
            continue
        raw, prefix = banks[bank]
        start = prefix + number * PAGE_BYTES
        fast = compress_lz4(raw[start : start + PAGE_BYTES], PAGE_BYTES - LZ4_GUARD)
        if fast:
            cost = padded(fast) - padded(stock)
            if cost <= bonus_bytes:
                records[bank][number] = fast, LZ4_FLAG
                bonus_bytes -= cost

    if direct_prefixes is None:
        direct_prefixes = [prefix for _, prefix in banks]
    for (raw, prefix), bank, direct in zip(banks, records, direct_prefixes, strict=True):
        # Keep the cinematic page numbers stable until all priorities and
        # bonuses are resolved. Ordinary reads use only fast or literal pages.
        if not 0 <= direct <= prefix or (prefix - direct) % PAGE_BYTES:
            raise ValueError("Direct prefix must leave whole pages before cinematics")
        ordinary = []
        for at in range(direct, prefix, PAGE_BYTES):
            page = raw[at : at + PAGE_BYTES]
            fast = compress_lz4(page, PAGE_BYTES - LZ4_GUARD)
            ordinary.append((fast, LZ4_FLAG) if fast else (page, 0))
        bank = ordinary + bank
        directory, payload = bytearray(), bytearray()
        for record, flag in bank:
            directory.extend(struct.pack(">II", len(payload), len(record) | flag))
            payload.extend(record)
            payload.extend(bytes(-len(record) % 16))
        count = sum(flag == LZ4_FLAG for _, flag in bank)
        print(f"  {count}/{len(bank)} fighter pages use LZ4")
        magic = b"KFZ2" if any(flag for _, flag in bank) else b"KFZ1"
        yield (
            struct.pack(">4s3I", magic, len(raw) - direct, PAGE_BYTES, len(bank))
            + directory
            + payload
        )
