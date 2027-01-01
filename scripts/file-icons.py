#!/usr/bin/env python3
"""Zirah File Icons: the small signs beside file names in the terminal.

    scripts/file-icons.py                 write the font (commit it)
    scripts/file-icons.py --sheet OUT.svg also a sheet of every sign, drawn
                                          from the font's own outlines
    scripts/file-icons.py --check         only check the drawings and the table

The signs are drawn in branding/file-icons/signs.txt, in Zirah's 24-unit box
as SVG paths, with one line everywhere (as Zirah's in-app icons); which
character shows which sign is branding/file-icons/codepoints.txt. They sit at
the characters eza uses for its icons (lsd, lf and ranger's Nerd Font ones
share most of them), so `eza --icons` shows Zirah's signs. Every sign is
Zirah's own drawing: no company's or project's logo, nothing traced.

The font goes to mkosi/mkosi.extra/usr/share/fonts/truetype/zirah/
ZirahFileIcons.ttf; /etc/fonts/conf.d/64-zirah-file-icons.conf gives it to
every monospace font as a fallback, so Zirah Terminal, foot and any other
app find it. One cell wide (0.6 of the letters' size, as the monospace fonts'
cells), drawn into the space after it (see SCALE), its line about as heavy
as the letters' own. Signs eza has no
character for (Documents, Templates…) are at U+100000 on, in the last plane,
which no other font uses.

Needs nothing but Python (as scripts/letters.py): the lines are turned into
TrueType outlines here (pieces that overlap, which TrueType's filling allows),
and the tables are written with struct. The same drawings give the same file.
"""
import math
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIGNS = ROOT / "branding/file-icons/signs.txt"
TABLE = ROOT / "branding/file-icons/codepoints.txt"
OUT = ROOT / "mkosi/mkosi.extra/usr/share/fonts/truetype/zirah/ZirahFileIcons.ttf"

FAMILY = "Zirah File Icons"
VERSION = "1.000"
UPM = 2048
ADVANCE = 1229            # 0.6 em: a monospace cell
# The sign is drawn bigger than its cell (0.83 em, a cell is 0.6): it starts
# in its own cell and reaches about halfway into the next, the space every
# program that shows these signs puts after them (eza, lsd, lf, ranger…).
# One cell wide for the terminal's grid, 40% bigger than a sign that had to
# fit in it (the user's pick, 2 January 2027).
SCALE = 71.0              # font units in one of the drawing's 24 units: the box is 0.83 em
LEFT = 60                 # from the cell's left edge
MIDDLE = 740              # the box's middle, above the baseline: about a capital letter's middle
TOP = MIDDLE + 12 * SCALE
LINE = 2.5                # the line, in drawing units (about 0.087 em, a letter's stem)
ASCENT, DESCENT = 1556, 492
# 1 January 2026 (mkosi.conf's SourceDateEpoch), in seconds since 1904
WHEN = 1767225600 + 2082844800


# ---- the drawings ---------------------------------------------------------------------------

def read_signs(path):
    """signs.txt: "sign NAME [: BASE...]", then lines "line PATH", "fill PATH" or "width N"."""
    signs, order, cur = {}, [], None
    for n, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].rstrip()
        if not line.strip():
            continue
        word, _, rest = line.strip().partition(" ")
        if word == "sign":
            name, _, bases = rest.partition(":")
            name = name.strip()
            if name in signs:
                sys.exit(f"{path}:{n}: sign {name} twice")
            cur = {"parts": [], "width": LINE, "bases": bases.split()}
            signs[name] = cur
            order.append(name)
        elif cur is None:
            sys.exit(f"{path}:{n}: {word} before any sign")
        elif word in ("line", "fill"):
            cur["parts"].append((word, rest.strip(), None))
        elif word == "width":
            cur["width"] = float(rest)
        else:
            sys.exit(f"{path}:{n}: what is {word!r}?")
    # A sign on another's drawing gets its parts, at that sign's line
    def expand(name, seen=()):
        s = signs[name]
        if name in seen:
            sys.exit(f"{path}: {name} is drawn on itself")
        out = []
        for b in s["bases"]:
            if b not in signs:
                sys.exit(f"{path}: {name} is drawn on {b}, which isn't there")
            out += expand(b, seen + (name,))
        return out + [(kind, d, w if w is not None else s["width"]) for kind, d, w in s["parts"]]
    return {name: expand(name) for name in order}, order


