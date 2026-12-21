#!/usr/bin/env python3
"""The letters Zirah draws Urdu and Pashto in.

    scripts/letters.py FOLDER

FOLDER has Google Fonts' NotoNastaliqUrdu.ttf and NotoNaskhArabic.ttf (the
variable ones, SIL Open Font License, no reserved names). Both go into the
image as they are, for web pages and documents that ask for them by name, and
once more as "Zirah Nastaliq" and "Zirah Naskh", which Zirah's own windows
use beside Inter and the other themes' fonts: the same drawings, with

  - a size that matches the Latin letters beside them (Naskh is drawn smaller
    than Latin letters of the same size, so it's made about a sixth bigger);
  - a line that fits a window's rows: Noto Nastaliq asks for two and a half
    times the letters' size for every line.

Only numbers in the font's tables change (head, hhea, OS/2, name); no outline
does. Needs nothing but Python.
"""
import struct
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "mkosi/mkosi.extra/usr/share/fonts/truetype/zirah"

# file, name, bigger by, the line above and below the baseline (of the size asked for)
FONTS = [
    ("NotoNastaliqUrdu.ttf", "Zirah Nastaliq", 1.06, 1.36, 0.56),
    ("NotoNaskhArabic.ttf", "Zirah Naskh", 1.17, 1.02, 0.46),
]


def checksum(data):
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}I", data)) & 0xFFFFFFFF


def renamed(table, old, new):
    fmt, count, at = struct.unpack(">3H", table[:6])
    records, text = [], b""
    for i in range(count):
        p, e, l, n, size, off = struct.unpack(">6H", table[6 + 12 * i:18 + 12 * i])
        raw = table[at + off:at + off + size]
        code = "mac_roman" if p == 1 else "utf-16-be"
        s = raw.decode(code)
        if n in (1, 3, 4, 6, 16, 25):
            s = s.replace(old, new).replace(old.replace(" ", ""), new.replace(" ", ""))
        elif n == 5:
            s += "; Zirah: size and line height changed"
        raw = s.encode(code)
        records.append(struct.pack(">6H", p, e, l, n, len(raw), len(text)))
        text += raw
    assert fmt == 0
    return struct.pack(">3H", 0, count, 6 + 12 * count) + b"".join(records) + text


def made(data, old, new, bigger, above, below):
    count = struct.unpack(">H", data[4:6])[0]
    tables = {}
    for i in range(count):
        tag, _, off, size = struct.unpack(">4sIII", data[12 + 16 * i:28 + 16 * i])
        tables[tag] = bytearray(data[off:off + size])
    upm = struct.unpack(">H", tables[b"head"][18:20])[0]
    units = round(upm / bigger)
    up, down = round(above * units), round(below * units)
    struct.pack_into(">H", tables[b"head"], 18, units)
    struct.pack_into(">3h", tables[b"hhea"], 4, up, -down, 0)
    struct.pack_into(">3h", tables[b"OS/2"], 68, up, -down, 0)
    struct.pack_into(">2H", tables[b"OS/2"], 74, up, down)
    tables[b"name"] = bytearray(renamed(bytes(tables[b"name"]), old, new))
    struct.pack_into(">I", tables[b"head"], 8, 0)
    head = data[:12]
    off = 12 + 16 * count
    index, body = b"", b""
    for tag in sorted(tables):
        t = bytes(tables[tag])
        index += struct.pack(">4sIII", tag, checksum(t), off + len(body), len(t))
        body += t + b"\0" * (-len(t) % 4)
    out = bytearray(head + index + body)
    at = next(struct.unpack(">I", out[20 + 16 * i:24 + 16 * i])[0] for i in range(count) if out[12 + 16 * i:16 + 16 * i] == b"head")
    struct.pack_into(">I", out, at + 8, (0xB1B0AFBA - checksum(bytes(out))) & 0xFFFFFFFF)
    return bytes(out)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    for file, name, bigger, above, below in FONTS:
        data = (Path(sys.argv[1]) / file).read_bytes()
        stem = file.removesuffix(".ttf")
        old = {"NotoNastaliqUrdu": "Noto Nastaliq Urdu", "NotoNaskhArabic": "Noto Naskh Arabic"}[stem]
        (OUT / f"{stem}-Variable.ttf").write_bytes(data)
        (OUT / f"{name.replace(' ', '')}-Variable.ttf").write_bytes(made(data, old, name, bigger, above, below))
        print(name, "from", old)


main()
