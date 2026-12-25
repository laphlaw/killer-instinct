"""Make the N64 tables for the flying combo lettering from the original combo bank.

reactor_hud_spans_data.h holds every flying glyph as packed source spans, for
the Coliseum HUD. storm_hud_peak_data.h and storm_hud_peak_palette.inc hold the
most expensive flight poses as rows the RSP draws, for the Castle Rooftop HUD.
Both read combo.bin and the glyph and flight tables in core/generated/hud_data.h.
"""

import re
from struct import unpack_from

STANDARD_TIMERS = (129, 127)
COLISEUM_TIMERS = (121, 123, 125, 131, 133, 135)
DMEM_ROW_BYTES = 160
DMEM_SOURCE_PIXELS = 480
DMEM_DESCRIPTORS = 136


def _bank(path):
    data = path.read_bytes()
    assert data[:4] == b"KICB"
    return data, [word & 32767 for word in unpack_from(">32H", data, 272)]


def _glyphs(source):
    table = source.split("ki_combo_flying[", 1)[1].split(";", 1)[0]
    glyphs = [tuple(map(int, fields)) for fields in re.findall(r"\{(\d+),(\d+)\}", table)]
    assert glyphs
    return glyphs


def _rows(frame, width, height, colors):
    offset = 8
    for _ in range(height):
        end = offset + frame[offset]
        assert offset < end <= len(frame)
        offset += 1
        column = 0
        spans = []
        while offset < end:
            column += frame[offset]
            offset += 1
            while offset < end:
                token = frame[offset]
                offset += 1
                if not token:
                    break
                left = column
                column += (token & 7) + 1
                color = token >> 3
                assert 0 <= left < column <= width
                if spans and spans[-1][1] == left and colors[spans[-1][2]] == colors[color]:
                    spans[-1] = (spans[-1][0], column, color)
                else:
                    spans.append((left, column, color))
        assert offset == end
        yield spans
    assert offset == len(frame)


def _pack_row(spans):
    codes = []
    previous = 0
    for left, right, color in spans:
        skip, length = left - previous, right - left
        assert 0 <= skip < 512 and 1 <= length < 512
        if skip <= 15 and length <= 127:
            codes.append((length << 9) | (skip << 5) | color)
        else:
            codes.extend(
                (
                    color | ((skip >> 8) << 5) | ((length >> 8) << 6),
                    ((skip & 255) << 8) | (length & 255),
                )
            )
        previous = right

    decoded = []
    index = column = 0
    while index < len(codes):
        token = codes[index]
        index += 1
        length = token >> 9
        if length:
            column += (token >> 5) & 15
        else:
            extension = codes[index]
            index += 1
            column += (extension >> 8) | ((token & 32) << 3)
            length = (extension & 255) | ((token & 64) << 2)
        decoded.append((column, column + length, token & 31))
        column += length
    assert decoded == spans
    return codes


def coliseum_spans(bank, dictionary):
    """Return reactor_hud_spans_data.h."""
    data, colors = _bank(bank)
    glyphs = _glyphs(dictionary.read_text())
    bank_hash = 2166136261
    for byte in data:
        bank_hash = ((bank_hash ^ byte) * 16777619) & 0xFFFFFFFF
    lines = [f"#define KI_REACTOR_COMBO_BANK_HASH UINT32_C(0x{bank_hash:08x})\n"]
    descriptions = {}
    for offset, size in dict.fromkeys(glyphs):
        frame = data[offset : offset + size]
        ox, oy, width, height = unpack_from("<hhHH", frame)
        assert len(frame) == size and 0 < width <= 320 and height > 0
        starts, codes = [0], []
        for row in _rows(frame, width, height, colors):
            codes.extend(_pack_row(row))
            starts.append(len(codes))
        assert starts[-1] < 65536
        for name, values in (("hud_rows", starts), ("hud_spans", codes)):
            lines.append(f"static const uint16_t {name}_{offset}[] = {{\n")
            for index in range(0, len(values), 16):
                lines.append("    " + ",".join(map(str, values[index : index + 16])) + ",\n")
            lines.append("};\n")
        descriptions[offset] = (
            f"    {{{ox},{oy},{width},{height},hud_rows_{offset},hud_spans_{offset}}},\n"
        )
    lines.append("static const KiFlyingGlyphSpans hud_atlas[] = {\n")
    lines.extend(descriptions[offset] for offset, _ in glyphs)
    lines.append("};\n")
    return "".join(lines)


