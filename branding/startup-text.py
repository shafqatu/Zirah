#!/usr/bin/env python3
# The start-up screen's words, as pictures (the initrd has no text
# renderer; Plymouth's label plugin pulls in Pango). scripts/branding.sh runs
# this in the build VM (rsvg-convert, the Sora font) and the theme script
# (zirah.script) puts the pieces together:
#   "Starting Zirah 1.5 · try 2 of 3"            (a new version on trial)
#   "Zirah 1.5 didn't start, so this computer is starting 1.4 again."
#   "Switching to Zirah 1.5"                      (restarting into an update)
#   "Enter your PIN to start Zirah", the recovery key and the start-up
#   password (unlocking the encrypted disk; board "Start-up screens", step 5),
#   and "Too many tries. Use your recovery key" (the chip's lockout)
#   "Getting the firmware update ready" (restarting for a firmware update)
#   "Shutting down…", "Restarting…"
#   "This USB stick is too small for Zirah" (no room for its data partition)
#   "This computer has less than 4 GB of memory" (Zirah started from a DVD
#   or Ventoy keeps everything in memory: zirah-medium)
#   what is starting, under the progress bar ("Checking the disk…"), and its
#   percentage (digits and "%")
# Versions are drawn from single characters (digits and the dot). Every piece
# of one style has the same height and baseline; only the sides are trimmed,
# and the script adds the spaces between pieces.
# Usage: startup-text.py OUTDIR
import os, struct, subprocess, sys, tempfile, zlib

OUT = sys.argv[1]
# Night steel (29 Dec 2026): light words with a faint shadow under them, on
# mid steel grey (dark steel words on Morning steel's white until then)
STYLES = {   # name: (size px, weight, colour, canvas height, baseline)
    "big": (22, 600, "#FFFFFF", 34, 25),
    "gold": (22, 600, "#DCEBFC", 34, 25),
    "small": (14, 400, "#F3F5F8", 22, 16),
    "warn": (14, 600, "#FFE2BD", 22, 16),
}
LIFT = ('<defs><filter id="lift" x="-5%" y="-30%" width="110%" height="170%"><feDropShadow dx="0" dy="1" '
        'stdDeviation="1.1" flood-color="#0B0F16" flood-opacity="0.5"/></filter></defs>')
PIECES = {
    "big": {"starting": "Starting Zirah", "switching": "Switching to Zirah", "zirah": "Zirah",
            "didnt": "didn’t start, so this computer is starting", "again": "again.",
            # Unlocking the disk (systemd-cryptsetup's question, picked by its words)
            "pin": "Enter your PIN to start Zirah", "couldnt": "This computer couldn’t unlock by itself.",
            "password": "Enter your start-up password", "unlockdisk": "Enter the key that unlocks the disk",
            # The chip's lockout after too many wrong PINs (it refuses even the right one for a while)
            "toomany": "Too many tries. Use your recovery key",
            # Restarting for a firmware update (zirah-firmware-helper)
            "firmware": "Getting the firmware update ready",
            "shutdown": "Shutting down…", "restart": "Restarting…",
            # A stick with no room for the data partition (zirah-data-partition)
            "small": "This USB stick is too small for Zirah"},
    "gold": {"dot": "·", "try": "try", "of": "of", "recovery": "Enter your recovery key"},
    "small": {"ifnot": "If it doesn’t start, this computer goes back to", "byitself": "by itself.",
              "nothing": "Nothing of yours is changed. Zirah tells you more once it’s running.",
              "files": "Your files stay as they are.", "tries": "Each try that doesn’t reach the login screen counts.",
              "pinhelp": "6 or more digits, then Enter. After a few wrong tries, Zirah asks for your recovery key.",
              "recoveryhelp": "8 groups of 8 small letters. Type a dash (-) between the groups, then Enter.",
              "nochip": "This computer has no security chip, so Zirah asks for this at every start.",
              "recoverytoo": "Your recovery key works here too, typed with its dashes. Then Enter.",
              "lockout": "After too many wrong PINs the security chip waits a while before it takes one again.",
              "lockoutpin": "Type any digits and press Enter until Zirah asks for your recovery key.",
              "enter": "Then press Enter.",
              "dontoff": "Don’t turn off your computer. It may restart a few times.",
              "needs": "Zirah needs a USB stick of 8 GB or more.",
              "turnoff": "Hold the power button until this computer turns off.",
              "bigger": "Then write Zirah to a bigger stick with Zirah USB Maker.",
              "memory": "Zirah from a DVD keeps everything in memory, so it may not start. From a USB stick it needs less."},
    "warn": {"wrong": "That wasn’t right. Try again.", "memory": "This computer has less than 4 GB of memory"},
}
# What the computer is doing, under the progress bar (the theme picks them by
# the names of the services systemd starts; the login screen's wait screen,
# src/greeter/waitscreen.cpp, carries on from "Opening the login screen…")
PIECES["small"].update({
    "s-start": "Starting Zirah…", "s-disk": "Checking the disk…", "s-ready": "Getting the system ready…",
    "s-guard": "Starting the firewall and app guard…", "s-net": "Starting Wi-Fi and Bluetooth…",
    "s-login": "Opening the login screen…"})
