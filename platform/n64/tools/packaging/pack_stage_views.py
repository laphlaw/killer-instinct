"""Losslessly pack individually addressable stage scroll views."""

from collections import Counter
from itertools import count
import heapq
import struct

CONTEXTS = 8
HEADER = struct.Struct(">8I")
ENTRY = struct.Struct(">II")
MAX_LENGTH = 20


def view_symbols(view):
    offset = 0
    while True:
        y = view[offset]
        offset += 1
        yield 0, y
        if y == 255:
            if offset < len(view):
                yield 1, view[offset]
                offset += 1
            assert offset == len(view)
            return
        tokens = view[offset]
        offset += 1
        yield 1, tokens
        for _ in range(tokens):
            lead = view[offset]
            offset += 1
            yield 2, lead
            for field in range(3, 8 if lead & 128 else 5):
                yield field, view[offset]
                offset += 1


def huffman_lengths(frequency):
    ids = count()
    heap = [(weight, next(ids), value) for value, weight in frequency.items()]
    heapq.heapify(heap)
    while len(heap) > 1:
        a, _, x = heapq.heappop(heap)
        b, _, y = heapq.heappop(heap)
        heapq.heappush(heap, (a + b, next(ids), (x, y)))
    lengths = bytearray(256)

    def visit(node, depth):
        if isinstance(node, tuple):
            visit(node[0], depth + 1)
            visit(node[1], depth + 1)
        else:
            lengths[node] = max(1, depth)

    visit(heap[0][2], 0)
    assert max(lengths) <= MAX_LENGTH
    return lengths


def canonical(lengths):
    code = 0
    prior = 0
    results = {}
    for size, symbol in sorted((size, symbol) for symbol, size in enumerate(lengths) if size):
        code <<= size - prior
        results[symbol] = (code, size)
        prior = size
        code += 1
    return results


def pack_stage_views(data):
    magic, version, arena, views, directory, start, extent, maximum = HEADER.unpack_from(data)
    assert magic == 0x4B495752 and version == 2 and directory == HEADER.size
    assert start == directory + views * ENTRY.size and len(data) == start + extent
    records = [
        data[start + at : start + at + length]
        for at, length in ENTRY.iter_unpack(data[directory:start])
    ]
    unique = {record: list(view_symbols(record)) for record in dict.fromkeys(records)}
    freq = [Counter() for _ in range(CONTEXTS)]
    for symbols in unique.values():
        for context, symbol in symbols:
            freq[context][symbol] += 1
    lengths = [huffman_lengths(hist) for hist in freq]
    codes = [canonical(table) for table in lengths]
    payload = bytearray()
    index = bytearray()
    entries = {}
    for record in records:
        if record not in entries:
            buf = bytearray()
            pending = 0
            bits = 0
            for context, symbol in unique[record]:
                code, size = codes[context][symbol]
                pending = (pending << size) | code
                bits += size
                while bits >= 8:
                    bits -= 8
                    buf.append(pending >> bits)
                    pending &= (1 << bits) - 1
            if bits:
                buf.append(pending << (8 - bits))
            buf.extend(bytes(len(buf) % 2))
            selected = buf if len(buf) < len(record) else record
            entries[record] = ENTRY.pack(len(payload), len(record) << 16 | len(selected))
            payload.extend(selected)
        index.extend(entries[record])
    codebook = b"".join(lengths)
    directory = HEADER.size + len(codebook)
    return (
        HEADER.pack(
            magic, 3, arena, views, directory, directory + len(index), len(payload), maximum
        )
        + codebook
        + index
        + payload
    )
