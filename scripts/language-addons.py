#!/usr/bin/env python3
# Makes Zirah's language packs (docs/design.md, "Many languages"; decided
# 14 Dec 2026: "Firefox and Office packs download only when someone adds that
# language"): one system add-on per language Zirah speaks with Firefox's
# language pack and LibreOffice's (Zirah Office's editor) words in it, fetched
# when the language is added in Control Panel › Language & Region. Zirah's own
# words are in the image (src/language/translations); these are the other two.
# For each language this writes
#
#   mkosi/addons/lang-<code>/addon.conf, build.sh    (read by scripts/build-addon.sh)
#   mkosi/mkosi.profiles/sealed/mkosi.extra/usr/share/zirah/addons/lang-<code>.conf
#                                                     (the catalog: hidden from Software)
#
# build.sh copies only the files of Debian's firefox-esr-l10n-* and
# libreoffice-l10n-* packages: they stay in the build root, with the
# LibreOffice they need, and nothing else comes into the add-on. Office's
# words do nothing until the Office add-on is there; LibreOffice's help in
# the language (about 33 MB more) stays out.
# Run again after changing the table:   python3 scripts/language-addons.py
#
# The table: Zirah's code (src/language/words.py), name, Debian's
# firefox-esr-l10n-<x> and libreoffice-l10n-<x> (None: there is none), and
# their installed KB as apt-cache showed them on 14 December 2026.
import os

LANGS = [
    ("sv", "Swedish", "sv-se", "sv", 535, 4235),
    ("da", "Danish", "da", "da", 528, 4249),
    ("nb", "Norwegian", "nb-no", "nb", 528, 4107),
    ("fi", "Finnish", "fi", "fi", 535, 3577),
    ("de", "German", "de", "de", 555, 4363),
    ("nl", "Dutch", "nl", "nl", 537, 4327),
    ("fr", "French", "fr", "fr", 560, 4433),
    ("es", "Spanish", "es-es", "es", 548, 4385),
    ("ca", "Catalan", "ca", "ca", 545, 8371),
    ("it", "Italian", "it", "it", 542, 4365),
    ("pt", "Portuguese (Portugal)", "pt-pt", "pt", 548, 3864),
    ("pt_BR", "Portuguese (Brazil)", "pt-br", "pt-br", 541, 4347),
    ("pl", "Polish", "pl", "pl", 564, 4269),
    ("cs", "Czech", "cs", "cs", 580, 4320),
    ("sk", "Slovak", "sk", "sk", 572, 4240),
    ("hu", "Hungarian", "hu", "hu", 569, 4269),
    ("ro", "Romanian", "ro", "ro", 554, 4290),
    ("hr", "Croatian", "hr", "hr", 544, 2699),
    ("sl", "Slovenian", "sl", "sl", 546, 4295),
    ("et", "Estonian", "et", "et", 456, 3342),
    ("lv", "Latvian", "lv", "lv", 558, 2732),
    ("lt", "Lithuanian", "lt", "lt", 476, 3281),
    ("tr", "Turkish", "tr", "tr", 549, 4065),
    ("id", "Indonesian", "id", "id", 504, 4121),
    ("ms", "Malay", "ms", None, 434, 0),
    ("vi", "Vietnamese", "vi", "vi", 569, 3003),
    ("fil", "Filipino", "tl", None, 457, 0),
    ("af", "Afrikaans", "af", "af", 411, 4134),
    ("zh_CN", "Chinese (Simplified)", "zh-cn", "zh-cn", 552, 4130),
    ("ar", "Arabic", "ar", "ar", 574, 3061),
    ("hi", "Hindi", "hi-in", "hi", 485, 2209),
    # Swahili: Debian has neither (Zirah's own words only)
]

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDONS = os.path.join(ROOT, "mkosi", "addons")
CATALOG = os.path.join(ROOT, "mkosi", "mkosi.profiles", "sealed", "mkosi.extra", "usr", "share", "zirah", "addons")


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


for code, name, ff, lo, ff_kb, lo_kb in LANGS:
    # Add-on names are a-z, 0-9 and - only (build-addon.sh, zirah-updated):
    # pt_BR's pack is lang-pt-br, zh_CN's lang-zh-cn (Control Panel asks for
    # it the same way, TypingSettings::getLanguagePack)
    code = code.lower().replace("_", "-")
    packages = [f"firefox-esr-l10n-{ff}"] + ([f"libreoffice-l10n-{lo}"] if lo else [])
    which = "Firefox and Zirah Office" if lo else "Firefox"
    mb = round((ff_kb + lo_kb) / 1000, 1)
    folder = os.path.join(ADDONS, f"lang-{code}")
    write(os.path.join(folder, "addon.conf"), f"""# {name} for {which} (made by scripts/language-addons.py; change the
# table there): Debian's {' and '.join(packages)}, about {mb} MB
# installed. Fetched when {name} is added in Control Panel › Language & Region
# (an administrator's password, as for every add-on); Live=yes: apps opened
# afterwards have it. build.sh copies only those packages' files; what they
# need stays in the build root.
TITLE="{name} for {which}"
ARCHES="x86-64 arm64"
# shellcheck disable=SC2034
PACKAGES=""
DKMS_PACKAGES=""
BUILD_PACKAGES="{' '.join(packages)}"
DRIVER_VERSION="1"
RELOAD_MANAGER=0
MODULE=""
""")
    write(os.path.join(folder, "build.sh"), f"""#!/bin/sh
# {name} for {which} (made by scripts/language-addons.py): the files of
# {' and '.join(packages)} from the build root and their copyright files, nothing else.
set -eu
for p in {' '.join(packages)}; do
    dpkg-query -L "$p" | while IFS= read -r f; do
        case "$f" in /usr/share/doc/*|/usr/share/lintian/*|/usr/share/bug/*) continue ;; esac
        if [ -L "$f" ] || [ -f "$f" ]; then
            mkdir -p "/out$(dirname "$f")"
            cp -a "$f" "/out$f"
        fi
    done
done
# Their licences (Debian's copyright files) go with them
sh /src/scripts/addon-copyright.sh {' '.join(packages)}
""", 0o755)
    write(os.path.join(CATALOG, f"lang-{code}.conf"), f"""# Zirah's system add-ons (docs/design.md, "System add-ons"): what
# Control Panel and zirah-updated know about each one before it's
# installed. Made by scripts/language-addons.py; built by
# scripts/build-addon.sh from mkosi/addons/lang-{code}/ for each Zirah version.
#
# {name} for {which}. Fetched when {name} is added in Control Panel ›
# Language & Region; hidden from Software. Live=yes: it joins /usr at once.
[Addon]
Title={name} for {which}
Description={which} in {name}: their menus and words. Zirah's own apps speak it already.
Kind=other
NonFree=no
Driver=1
Architectures=x86-64 arm64
Live=yes
Icon=language
Hidden=yes
""")
print(f"{len(LANGS)} language packs written")
