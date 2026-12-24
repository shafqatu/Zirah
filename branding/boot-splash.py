#!/usr/bin/env python3
"""The door in the dark: the picture the boot file shows the moment the
computer hands over, and the pieces the start-up screen (Plymouth) starts
from, so nothing moves when it takes over (docs/design.md, "Start-up
pictures"). Run by scripts/branding.sh after splash.png is drawn.

    boot-splash.py THEME_DIR BMP

Reads THEME_DIR/splash.png (the crest and "ZIRAH", 300 x 356; still called
the door below, from the days of the vault door) and writes:
  BMP                       shield + steel-blue glow, 32-bit with alpha, for the UKI's
                            .splash section (ukify Splash=, scripts/build.sh)
  THEME_DIR/boot-glow.png   the glow alone, the same size as the BMP
  THEME_DIR/splash-door.png splash.png without the name
  THEME_DIR/boot-light.png  the light that spreads out from the door

systemd-stub fills the screen black and draws the BMP in its middle at its
own size; a BMP taller or wider than the screen isn't drawn at all, so it is
kept within 800 x 600. Plymouth puts splash.png's top left at
(width / 2 - 150, height / 2 - 258), so the door's centre, splash.png's
(150, 128), is 130 pixels above the screen's middle: the BMP is laid out
around its own middle the same way. (Since 0.9.8 the crest is 240 px, 184
until then, in a 300 x 300 splash.png; its centre stayed where it was.)
"""
import struct
import sys
import zlib

GLOW_R = 220              # the glow's radius around the door's centre (170 with the 184-px crest)
W, H = 2 * GLOW_R, 600    # the BMP: within 800 x 600, even sizes
DOOR_Y = 128              # the door's centre in splash.png
NAME_TOP = 262            # splash.png's rows from here down hold the name
# The glow's colour: cool steel light around the shield (21 Dec 2026; gold
# while the logo was the steel-and-gold vault door)
GLOW = (150, 190, 240)
LIGHT_SIZE = 512


def read_png(path):
    data = open(path, 'rb').read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', path
    pos, idat, w = 8, b'', 0
    while pos < len(data):
        n, kind = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, interlace = struct.unpack('>IIBBBBB', body)
            assert depth == 8 and ctype in (2, 6) and interlace == 0, (path, depth, ctype, interlace)
            bpp = 4 if ctype == 6 else 3
        elif kind == b'IDAT':
            idat += body
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    px = []
    for line in rows:
        for x in range(w):
            p = line[x * bpp:x * bpp + bpp]
            px.append((p[0], p[1], p[2], p[3] if bpp == 4 else 255))
    return w, h, px


def write_png(path, w, h, px):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for r, g, b, a in px[y * w:(y + 1) * w]:
            raw += bytes((r, g, b, a))
    chunk = lambda kind, body: struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(bytes(raw), 9)))
        f.write(chunk(b'IEND', b''))


def write_bmp(path, w, h, px):
    # BITMAPV4HEADER (108 bytes), 32 bits, BI_BITFIELDS with an alpha mask;
    # rows bottom-up, as systemd-stub reads them
    pixels = bytearray()
    for y in range(h - 1, -1, -1):
        for r, g, b, a in px[y * w:(y + 1) * w]:
            pixels += bytes((b, g, r, a))
    dib = struct.pack('<IiiHHIIiiII', 108, w, h, 1, 32, 3, len(pixels), 2835, 2835, 0, 0)
    dib += struct.pack('<IIII', 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    dib += b'sRGB' + bytes(36) + bytes(12)   # colour space, endpoints, gamma
    assert len(dib) == 108
    offset = 14 + len(dib)
    head = b'BM' + struct.pack('<IHHI', offset + len(pixels), 0, 0, offset)
    with open(path, 'wb') as f:
        f.write(head + dib + pixels)


def over(top, under):
    # straight alpha, top over under
    ta, ua = top[3] / 255, under[3] / 255
    a = ta + ua * (1 - ta)
    if a <= 0:
        return (0, 0, 0, 0)
    return tuple(round((top[i] * ta + under[i] * ua * (1 - ta)) / a) for i in range(3)) + (round(a * 255),)


def main():
    theme, bmp = sys.argv[1], sys.argv[2]
    sw, sh, splash = read_png(theme + '/splash.png')
    assert (sw, sh) == (300, 356), (sw, sh)

    # The door alone: splash.png without the name
    door = [p if i // sw < NAME_TOP else (0, 0, 0, 0) for i, p in enumerate(splash)]
    write_png(theme + '/splash-door.png', sw, sh, door)

    # The glow: soft steel light around the door's centre, gone at its edge
    cx, cy = W / 2, H / 2 - 130
    glow = []
    for y in range(H):
        for x in range(W):
            d = ((x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2) ** 0.5 / GLOW_R
            a = 0.0 if d >= 1 else 0.5 * (1 - d) ** 1.4
            glow.append(GLOW + (round(a * 255),))
    write_png(theme + '/boot-glow.png', W, H, glow)

    # The boot file's picture: the door over the glow, splash.png's top left
    # at (W / 2 - 150, H / 2 - 258), as zirah.script places it: the door's
    # centre DOOR_Y below, 130 above the middle
    ox, oy = W // 2 - sw // 2, H // 2 - 130 - DOOR_Y
    pic = list(glow)
    for y in range(NAME_TOP):
        for x in range(sw):
            p = door[y * sw + x]
            if p[3]:
                pic[(oy + y) * W + ox + x] = over(p, pic[(oy + y) * W + ox + x])
    write_bmp(bmp, W, H, pic)

    # The light that spreads out from the door: the start-up screen's pale
    # steel near the door (background.png's middle), soft to its edge
    bw, bh, bg = read_png(theme + '/background.png')
    mid = bg[(bh // 2) * bw + bw // 2][:3]
    light = []
    for y in range(LIGHT_SIZE):
        for x in range(LIGHT_SIZE):
            d = ((x + 0.5 - LIGHT_SIZE / 2) ** 2 + (y + 0.5 - LIGHT_SIZE / 2) ** 2) ** 0.5 / (LIGHT_SIZE / 2)
            a = 0.0 if d >= 1 else (1 - d * d) ** 2
            light.append(mid + (round(a * 255),))
    write_png(theme + '/boot-light.png', LIGHT_SIZE, LIGHT_SIZE, light)


if __name__ == '__main__':
    main()
