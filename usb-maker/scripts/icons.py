#!/usr/bin/env python3
"""USB Maker's icon, which Zirah for Mac uses too (mac/scripts/build.sh): a
pale tile with Zirah's crest on it (F, 0.9.7: the round steel shield with the
helmet in front; branding/mark.py) and a blue USB badge. Below 64 px the
crest's helmet is too fine, so the small sizes carry the shield made for
small sizes instead. Run on the Mac, from anywhere:

    usb-maker/scripts/icons.py

It draws with rsvg-convert in the build VM (ferrix-build) and joins the
pictures into icon.icns with macOS's iconutil and into icon.ico itself.
Writes usb-maker/src-tauri/icons/: icon-source.svg (+ icon-small.svg) and
icon-source.png, icon.png, 32x32, 64x64, 128x128, 128x128@2x, icon.icns,
icon.ico. Commit what it writes.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ICONS = os.path.join(ROOT, "usb-maker", "src-tauri", "icons")
sys.path.insert(0, os.path.join(ROOT, "branding"))
import mark  # noqa: E402

TILE = ('<linearGradient id="tile" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#F3F7FD"/><stop offset="1" stop-color="#C8D6EC"/></linearGradient>'
        '<linearGradient id="badge" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3B82F6"/><stop offset="1" stop-color="#1D4ED8"/></linearGradient>')
TILE_BODY = ('<rect x="80" y="80" width="864" height="864" rx="196" fill="url(#tile)"/>'
             '<rect x="80.5" y="80.5" width="863" height="863" rx="195.5" fill="none" stroke="#0F172A" stroke-opacity="0.10"/>')
USB = ('<circle cx="742" cy="742" r="170" fill="#FFFFFF"/>'
       '<circle cx="742" cy="742" r="150" fill="url(#badge)"/>'
       '<svg x="622" y="622" width="240" height="240" viewBox="0 0 24 24"><path d="M7 11h10v9a2 2 0 0 1-2 2H9a2 2 0 0 1-2-2z M9 11V4h6v7 M11 6.5v1.5 M13 6.5v1.5" fill="none" stroke="#FFFFFF" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"/></svg>')
SHADOW = '<circle cx="50" cy="51.6" r="48" fill="#0F172A" fill-opacity=".22"/>'


def icon(small):
    if small:
        body = f'<svg x="120" y="110" width="700" height="700" viewBox="0 0 100 100">{SHADOW}{mark.e_small()}</svg>'
        defs = mark.defs()
    else:
        body = f'<svg x="120" y="100" width="680" height="680" viewBox="0 0 100 100">{SHADOW}{mark.e_under()}{mark.crest_over()}</svg>'
        defs = mark.defs() + mark.helmet_defs()
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">'
            f'<defs>{TILE}{defs}</defs>{TILE_BODY}{body}{USB}</svg>\n')


def write_ico(path, pngs):
    """An .ico of PNG pictures (Windows Vista and later), smallest first."""
    head = struct.pack("<HHH", 0, 1, len(pngs))
    entries, data, off = b"", b"", 6 + 16 * len(pngs)
    for size, blob in pngs:
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(blob), off + len(data))
        data += blob
    with open(path, "wb") as fh:
        fh.write(head + entries + data)


def main():
    for name, small in (("icon-source.svg", False), ("icon-small.svg", True)):
        with open(os.path.join(ICONS, name), "w") as fh:
            fh.write(icon(small))
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, "out")) as tmp:
        sizes = sorted({16, 24, 32, 48, 64, 128, 256, 512, 1024})
        cmds = []
        for s in sizes:
            src = "icon-small.svg" if s < 64 else "icon-source.svg"
            cmds.append(f"rsvg-convert -w {s} -h {s} -o '{tmp}/{s}.png' '{ICONS}/{src}'")
        subprocess.run(["limactl", "shell", "ferrix-build", "--", "bash", "-euc", " && ".join(cmds)], check=True)
        png = {s: open(f"{tmp}/{s}.png", "rb").read() for s in sizes}
        for s, name in ((1024, "icon-source.png"), (512, "icon.png"), (32, "32x32.png"), (64, "64x64.png"),
                        (128, "128x128.png"), (256, "128x128@2x.png")):
            with open(os.path.join(ICONS, name), "wb") as fh:
                fh.write(png[s])
        write_ico(os.path.join(ICONS, "icon.ico"), [(s, png[s]) for s in (16, 24, 32, 48, 64, 256)])
        iconset = os.path.join(tmp, "icon.iconset")
        os.mkdir(iconset)
        for s in (16, 32, 128, 256, 512):
            shutil.copy(f"{tmp}/{s}.png", f"{iconset}/icon_{s}x{s}.png")
            shutil.copy(f"{tmp}/{2 * s}.png", f"{iconset}/icon_{s}x{s}@2x.png")
        subprocess.run(["iconutil", "-c", "icns", "-o", os.path.join(ICONS, "icon.icns"), iconset], check=True)
    print("written:", ", ".join(sorted(os.listdir(ICONS))))


if __name__ == "__main__":
    main()