CHARS = {"big": "0123456789.", "gold": "0123456789", "small": "0123456789.%"}


def png_read(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat = 8, b""
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and ctype == 6 and interlace == 0, "RGBA 8-bit expected"
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw, rows, stride, prev = zlib.decompress(idat), [], w * 4, bytearray(w * 4)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - 4] if x >= 4 else 0
            b = prev[x]
            c = prev[x - 4] if x >= 4 else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    return w, h, rows


def png_write(path, w, h, rows):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + bytes(r) for r in rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def render(style, text, name):
    size, weight, colour, height, base = STYLES[style]
    esc = text.replace("&", "&amp;").replace("<", "&lt;")
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="1200" height="{height}">{LIFT}'
           f'<text x="8" y="{base}" font-family="Sora" font-size="{size}" font-weight="{weight}" fill="{colour}" filter="url(#lift)">{esc}</text></svg>')
    with tempfile.TemporaryDirectory() as tmp:
        src, png = os.path.join(tmp, "t.svg"), os.path.join(tmp, "t.png")
        open(src, "w").write(svg)
        subprocess.run(["rsvg-convert", "-o", png, src], check=True)
        w, h, rows = png_read(png)
    cols = [x for x in range(w) if any(r[x * 4 + 3] for r in rows)]
    left, right = (cols[0], cols[-1] + 1) if cols else (0, 1)
    png_write(os.path.join(OUT, f"text-{name}.png"), right - left, h, [r[left * 4:right * 4] for r in rows])


for style, pieces in PIECES.items():
    for key, text in pieces.items():
        render(style, text, f"{style}-{key}")
for style, chars in CHARS.items():
    for ch in chars:
        render(style, ch, f"{style}-{ {'.': 'period', '%': 'pct'}.get(ch, ch) }")

# The tries, as dots: one that didn't start, the one starting now, one to come
DOTS = {"failed": '<circle cx="7" cy="7" r="5" fill="none" stroke="#FFD29A" stroke-width="2"/><path d="M4.8 4.8l4.4 4.4M9.2 4.8l-4.4 4.4" stroke="#FFD29A" stroke-width="1.6"/>',
        "now": '<circle cx="7" cy="7" r="6" fill="#DCEBFC"/>',
        "next": '<circle cx="7" cy="7" r="5" fill="none" stroke="#C9D0D8" stroke-width="2"/>'}
for name, body in DOTS.items():
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "d.svg")
        open(src, "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="14" height="14">{body}</svg>')
        subprocess.run(["rsvg-convert", "-o", os.path.join(OUT, f"try-{name}.png"), src], check=True)
