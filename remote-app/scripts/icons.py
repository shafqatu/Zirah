#!/usr/bin/env python3
"""Zirah Remote's icon: USB Maker's pale tile with Zirah's crest on it (the
round steel shield with the helmet in front; branding/mark.py), and a teal
badge with a screen whose picture comes from far away (two arcs). Below
64 px the crest's helmet is too fine, so the small sizes carry the shield
made for small sizes instead. Run on the Mac, from anywhere:

    remote-app/scripts/icons.py

It draws with rsvg-convert if this computer has it, else with Google
Chrome (headless), and makes the small sizes with sips; then joins the
pictures into icon.icns with macOS's iconutil and into icon.ico itself.
Writes remote-app/src-tauri/icons/: icon-source.svg (+ icon-small.svg),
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
ICONS = os.path.join(ROOT, "remote-app", "src-tauri", "icons")
sys.path.insert(0, os.path.join(ROOT, "branding"))
import mark  # noqa: E402

CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

TILE = ('<linearGradient id="tile" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#F3F7FD"/><stop offset="1" stop-color="#C8D6EC"/></linearGradient>'
        '<linearGradient id="badge" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#22B8CF"/><stop offset="1" stop-color="#0B6E8F"/></linearGradient>')
TILE_BODY = ('<rect x="80" y="80" width="864" height="864" rx="196" fill="url(#tile)"/>'
             '<rect x="80.5" y="80.5" width="863" height="863" rx="195.5" fill="none" stroke="#0F172A" stroke-opacity="0.10"/>')
# A screen on its stand, and two arcs above its corner: the picture comes from afar
SCREEN = ('<circle cx="742" cy="742" r="170" fill="#FFFFFF"/>'
          '<circle cx="742" cy="742" r="150" fill="url(#badge)"/>'
          '<svg x="622" y="622" width="240" height="240" viewBox="0 0 24 24"><path d="M4 8.5h11a1.5 1.5 0 0 1 1.5 1.5v6.5a1.5 1.5 0 0 1-1.5 1.5H4a1.5 1.5 0 0 1-1.5-1.5V10A1.5 1.5 0 0 1 4 8.5z M9.5 18v2.5 M6.5 20.5h6 M17.5 3.5a5 5 0 0 1 3 4.6 M17.2 6.2a2.2 2.2 0 0 1 1.1 1.9" fill="none" stroke="#FFFFFF" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"/></svg>')
SHADOW = '<circle cx="50" cy="51.6" r="48" fill="#0F172A" fill-opacity=".22"/>'


def icon(small):
    if small:
        body = f'<svg x="120" y="110" width="700" height="700" viewBox="0 0 100 100">{SHADOW}{mark.e_small()}</svg>'
        defs = mark.defs()
    else:
        body = f'<svg x="120" y="100" width="680" height="680" viewBox="0 0 100 100">{SHADOW}{mark.e_under()}{mark.crest_over()}</svg>'
        defs = mark.defs() + mark.helmet_defs()
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">'
            f'<defs>{TILE}{defs}</defs>{TILE_BODY}{body}{SCREEN}</svg>\n')


def write_ico(path, pngs):
    """An .ico of PNG pictures (Windows Vista and later), smallest first."""
    head = struct.pack("<HHH", 0, 1, len(pngs))
    entries, data, off = b"", b"", 6 + 16 * len(pngs)
    for size, blob in pngs:
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(blob), off + len(data))
        data += blob
    with open(path, "wb") as fh:
        fh.write(head + entries + data)


def draw_1024(svg_path, png_path, tmp):
    """The SVG as a 1024 px PNG with its see-through corners kept."""
    if shutil.which("rsvg-convert"):
        subprocess.run(["rsvg-convert", "-w", "1024", "-h", "1024", "-o", png_path, svg_path], check=True)
        return
    if not os.path.exists(CHROME):
        sys.exit("Needs rsvg-convert or Google Chrome to draw the icon.")
    page = os.path.join(tmp, "page.html")
    with open(page, "w") as fh:
        fh.write('<!doctype html><html><body style="margin:0;background:transparent">'
                 f'<img src="file://{svg_path}" width="1024" height="1024" style="display:block"></body></html>')
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
                    "--default-background-color=00000000", "--window-size=1024,1024", f"--user-data-dir={tmp}/chrome",
                    f"--screenshot={png_path}", "file://" + page], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    os.makedirs(ICONS, exist_ok=True)
    for name, small in (("icon-source.svg", False), ("icon-small.svg", True)):
        with open(os.path.join(ICONS, name), "w") as fh:
            fh.write(icon(small))
    with tempfile.TemporaryDirectory() as tmp:
        big, little = os.path.join(tmp, "big.png"), os.path.join(tmp, "small.png")
        draw_1024(os.path.join(ICONS, "icon-source.svg"), big, tmp)
        draw_1024(os.path.join(ICONS, "icon-small.svg"), little, tmp)
        sizes = sorted({16, 24, 32, 48, 64, 128, 256, 512, 1024})
        for s in sizes:
            src = little if s < 64 else big
            out = f"{tmp}/{s}.png"
            if s == 1024:
                shutil.copy(src, out)
            else:
                subprocess.run(["sips", "-z", str(s), str(s), src, "--out", out], check=True, stdout=subprocess.DEVNULL)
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