def _project(frame, palette, timer, scale):
    ox, oy, width, height = unpack_from("<hhHH", frame)
    source = list(_rows(frame, width, height, palette))
    assert 0 < width <= 320 and height > 0 and scale > 0
    age = min(160 - timer, 28)
    anchor_y = 1280 * age - 28 * age * (age - 1)
    xq = 80 * 4096 + 2048 - ox * scale
    yq = anchor_y * 16 + 2048 + oy * scale
    y = yq >> 12
    phase = ((yq & 4095) ^ 4095) + 4096
    source_row = -1
    result = []
    for _ in range(height * scale >> 12):
        phase -= 4096
        while phase <= 4095:
            phase += scale
            source_row += 1
        assert 0 <= source_row < height
        if 0 <= y < 240:
            spans = []
            for left, right, color in source[source_row]:
                first = (xq + left * scale) >> 12
                last = (xq + right * scale) >> 12
                if first < last:
                    spans.append((first, last, color))
            if spans:
                result.append((y, spans))
        y -= 1
    return result, anchor_y


def _encode(values, palette):
    indices = [32 if v == 0x8000 else palette.index(v) for v in values]
    packet = bytearray()
    last, length = -1, 0
    for index in indices:
        if index == last and length < 255:
            length += 1
        else:
            if length:
                packet.extend((length, last))
            last, length = index, 1
    if length:
        packet.extend((length, last))
    packet.append(0)
    assert len(packet) <= DMEM_ROW_BYTES
    decoded = [
        v
        for p in range(0, len(packet) - 1, 2)
        for v in [([*palette, 0x8000])[packet[p + 1]]] * packet[p]
    ]
    assert decoded == values
    packet.extend(bytes(-len(packet) % 8))
    return packet


def castle_rooftop_peaks(bank, dictionary):
    """Return storm_hud_peak_data.h and storm_hud_peak_palette.inc."""
    data, colors = _bank(bank)
    source = dictionary.read_text()
    glyphs = _glyphs(source)
    flight = list(map(int, re.search(r"ki_combo_flight\[\d+\]=\{([^}]+)\}", source)[1].split(",")))
    generated, descriptors = [], []
    for timer in (*STANDARD_TIMERS, *COLISEUM_TIMERS):
        index = (159 - timer) & 0xFE
        scale, glyph = flight[index] * 32, flight[index + 1]
        start, size = glyphs[glyph]
        frame = data[start : start + size]
        assert len(frame) == size and len(frame) >= 8
        projected, yq = _project(frame, colors, timer, scale)
        lengths = {}
        for y, spans in projected:
            lengths[y] = sum(
                max(0, min(320, r + side) - max(0, left + side))
                for side in (0, 160)
                for left, r, _ in spans
            )
        assert lengths and all(0 <= y < 240 for y in lengths)
        total = sum(lengths.values())
        cut = min(
            range(min(lengths), max(lengths) + 1),
            key=lambda v: abs(3 * sum(n for y, n in lengths.items() if y >= v) - 2 * total),
        )
        assert 0 < cut < 240
        packets, rows = bytearray(), []
        for y, spans in projected:
            if y < cut:
                continue
            first = max(-160, spans[0][0] // 8 * 8)
            last = min(320, (spans[-1][1] + 7) // 8 * 8)
            if first >= last:
                continue
            width = last - first
            assert -160 <= first < 320 and first % 8 == 0 and last % 8 == 0
            assert 0 < width <= DMEM_SOURCE_PIXELS and width % 8 == 0
            assert len(packets) % 8 == 0 and len(packets) // 8 <= 65535
            row = [0x8000] * width
            for left, right, color in spans:
                for x in range(max(first, left), min(last, right)):
                    assert row[x - first] == 0x8000
                    row[x - first] = colors[color]
            rows.append((first, y, width, len(packets) // 8))
            packets.extend(_encode(row, colors))
        assert 0 < len(rows) <= DMEM_DESCRIPTORS
        assert all(rows[n][1] > rows[n + 1][1] for n in range(len(rows) - 1))
        # The overlay resolves every row with a fixed 160-byte aligned DMA.
        packets.extend(bytes(DMEM_ROW_BYTES))
        assert all(offset * 8 + DMEM_ROW_BYTES <= len(packets) for _, _, _, offset in rows)

        generated.append(f"static const _Alignas(16) uint8_t key_pixels_{timer}[]={{\n")
        generated.extend(
            ",".join(f"0x{v:02x}" for v in packets[i : i + 16]) + ",\n"
            for i in range(0, len(packets), 16)
        )
        generated.append("};\n")
        generated.append(f"static const _Alignas(16) HudFlightRow key_rows_{timer}[]={{\n")
        generated.extend("{%d,%u,%u,%u},\n" % row for row in rows)
        generated.append("};\n")
        descriptors.append(
            f"{{ {glyph},{scale},{yq},{cut},sizeof key_rows_{timer}/sizeof key_rows_{timer}[0],"
            f"key_rows_{timer},key_pixels_{timer} }},\n"
        )
    generated.append(f"#define KI_STANDARD_HUD_FLIGHT_PLANS {len(STANDARD_TIMERS)}\n")
    generated.append("static const HudFlightPose flight_plans[]={\n")
    generated.extend(descriptors)
    generated.append("};\n")
    palette = "HudPalette:\n    .hword " + ",".join(hex(c) for c in colors) + ",0x8000\n"
    return "".join(generated), palette