def read_table(path, signs):
    """codepoints.txt: "HEX SIGN  # who uses it"; a character once."""
    table = {}
    for n, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        hexcode, name = line.split()[:2]
        code = int(hexcode, 16)
        if not (0xE000 <= code <= 0xF8FF or 0xF0000 <= code <= 0xFFFFD or 0x100000 <= code <= 0x10FFFD):
            sys.exit(f"{path}:{n}: {hexcode} isn't a private-use character")
        if code in table:
            sys.exit(f"{path}:{n}: {hexcode} twice")
        if name not in signs:
            sys.exit(f"{path}:{n}: no sign {name}")
        table[code] = name
    return table


# ---- SVG paths into lines ----------------------------------------------------------------------

TOKEN = re.compile(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def parse(d):
    """A path's subpaths: (points along it, closed?), curves made into short lines."""
    toks = TOKEN.findall(d)
    i, cmd = 0, None
    x = y = sx = sy = 0.0
    last_ctrl = None
    subs, pts = [], []

    def num():
        nonlocal i
        v = float(toks[i]); i += 1
        return v

    def flush(closed):
        nonlocal pts
        if len(pts) > 1 or (len(pts) == 1 and closed is False):
            subs.append((pts, closed))
        pts = []

    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t; i += 1
            if cmd in "Zz":
                if pts:
                    flush(True)
                x, y = sx, sy
                pts = []
                last_ctrl = None
                continue
        elif cmd is None:
            raise ValueError(f"path starts with a number: {d}")
        rel = cmd.islower()
        c = cmd.upper()
        if c == "M":
            if pts:
                flush(False)
            nx, ny = num(), num()
            x, y = (x + nx, y + ny) if rel else (nx, ny)
            sx, sy = x, y
            pts = [(x, y)]
            cmd = "l" if rel else "L"
            last_ctrl = None
        elif c == "L":
            nx, ny = num(), num()
            x, y = (x + nx, y + ny) if rel else (nx, ny)
            pts.append((x, y)); last_ctrl = None
        elif c == "H":
            nx = num(); x = x + nx if rel else nx
            pts.append((x, y)); last_ctrl = None
        elif c == "V":
            ny = num(); y = y + ny if rel else ny
            pts.append((x, y)); last_ctrl = None
        elif c in "CS":
            if c == "C":
                x1, y1 = num(), num()
                if rel: x1, y1 = x + x1, y + y1
            else:
                x1, y1 = (2 * x - last_ctrl[0], 2 * y - last_ctrl[1]) if last_ctrl and last_ctrl[2] == "c" else (x, y)
            x2, y2, nx, ny = num(), num(), num(), num()
            if rel: x2, y2, nx, ny = x + x2, y + y2, x + nx, y + ny
            cubic(pts, (x, y), (x1, y1), (x2, y2), (nx, ny))
            x, y = nx, ny; last_ctrl = (x2, y2, "c")
        elif c in "QT":
            if c == "Q":
                x1, y1 = num(), num()
                if rel: x1, y1 = x + x1, y + y1
            else:
                x1, y1 = (2 * x - last_ctrl[0], 2 * y - last_ctrl[1]) if last_ctrl and last_ctrl[2] == "q" else (x, y)
            nx, ny = num(), num()
            if rel: nx, ny = x + nx, y + ny
            # a quadratic as a cubic
            cubic(pts, (x, y), (x + 2 / 3 * (x1 - x), y + 2 / 3 * (y1 - y)),
                  (nx + 2 / 3 * (x1 - nx), ny + 2 / 3 * (y1 - ny)), (nx, ny))
            x, y = nx, ny; last_ctrl = (x1, y1, "q")
        elif c == "A":
            rx, ry, rot, large, sweep, nx, ny = num(), num(), num(), num(), num(), num(), num()
            if rel: nx, ny = x + nx, y + ny
            arc(pts, (x, y), rx, ry, rot, int(large), int(sweep), (nx, ny))
            x, y = nx, ny; last_ctrl = None
        else:
            raise ValueError(f"unknown command {cmd} in {d}")
    if pts:
        flush(False)
    return subs


def cubic(pts, p0, p1, p2, p3, depth=0):
    # flat enough: the control points close to the chord
    dx, dy = p3[0] - p0[0], p3[1] - p0[1]
    d1 = abs((p1[0] - p3[0]) * dy - (p1[1] - p3[1]) * dx)
    d2 = abs((p2[0] - p3[0]) * dy - (p2[1] - p3[1]) * dx)
    if depth > 10 or (d1 + d2) ** 2 <= 0.0004 * (dx * dx + dy * dy):
        pts.append(p3)
        return
    m = lambda a, b: ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    p01, p12, p23 = m(p0, p1), m(p1, p2), m(p2, p3)
    p012, p123 = m(p01, p12), m(p12, p23)
    mid = m(p012, p123)
    cubic(pts, p0, p01, p012, mid, depth + 1)
    cubic(pts, mid, p123, p23, p3, depth + 1)


def arc(pts, p0, rx, ry, rot, large, sweep, p1):
    # SVG's endpoint arc, through its centre (SVG 1.1, appendix F.6)
    if rx == 0 or ry == 0:
        pts.append(p1)
        return
    phi = math.radians(rot)
    cp, sp = math.cos(phi), math.sin(phi)
    dx2, dy2 = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1p, y1p = cp * dx2 + sp * dy2, -sp * dx2 + cp * dy2
    rx, ry = abs(rx), abs(ry)
    lam = x1p ** 2 / rx ** 2 + y1p ** 2 / ry ** 2
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    co = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        co = -co
    cxp, cyp = co * rx * y1p / ry, -co * ry * x1p / rx
    cx = cp * cxp - sp * cyp + (p0[0] + p1[0]) / 2
    cy = sp * cxp + cp * cyp + (p0[1] + p1[1]) / 2
    ang = lambda ux, uy, vx, vy: math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
    t1 = ang(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    dt = ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    steps = max(2, int(math.ceil(abs(dt) / (math.pi / 24))))
    for k in range(1, steps + 1):
        t = t1 + dt * k / steps
        ex, ey = rx * math.cos(t), ry * math.sin(t)
        pts.append((cp * ex - sp * ey + cx, sp * ex + cp * ey + cy))
    pts[-1] = p1


# ---- lines into outlines -------------------------------------------------------------------------

def to_font(p):
    return (LEFT + p[0] * SCALE, TOP - p[1] * SCALE)


def area(c):
    return sum(c[i][0] * c[(i + 1) % len(c)][1] - c[(i + 1) % len(c)][0] * c[i][1] for i in range(len(c))) / 2


def clockwise(c):
    # TrueType fills clockwise contours (y up): negative area
    return c if area(c) < 0 else c[::-1]


def circle(c, r):
    # eight off-curve points: the implied points between them lie on the circle
    big = r / math.cos(math.pi / 8)
    out = []
    for k in range(8):
        a = math.pi / 8 - k * math.pi / 4
        out.append(((c[0] + big * math.cos(a), c[1] + big * math.sin(a)), False))
    return out


def stroke(pts, closed, width):
    """A line of this width along the points, round at its ends and corners,
    as overlapping pieces: a band for each stretch, a disc or a wedge for each
    corner and end."""
    r = width * SCALE / 2
    p = [to_font(q) for q in pts]
    q = [p[0]]
    for a in p[1:]:
        if math.dist(a, q[-1]) > 0.5:
            q.append(a)
    if closed and len(q) > 1 and math.dist(q[0], q[-1]) <= 0.5:
        q.pop()
    contours = []
    if len(q) == 1:
        return [circle(q[0], r)]
    n = len(q)
    segs = list(range(n if closed else n - 1))
    dirs = []
    for i in segs:
        a, b = q[i], q[(i + 1) % n]
        L = math.dist(a, b)
        ux, uy = (b[0] - a[0]) / L, (b[1] - a[1]) / L
        dirs.append((ux, uy))
        nx, ny = -uy * r, ux * r
        band = [(a[0] + nx, a[1] + ny), (b[0] + nx, b[1] + ny), (b[0] - nx, b[1] - ny), (a[0] - nx, a[1] - ny)]
        contours.append([(pt, True) for pt in clockwise(band)])
    # corners
    for j in range(n):
        if not closed and (j == 0 or j == n - 1):
            contours.append(circle(q[j], r))      # a round end
            continue
        d_in, d_out = dirs[(j - 1) % len(dirs)], dirs[j % len(dirs)]
        turn = math.atan2(d_in[0] * d_out[1] - d_in[1] * d_out[0], d_in[0] * d_out[0] + d_in[1] * d_out[1])
        if abs(turn) > math.radians(25):
            contours.append(circle(q[j], r))
        elif abs(turn) > math.radians(0.5):
            # a gentle bend: fill the wedge on its outer side
            s = -1 if turn > 0 else 1
            c = q[j]
            w = [c, (c[0] - s * d_in[1] * r, c[1] + s * d_in[0] * r), (c[0] - s * d_out[1] * r, c[1] + s * d_out[0] * r)]
            if abs(area(w)) > 1:
                contours.append([(pt, True) for pt in clockwise(w)])
    return contours


def outlines(parts):
    contours = []
    for kind, d, width in parts:
        for pts, closed in parse(d):
            if kind == "line":
                contours += stroke(pts, closed, width)
            else:
                c = [to_font(pt) for pt in pts]
                if len(c) >= 3 and abs(area(c)) > 1:
                    contours.append([(pt, True) for pt in clockwise(c)])
    # whole font units
    out = []
    for c in contours:
        r = [((round(x), round(y)), on) for (x, y), on in c]
        k = [r[0]] + [v for a, v in zip(r, r[1:]) if v != a]
        if len(k) > 1 and k[0] == k[-1]:
            k.pop()
        if len(k) >= 3:
            out.append(k)
    return out


# ---- the TrueType file ---------------------------------------------------------------------------

def glyph_data(contours):
    if not contours:
        return b"", (0, 0, 0, 0), 0, 0
    xs = [p[0][0] for c in contours for p in c]
    ys = [p[0][1] for c in contours for p in c]
    box = (min(xs), min(ys), max(xs), max(ys))
    ends, flags, dxs, dys = [], bytearray(), bytearray(), bytearray()
    last = (0, 0)
    count = 0
    for c in contours:
        for (x, y), on in c:
            f = 1 if on else 0
            dx, dy = x - last[0], y - last[1]
            if dx == 0:
                f |= 0x10
            else:
                dxs += struct.pack(">h", dx)
            if dy == 0:
                f |= 0x20
            else:
                dys += struct.pack(">h", dy)
            flags.append(f)
            last = (x, y)
            count += 1
        ends.append(count - 1)
    flags[0] |= 0x40          # OVERLAP_SIMPLE: the pieces overlap on purpose
    data = struct.pack(">h4h", len(contours), *box) + struct.pack(f">{len(ends)}H", *ends) + b"\0\0" + bytes(flags) + bytes(dxs) + bytes(dys)
    return data, box, count, len(contours)


def checksum(data):
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(f">{len(data) // 4}I", data)) & 0xFFFFFFFF


def name_table(records):
    strings, recs = b"", []
    for nid, text in records:
        raw = text.encode("utf-16-be")
        recs.append(struct.pack(">6H", 3, 1, 0x409, nid, len(raw), len(strings)))
        strings += raw
    return struct.pack(">3H", 0, len(recs), 6 + 12 * len(recs)) + b"".join(recs) + strings


def cmap_table(table):
    codes = sorted(table)
    # format 12: every character, in runs of consecutive ones with consecutive glyphs
    groups = []
    for c in codes:
        g = table[c]
        if groups and groups[-1][1] == c - 1 and groups[-1][2] + (c - groups[-1][0]) == g:
            groups[-1][1] = c
        else:
            groups.append([c, c, g])
    f12 = struct.pack(">HHIII", 12, 0, 16 + 12 * len(groups), 0, len(groups)) + b"".join(struct.pack(">3I", *g) for g in groups)
    # format 4: the ones in the first plane, each a segment of its own (with the end mark)
    bmp = [c for c in codes if c <= 0xFFFF]
    segs = [(c, c, (table[c] - c) & 0xFFFF) for c in bmp] + [(0xFFFF, 0xFFFF, 1)]
    n = len(segs)
    search = 2 ** int(math.log2(n)) * 2
    f4 = struct.pack(">7H", 4, 0, 0, 2 * n, search, int(math.log2(search // 2)), 2 * n - search)
    f4 += struct.pack(f">{n}H", *[s[1] for s in segs]) + b"\0\0" + struct.pack(f">{n}H", *[s[0] for s in segs])
    f4 += struct.pack(f">{n}H", *[s[2] for s in segs]) + struct.pack(f">{n}H", *([0] * n))
    f4 = f4[:2] + struct.pack(">H", len(f4)) + f4[4:]
    head = struct.pack(">HH", 0, 4)
    off4 = 4 + 4 * 8
    off12 = off4 + len(f4)
    head += struct.pack(">HHI", 0, 3, off4) + struct.pack(">HHI", 0, 4, off12)
    head += struct.pack(">HHI", 3, 1, off4) + struct.pack(">HHI", 3, 10, off12)
    return head + f4 + f12


def build(signs, order, table):
    names = [".notdef"] + order
    glyphs = [glyph_data([])]   # .notdef draws nothing: a missing sign shows as a gap, never a box
    for name in order:
        glyphs.append(glyph_data(outlines(signs[name])))
    index = {n: i for i, n in enumerate(names)}
    cmap = {c: index[s] for c, s in table.items()}

    glyf, loca = b"", [0]
    for data, _, _, _ in glyphs:
        glyf += data + b"\0" * (-len(data) % 4)
        loca.append(len(glyf))
    boxes = [g[1] for g in glyphs if g[0]]
    xmin = min(b[0] for b in boxes); ymin = min(b[1] for b in boxes)
    xmax = max(b[2] for b in boxes); ymax = max(b[3] for b in boxes)
    maxpts = max(g[2] for g in glyphs); maxcon = max(g[3] for g in glyphs)
    n = len(glyphs)

    head = struct.pack(">HHIIIHHqqhhhhHHhhh", 1, 0, 0x00010000, 0, 0x5F0F3CF5, 0x000B, UPM, WHEN, WHEN,
                       xmin, ymin, xmax, ymax, 0, 8, 2, 1, 0)
    hhea = struct.pack(">HHhhhHhhhhhhhhhhhH", 1, 0, ASCENT, -DESCENT, 0, ADVANCE,
                       min(b[0] for b in boxes), min(ADVANCE - b[2] for b in boxes), xmax, 1, 0, 0, 0, 0, 0, 0, 0, n)
    hmtx = b"".join(struct.pack(">Hh", ADVANCE, g[1][0] if g[0] else 0) for g in glyphs)
    maxp = struct.pack(">IHHHHHHHHHHHHHH", 0x00010000, n, maxpts, maxcon, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0)
    codes = sorted(cmap)
    os2 = struct.pack(">HhHHHhhhhhhhhhhhh", 4, ADVANCE, 400, 5, 0, 614, 1331, 0, 143, 614, 1331, 0, 716, 102, 512, 0, 0)
    os2 += bytes([2, 0, 6, 9, 0, 0, 0, 0, 0, 0])         # panose: monospaced
    os2 += struct.pack(">IIII", 0, 1 << (60 - 32), 1 << (90 - 64), 0)   # private use, and its planes
    os2 += b"ZIRA" + struct.pack(">HHH", 0x00C0, min(0xFFFF, codes[0]), min(0xFFFF, codes[-1]))
    os2 += struct.pack(">hhhHH", ASCENT, -DESCENT, 0, ASCENT, DESCENT)
    os2 += struct.pack(">II", 1, 0)                        # code pages: Latin 1 (nothing of it drawn)
    os2 += struct.pack(">hhHHH", 0, round(TOP), 0, 32, 0)
    post = struct.pack(">IIhhIIIII", 0x00030000, 0, -150, 100, 1, 0, 0, 0, 0)
    name = name_table([
        (0, "Drawn for Zirah. CC BY-SA 4.0."),
        (1, FAMILY), (2, "Regular"), (3, f"{FAMILY} {VERSION}"), (4, FAMILY),
        (5, f"Version {VERSION}"), (6, FAMILY.replace(" ", "")),
        (10, "Signs for file names in the terminal, at the characters eza and others use for icons."),
        (13, "Creative Commons Attribution-ShareAlike 4.0 International"),
        (14, "https://creativecommons.org/licenses/by-sa/4.0/"),
    ])
    gasp = struct.pack(">HHHH", 1, 1, 0xFFFF, 0x000A)    # smooth, no grid fitting, at every size
    tables = {b"OS/2": os2, b"cmap": cmap_table(cmap), b"gasp": gasp, b"glyf": glyf, b"head": head, b"hhea": hhea,
              b"hmtx": hmtx, b"loca": struct.pack(f">{len(loca)}I", *loca), b"maxp": maxp, b"name": name, b"post": post}
    count = len(tables)
    search = 2 ** int(math.log2(count))
    out = struct.pack(">IHHHH", 0x00010000, count, search * 16, int(math.log2(search)), count * 16 - search * 16)
    off = 12 + 16 * count
    index_bytes, body = b"", b""
    for tag in sorted(tables):
        t = tables[tag]
        index_bytes += struct.pack(">4sIII", tag, checksum(t), off + len(body), len(t))
        body += t + b"\0" * (-len(t) % 4)
    font = bytearray(out + index_bytes + body)
    at = 12 + 16 * sorted(tables).index(b"head")
    head_off = struct.unpack(">I", font[at + 8:at + 12])[0]
    struct.pack_into(">I", font, head_off + 8, (0xB1B0AFBA - checksum(bytes(font))) & 0xFFFFFFFF)
    return bytes(font), glyphs, names


# ---- a sheet to look at -----------------------------------------------------------------------------

def svg_path(data):
    """A glyph's outline as SVG (font units, y up), read back from the glyf bytes."""
    if not data:
        return ""
    nc = struct.unpack(">h", data[:2])[0]
    ends = struct.unpack(f">{nc}H", data[10:10 + 2 * nc])
    npts = ends[-1] + 1
    at = 10 + 2 * nc + 2
    flags = list(data[at:at + npts]); at += npts
    xs, ys, v = [], [], 0
    for f in flags:
        if f & 0x10:
            pass
        else:
            v += struct.unpack(">h", data[at:at + 2])[0]; at += 2
        xs.append(v)
    v = 0
    for f in flags:
        if not f & 0x20:
            v += struct.unpack(">h", data[at:at + 2])[0]; at += 2
        ys.append(v)
    d, start = [], 0
    for e in ends:
        pts = [((xs[i], ys[i]), bool(flags[i] & 1)) for i in range(start, e + 1)]
        start = e + 1
        # start on a point on the curve (or between two off-curve ones)
        k = next((i for i, p in enumerate(pts) if p[1]), None)
        if k is None:
            a, b = pts[0][0], pts[1][0]
            first = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
            seq = pts[1:] + pts[:1]
        else:
            first = pts[k][0]
            seq = pts[k + 1:] + pts[:k]
        d.append(f"M{first[0]} {first[1]}")
        ctrl = None
        for (x, y), on in seq + [(first, True)]:
            if on:
                d.append(f"Q{ctrl[0]} {ctrl[1]} {x} {y}" if ctrl else f"L{x} {y}")
                ctrl = None
            else:
                if ctrl:
                    mx, my = (ctrl[0] + x) / 2, (ctrl[1] + y) / 2
                    d.append(f"Q{ctrl[0]} {ctrl[1]} {mx} {my}")
                ctrl = (x, y)
        d.append("Z")
    return " ".join(d)


def sheet(path, glyphs, names, table):
    by_sign = {}
    for c, s in sorted(table.items()):
        by_sign.setdefault(s, []).append(c)
    cols, cw, ch = 10, 120, 150
    rows = (len(names) - 1 + cols - 1) // cols
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{cols * cw}" height="{rows * ch + 20}" font-family="sans-serif">',
           '<rect width="100%" height="100%" fill="#FBF8F1"/>']
    for i, name in enumerate(names[1:]):
        x, y = (i % cols) * cw, (i // cols) * ch + 10
        k = 84 / UPM
        out.append(f'<rect x="{x + 10}" y="{y}" width="{ADVANCE * k:.1f}" height="{UPM * 0.85 * k:.1f}" fill="#EFE8D8"/>')
        out.append(f'<path transform="translate({x + 10} {y + 1556 * k:.1f}) scale({k} {-k})" d="{svg_path(glyphs[i + 1][0])}" fill="#2C2A26"/>')
        codes = by_sign.get(name, [])
        out.append(f'<text x="{x + 10}" y="{y + 100}" font-size="11" fill="#2C2A26">{name}</text>')
        out.append(f'<text x="{x + 10}" y="{y + 114}" font-size="9" fill="#6B665C">{len(codes)} char{"s" if len(codes) != 1 else ""}</text>')
    out.append("</svg>")
    Path(path).write_text("\n".join(out), encoding="utf-8")


def main():
    args = sys.argv[1:]
    signs, order = read_signs(SIGNS)
    table = read_table(TABLE, signs)
    unused = [s for s in order if s not in set(table.values()) and not s.startswith("_")]
    font, glyphs, names = build(signs, order, table)
    if "--check" in args:
        print(f"{len(order)} signs at {len(table)} characters; {len(font)} bytes")
        if unused:
            print("signs no character shows:", " ".join(unused))
        return
    OUT.write_bytes(font)
    print(f"{OUT.relative_to(ROOT)}: {len(order)} signs at {len(table)} characters, {len(font)} bytes")
    if unused:
        print("signs no character shows:", " ".join(unused))
    if "--sheet" in args:
        sheet(args[args.index("--sheet") + 1], glyphs, names, table)


main()
