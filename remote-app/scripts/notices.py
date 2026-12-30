#!/usr/bin/env python3
# Writes src-tauri/THIRD-PARTY-NOTICES.txt, which every build of Zirah Remote
# carries (a Tauri resource; next to the .exe on its own in dist/): what's in
# the app that isn't Zirah's, with the licence and notice files each part
# ships: the fonts in ui/fonts, the desktop pictures in ui/look, and every
# Rust crate built into it, OpenSSL 3.5 among them (openssl-src; all
# platforms', so the file is the same everywhere). The app itself is
# GPL-3.0-or-later (LICENSE.txt beside it). The build scripts run this first.
#   python3 scripts/notices.py
import importlib.util, json, os, sys, tempfile, types

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.dirname(HERE)
OUT = os.path.join(APP, "src-tauri", "THIRD-PARTY-NOTICES.txt")
FONTS = os.path.join(APP, "ui", "fonts")
LOOK = os.path.join(APP, "ui", "look", "CREDITS.md")

ROOT = os.path.dirname(APP)


def own_too(text):
    # The line (src/remote/line, a path crate outside this workspace) is
    # Zirah's own, under the app's licence: cargo-notices.py leaves only
    # workspace members to the program's own LICENSE, so it's counted as one
    meta = json.loads(text)
    for p in meta.get("packages", []):
        if p.get("source") is None and os.path.abspath(p["manifest_path"]).startswith(ROOT + os.sep):
            if p["id"] not in meta["workspace_members"]:
                meta["workspace_members"].append(p["id"])
    return meta


with tempfile.TemporaryDirectory() as t:
    crates = os.path.join(t, "crates.txt")
    spec = importlib.util.spec_from_file_location("cargo_notices", os.path.join(ROOT, "scripts", "notices", "cargo-notices.py"))
    cn = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cn)
    cn.json = types.SimpleNamespace(loads=own_too)
    sys.argv = ["cargo-notices.py", "--manifest-path", os.path.join(APP, "src-tauri", "Cargo.toml"),
                "--package", "zirah-remote", "--file", crates]
    cn.main()
    body = open(crates, encoding="utf-8").read()

with open(OUT + ".part", "w", encoding="utf-8", newline="\n") as o:
    o.write("Zirah Remote is free software under the GNU General Public License,\n"
            "version 3 or later (LICENSE.txt); its source is at\n"
            "https://github.com/shafqatu/Zirah/tree/main/remote-app (and src/remote).\n"
            "It contains the fonts, pictures and Rust crates below, under their own\n"
            "licences. OpenSSL 3.5 is built into it (the crate openssl-src, Apache-2.0).\n\n")
    o.write("#### Fonts (ui/fonts)\n")
    for f in sorted(os.listdir(FONTS)):
        if f.endswith(".txt"):
            o.write(f"\n--- {f}\n\n" + open(os.path.join(FONTS, f), encoding="utf-8").read().strip() + "\n")
    o.write("\n#### Pictures (ui/look)\n\n" + open(LOOK, encoding="utf-8").read().strip() + "\n\n")
    o.write(body)
os.replace(OUT + ".part", OUT)
print(f"Wrote {os.path.relpath(OUT, APP)}")
