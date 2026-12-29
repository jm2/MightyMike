#!/usr/bin/env python3
"""Check that Data/Images/touchcontrols.png matches the layout the game expects.

Runs without third-party modules: the PNG is decoded with zlib.
Usage: TouchAtlasTests.py <repo root>
"""

import os
import re
import struct
import sys
import zlib


def fail(msg):
    print(f"FAIL: {msg}", file=sys.stderr)
    sys.exit(1)


def read_header(root):
    with open(os.path.join(root, "src", "Headers", "touch_controls.h"), encoding="utf-8") as f:
        text = f.read()

    def define(name):
        m = re.search(r"#define\s+" + name + r"\s+(\d+)", text)
        if not m:
            fail(f"{name} not found in touch_controls.h")
        return int(m.group(1))

    enum = re.search(r"typedef enum\s*\{(.*?)\}\s*TouchIconId;", text, re.S)
    if not enum:
        fail("TouchIconId enum not found")
    icons = re.findall(r"kTouchIcon_(\w+)", enum.group(1))
    return define("TOUCH_ATLAS_CELL_SIZE"), define("TOUCH_ATLAS_COLUMNS"), icons


def camel_to_snake(name):
    return re.sub(r"(?<!^)(?=[A-Z])", "_", name).lower()


def decode_png(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        fail("not a PNG")

    pos = 8
    width = height = None
    idat = b""
    while pos < len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or color != 6 or interlace != 0:
                fail(f"atlas must be 8-bit non-interlaced RGBA (depth={depth} color={color} interlace={interlace})")
        elif ctype == b"IDAT":
            idat += chunk
        elif ctype == b"IEND":
            break

    raw = zlib.decompress(idat)
    bpp = 4
    stride = width * bpp
    rows = []
    prev = bytearray(stride)
    i = 0
    for _ in range(height):
        ftype = raw[i]
        line = bytearray(raw[i + 1:i + 1 + stride])
        i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if ftype == 1:
                line[x] = (line[x] + a) & 0xFF
            elif ftype == 2:
                line[x] = (line[x] + b) & 0xFF
            elif ftype == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 0xFF
            elif ftype == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else b if pb <= pc else c
                line[x] = (line[x] + pred) & 0xFF
            elif ftype != 0:
                fail(f"bad PNG filter {ftype}")
        rows.append(bytes(line))
        prev = line
    return width, height, rows


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    cell, columns, icons = read_header(root)
    if not icons:
        fail("no icons in TouchIconId")

    # The generator must agree with the header
    with open(os.path.join(root, "tools", "make_touch_atlas.py"), encoding="utf-8") as f:
        gen = f.read()
    if not re.search(rf"^CELL = {cell}\b", gen, re.M):
        fail("tools/make_touch_atlas.py CELL differs from TOUCH_ATLAS_CELL_SIZE")
    if not re.search(rf"^COLUMNS = {columns}\b", gen, re.M):
        fail("tools/make_touch_atlas.py COLUMNS differs from TOUCH_ATLAS_COLUMNS")
    gen_icons = re.findall(r'^\s+"(\w+)",$', gen.split("ICONS = [", 1)[1].split("]", 1)[0], re.M)
    expected = [camel_to_snake(n) for n in icons]
    if gen_icons != expected:
        fail(f"generator icon order {gen_icons} differs from TouchIconId {expected}")

    rows_needed = (len(icons) + columns - 1) // columns
    width, height, rows = decode_png(os.path.join(root, "Data", "Images", "touchcontrols.png"))
    if (width, height) != (columns * cell, rows_needed * cell):
        fail(f"atlas is {width}x{height}, expected {columns * cell}x{rows_needed * cell}")

    for index in range(rows_needed * columns):
        cx = (index % columns) * cell
        cy = (index // columns) * cell
        opaque = 0
        edge_alpha = 0
        for y in range(cy, cy + cell, 2):
            row = rows[y]
            for x in range(cx, cx + cell, 2):
                a = row[x * 4 + 3]
                if a > 200:
                    opaque += 1
                if (y - cy < 2 or y - cy >= cell - 2 or x - cx < 2 or x - cx >= cell - 2) and a > 8:
                    edge_alpha += 1
        if index < len(icons):
            if opaque < (cell // 2) * (cell // 2) // 20:
                fail(f"icon {icons[index]} (cell {index}) is nearly empty")
            if edge_alpha:
                fail(f"icon {icons[index]} (cell {index}) bleeds into the cell border")
        elif opaque:
            fail(f"unused cell {index} is not empty")

    print(f"PASS: touch atlas {width}x{height}, {len(icons)} icons")
    return 0


if __name__ == "__main__":
    sys.exit(main())
