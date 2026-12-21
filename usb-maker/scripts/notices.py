#!/usr/bin/env python3
# Writes src-tauri/THIRD-PARTY-NOTICES.txt, which every build of Zirah USB
# Maker carries (a Tauri resource; next to the .exe on its own in dist/):
# what's in the app that isn't Zirah's, with the licence and notice files
# each part ships: the fonts in ui/fonts and every Rust crate built into it
# (all platforms', so the file is the same everywhere). The app itself is
# GPL-3.0-or-later (LICENSE.txt beside it). The build scripts run this first.
#   python3 scripts/notices.py
import os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
OUT = os.path.join(APP, "src-tauri", "THIRD-PARTY-NOTICES.txt")
FONTS = os.path.join(APP, "ui", "fonts")

with tempfile.TemporaryDirectory() as t:
    crates = os.path.join(t, "crates.txt")
    subprocess.run([sys.executable, os.path.join(APP, "..", "scripts", "notices", "cargo-notices.py"),
                    "--manifest-path", os.path.join(APP, "src-tauri", "Cargo.toml"),
                    "--package", "zirah-usb-maker", "--file", crates], check=True)
    body = open(crates, encoding="utf-8").read()

with open(OUT + ".part", "w", encoding="utf-8", newline="\n") as o:
    o.write("Zirah USB Maker is free software under the GNU General Public License,\n"
            "version 3 or later (LICENSE.txt); its source is at\n"
            "https://github.com/shafqatu/Zirah/tree/main/usb-maker.\n"
            "It contains the fonts and the Rust crates below, under their own licences.\n\n")
    o.write("#### Fonts (ui/fonts)\n")
    for f in sorted(os.listdir(FONTS)):
        if f.endswith(".txt"):
            o.write(f"\n--- {f}\n\n" + open(os.path.join(FONTS, f), encoding="utf-8").read().strip() + "\n")
    o.write("\n")
    o.write(body)
os.replace(OUT + ".part", OUT)
print(f"Wrote {os.path.relpath(OUT, APP)}")
