#!/usr/bin/env python3
# Makes Zirah Dictionary's language add-ons (docs/design.md, "Zirah
# Dictionary"; decided 10 Dec 2026: "Add-ons plus online on"): one add-on per
# language with FreeDict's dictionaries between it and English, both ways
# where FreeDict has both. For each language this writes
#
#   mkosi/addons/dict-<code>/addon.conf, build.sh    (read by scripts/build-addon.sh)
#   mkosi/mkosi.profiles/sealed/mkosi.extra/usr/share/zirah/addons/dict-<code>.conf
#                                                     (the catalog: hidden until installed)
#
# build.sh copies only the dictionaries (an index and a dictzip file each)
# into /usr/share/zirah/dictionary/freedict, so dictd is never installed.
# Each file carries its licence (GPL or CC BY-SA) in its 00-database-info entry.
# Run again after changing the table:   python3 scripts/dictionary-addons.py
#
# The table: ISO 639-3 code, name, English → it, it → English, FreeDict's
# version in Debian 13, download bytes and installed KB of its packages (both
# directions), as apt-cache showed them on 10 December 2026.
import os

LANGS = [
    ("afr", "Afrikaans", True, True, "2022.04.21", 286208, 499),
    ("ara", "Arabic", True, True, "2022.04.21", 3147644, 5024),
    ("bul", "Bulgarian", True, False, "2024.11.01", 2939884, 3267),
    ("cat", "Catalan", True, True, "2024.11.01", 3523608, 4107),
    ("zho", "Chinese", True, False, "2024.11.01", 1958256, 2198),
    ("hrv", "Croatian", True, True, "2022.04.21", 4258612, 6260),
    ("ces", "Czech", True, True, "2022.04.21", 1981992, 3858),
    ("dan", "Danish", True, True, "2022.04.21", 179200, 345),
    ("nld", "Dutch", True, True, "2022.04.21", 796572, 1206),
    ("epo", "Esperanto", False, True, "2022.04.21", 3661612, 6177),
    ("fin", "Finnish", True, True, "2024.11.01", 8361864, 9631),
    ("fra", "French", True, True, "2022.04.21", 441544, 710),
    ("deu", "German", True, True, "2022.04.21", 40141056, 54520),
    ("ell", "Greek", True, True, "2022.04.21", 1890952, 2907),
    ("hin", "Hindi", True, False, "2022.04.21", 1420520, 1705),
    ("hun", "Hungarian", True, True, "2022.04.21", 8258748, 11677),
    ("isl", "Icelandic", False, True, "2022.04.21", 240500, 398),
    ("ind", "Indonesian", True, False, "2024.11.01", 1067600, 1210),
    ("gle", "Irish", True, True, "2022.04.21", 99036, 243),
    ("ita", "Italian", True, True, "2022.04.21", 204440, 392),
    ("jpn", "Japanese", True, True, "2024.11.01", 14772540, 21182),
    ("kha", "Khasi", False, True, "2022.04.21", 77936, 157),
    ("kur", "Kurdish", False, True, "2022.04.21", 93256, 202),
    ("lat", "Latin", True, True, "2022.04.21", 153064, 319),
    ("lit", "Lithuanian", True, True, "2022.04.21", 529976, 770),
    ("nor", "Norwegian", True, False, "2024.11.01", 940524, 1067),
    ("pol", "Polish", True, True, "2022.04.21", 3158664, 3784),
    ("por", "Portuguese", True, True, "2022.04.21", 694608, 1059),
    ("rom", "Romani", True, False, "2022.04.21", 48656, 119),
    ("rus", "Russian", True, True, "2024.11.01", 7139020, 8465),
    ("srp", "Serbian", True, True, "2022.04.21", 67052, 202),
    ("slk", "Slovak", False, True, "2022.04.21", 42120, 111),
    ("slv", "Slovenian", False, True, "2022.04.21", 165004, 269),
    ("spa", "Spanish", True, True, "2024.11.01", 4603580, 5302),
    ("swh", "Swahili", True, True, "2022.04.21", 135788, 291),
    ("swe", "Swedish", True, True, "2024.11.01", 3449272, 3981),
    ("tur", "Turkish", True, True, "2022.04.21", 2251872, 2680),
    ("cym", "Welsh", True, True, "2022.04.21", 592024, 941),
]

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDONS = os.path.join(ROOT, "mkosi", "addons")
CATALOG = os.path.join(ROOT, "mkosi", "mkosi.profiles", "sealed", "mkosi.extra", "usr", "share", "zirah", "addons")


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


for code, name, from_en, to_en, version, download, installed in LANGS:
    pairs = ([f"eng-{code}"] if from_en else []) + ([f"{code}-eng"] if to_en else [])
    way = "⇄" if from_en and to_en else ("→" if from_en else "←")
    words = f"English {way} {name}" if way != "←" else f"{name} → English"
    packages = " ".join(f"dict-freedict-{p}" for p in pairs)
    mb = max(0.1, round(download / 1e6, 1))
    folder = os.path.join(ADDONS, f"dict-{code}")
    write(os.path.join(folder, "addon.conf"), f"""# Zirah Dictionary's {name} (made by scripts/dictionary-addons.py; change
# the table there): FreeDict's {words} dictionaries, about {mb} MB to fetch.
# Fetched from Dictionary's settings (an administrator's password, as for
# every add-on); it joins the running system at once (Live=yes) and
# Dictionary lists it under the search. build.sh copies only the
# dictionaries; FreeDict's packages stay in the build root.
TITLE="{name} dictionary (FreeDict)"
ARCHES="x86-64 arm64"
# shellcheck disable=SC2034
PACKAGES=""
DKMS_PACKAGES=""
BUILD_PACKAGES="{packages}"
DRIVER_VERSION="{version}"
RELOAD_MANAGER=0
MODULE=""
""")
    copies = "\n".join(f"install -m 0644 /usr/share/dictd/freedict-{p}.index /usr/share/dictd/freedict-{p}.dict.dz \"$D/\"" for p in pairs)
    write(os.path.join(folder, "build.sh"), f"""#!/bin/sh
# Zirah Dictionary's {name} add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
{copies}
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh {packages}
""", 0o755)
    write(os.path.join(CATALOG, f"dict-{code}.conf"), f"""# Zirah's system add-ons (docs/design.md, "System add-ons"): what
# Control Panel and zirah-updated know about each one before it's
# installed. Made by scripts/dictionary-addons.py; built by
# scripts/build-addon.sh from mkosi/addons/dict-{code}/ for each Zirah version.
#
# Zirah Dictionary's {name} ({words}, FreeDict). Fetched from Dictionary's
# settings; hidden from Software until it's installed. Live=yes: it joins
# /usr at once.
[Addon]
Title={name} dictionary (FreeDict)
Description={words} words from FreeDict, for Zirah Dictionary. They're read on this computer; nothing you look up is sent anywhere.
Kind=other
NonFree=no
Driver={version}
Architectures=x86-64 arm64
Live=yes
Icon=dictionary
Hidden=yes
""")
print(f"{len(LANGS)} language add-ons written")
