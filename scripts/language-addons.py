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
# Spell check everywhere (0.9.6, OK'd 21 Dec 2026: "English in Zirah, other
# languages in their language packs"): each pack also brings its language's
# spelling list for the spelling service (src/spell), which Office and
# Firefox use too; Swahili has a pack with its spelling list alone.
# Spelling-only packs (0.9.7, the user's OK 23 Dec 2026: "Only the six"):
# Russian, Ukrainian, Greek, Hebrew, Basque and Galician, which Zirah doesn't
# speak yet, get packs with their spelling list alone, like Swahili's; the
# catalog says SpellingOnly=yes, and Control Panel's Add a language says so.
# Run again after changing the table:   python3 scripts/language-addons.py
#
# The table: Zirah's code (src/language/words.py), name, Debian's
# firefox-esr-l10n-<x> and libreoffice-l10n-<x> (None: there is none), and
# their installed KB as apt-cache showed them on 14 December 2026.
import os
import shutil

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
    # Swahili: Debian has neither Firefox's nor Office's; its pack is its
    # spelling list alone (Zirah's own words aren't in Swahili yet)
    ("sw", "Swahili", None, None, 0, 0),
    # Spelling only (0.9.7): Debian has Firefox's and Office's words for
    # these, but Zirah's own aren't in them yet, so only the list comes
    ("ru", "Russian", None, None, 0, 0),
    ("uk", "Ukrainian", None, None, 0, 0),
    ("el", "Greek", None, None, 0, 0),
    ("he", "Hebrew", None, None, 0, 0),
    ("eu", "Basque", None, None, 0, 0),
    ("gl", "Galician", None, None, 0, 0),
]

# Each language's spelling list (src/spell/core/languages.cpp says the same):
# Debian's package, the lists in /usr/share/hunspell that are another
# language's and stay out (Nynorsk, Finland's Swedish, Valencian), and the
# installed KB of the lists kept (21 December 2026). Finnish is Voikko's: the
# library, HFST's speller it uses and the Finnish morphology. Malay, Filipino
# (and Urdu and Pashto, which have no pack) have no good free list.
SPELL = {
    "sv": ("hunspell-sv", ["sv_FI"], 2285), "da": ("hunspell-da", [], 3786), "nb": ("hunspell-no", ["nn_NO"], 5166),
    "de": ("hunspell-de-de", [], 1107), "nl": ("hunspell-nl", [], 2474), "fr": ("hunspell-fr-classical", [], 2816),
    "es": ("hunspell-es", [], 864), "ca": ("hunspell-ca", ["ca_ES-valencia"], 3110), "it": ("hunspell-it", [], 1332),
    "pt": ("hunspell-pt-pt", [], 1532), "pt_BR": ("hunspell-pt-br", [], 5328), "pl": ("hunspell-pl", [], 4673),
    "cs": ("hunspell-cs", [], 3678), "sk": ("hunspell-sk", [], 3502), "hu": ("hunspell-hu", [], 3898),
    "ro": ("hunspell-ro", [], 2197), "hr": ("hunspell-hr", [], 807), "sl": ("hunspell-sl", [], 2912),
    "et": ("myspell-et", [], 4511), "lv": ("hunspell-lv", [], 1928), "lt": ("hunspell-lt", [], 1149),
    "tr": ("hunspell-tr", [], 37519), "id": ("hunspell-id", [], 457), "vi": ("hunspell-vi", [], 38),
    "af": ("hunspell-af", [], 1190), "ar": ("hunspell-ar", [], 7131), "hi": ("hunspell-hi", [], 296),
    "sw": ("hunspell-sw", [], 616),
    # Spelling only (0.9.7; sizes measured from trixie's packages 23 Dec
    # 2026); their licences, from Debian's copyright files: Russian's is a
    # BSD-style licence (keep the notice, mark changes, no endorsement; no
    # advertising clause), Hebrew's (Hspell's) AGPL-3+, Galician's "GPL"
    # with no version, the others GPL/LGPL/MPL. Hebrew and Galician are HELD
    # below until the legal check
    "ru": ("hunspell-ru", [], 3544), "uk": ("hunspell-uk", [], 8737), "el": ("hunspell-el", [], 10141),
    "he": ("hunspell-he", [], 7875), "eu": ("hunspell-eu", [], 5074), "gl": ("hunspell-gl", [], 9489),
}
VOIKKO = (["libvoikko1", "libhfstospell11", "voikko-fi"], 4467)
# Packs not made yet (the user, 23 Dec 2026: "Build four, hold two"):
# Hebrew's AGPL-3+ and Galician's versionless "GPL" wait for the legal check.
# No add-on and no catalog entry, so neither Control Panel nor the apps offer
# them (the spelling service offers only the catalog's packs); to make them,
# take them out of here and run this script again
HELD = {"he", "gl"}

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDONS = os.path.join(ROOT, "mkosi", "addons")
CATALOG = os.path.join(ROOT, "mkosi", "mkosi.profiles", "sealed", "mkosi.extra", "usr", "share", "zirah", "addons")


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


COPY_ALL = """for p in {packages}; do
    dpkg-query -L "$p" | while IFS= read -r f; do
        case "$f" in /usr/share/doc/*|/usr/share/lintian/*|/usr/share/bug/*) continue ;; esac
        if [ -L "$f" ] || [ -f "$f" ]; then
            mkdir -p "/out$(dirname "$f")"
            cp -a "$f" "/out$f"
        fi
    done
done
"""

# A hunspell package: only its lists in /usr/share/hunspell (not Chromium's
# .bdic copies or dictionaries-common's files), less another language's
COPY_LISTS = """# The spelling list: {package}'s lists in /usr/share/hunspell, nothing else
dpkg-query -L {package} | while IFS= read -r f; do
    case "$f" in{skip}
        /usr/share/hunspell/*) ;;
        *) continue ;;
    esac
    if [ -L "$f" ] || [ -f "$f" ]; then
        mkdir -p "/out$(dirname "$f")"
        cp -a "$f" "/out$f"
    fi
done
"""

for code, name, ff, lo, ff_kb, lo_kb in LANGS:
    if code in HELD:
        for old in (os.path.join(ADDONS, "lang-" + code), os.path.join(CATALOG, "lang-" + code + ".conf")):
            if os.path.isdir(old):
                shutil.rmtree(old)
            elif os.path.exists(old):
                os.remove(old)
        continue
    spell = SPELL.get(code)
    voikko = code == "fi"
    # Add-on names are a-z, 0-9 and - only (build-addon.sh, zirah-updated):
    # pt_BR's pack is lang-pt-br, zh_CN's lang-zh-cn (Control Panel asks for
    # it the same way, TypingSettings::getLanguagePack)
    code = code.lower().replace("_", "-")
    packages = ([f"firefox-esr-l10n-{ff}"] if ff else []) + ([f"libreoffice-l10n-{lo}"] if lo else [])
    spelling = [spell[0]] if spell else list(VOIKKO[0]) if voikko else []
    everything = packages + spelling
    apps = "Firefox and Zirah Office" if lo else "Firefox" if ff else ""
    which = f"{apps.replace(' and ', ', ')} and spelling" if apps and spelling else apps or "spelling"
    mb = round((ff_kb + lo_kb + (spell[2] if spell else VOIKKO[1] if voikko else 0)) / 1000, 1)
    whole = packages + (spelling if voikko else [])         # every file of these
    copy = COPY_ALL.format(packages=" ".join(whole)) if whole else ""
    if spell:
        skip = "".join(f"\n        /usr/share/hunspell/{s}.*) continue ;;" for s in spell[1])
        copy += COPY_LISTS.format(package=spell[0], skip=skip)
    folder = os.path.join(ADDONS, f"lang-{code}")
    write(os.path.join(folder, "addon.conf"), f"""# {name} for {which} (made by scripts/language-addons.py; change the
# table there): Debian's {' and '.join(everything)}, about {mb} MB
# installed. Fetched when {name} is added in Control Panel › Language & Region
# (an administrator's password, as for every add-on); Live=yes: apps opened
# afterwards have it. build.sh copies only those packages' files; what they
# need stays in the build root.
TITLE="{name} for {which}"
ARCHES="x86-64 arm64"
# shellcheck disable=SC2034
PACKAGES=""
DKMS_PACKAGES=""
BUILD_PACKAGES="{' '.join(everything)}"
DRIVER_VERSION="1"
RELOAD_MANAGER=0
MODULE=""
""")
    write(os.path.join(folder, "build.sh"), f"""#!/bin/sh
# {name} for {which} (made by scripts/language-addons.py): the files of
# {' and '.join(everything)} from the build root and their copyright files, nothing else.
set -eu
{copy}# Their licences (Debian's copyright files) go with them
sh /src/scripts/addon-copyright.sh {' '.join(everything)}
""", 0o755)
    if apps and spelling:
        where = "Zirah's apps" if voikko else "Zirah's apps, Zirah Office and Firefox"
        description = f"{apps} in {name}: their menus and words; and {name} spelling for {where}. Zirah's own apps speak it already."
    elif apps:
        description = f"{apps} in {name}: their menus and words. Zirah's own apps speak it already."
    else:
        description = f"{name} spelling for Zirah's apps, Zirah Office and Firefox."
    # (Control Panel's Add a language: "Spelling only", not Firefox and Office)
    only = "" if apps else "SpellingOnly=yes\n"
    write(os.path.join(CATALOG, f"lang-{code}.conf"), f"""# Zirah's system add-ons (docs/design.md, "System add-ons"): what
# Control Panel and zirah-updated know about each one before it's
# installed. Made by scripts/language-addons.py; built by
# scripts/build-addon.sh from mkosi/addons/lang-{code}/ for each Zirah version.
#
# {name} for {which}. Fetched when {name} is added in Control Panel ›
# Language & Region; hidden from Software. Live=yes: it joins /usr at once.
[Addon]
Title={name} for {which}
Description={description}
Kind=other
NonFree=no
Driver=1
Architectures=x86-64 arm64
Live=yes
Icon=language
Hidden=yes
{only}""")
print(f"{len(LANGS) - len(HELD)} language packs written ({', '.join(sorted(HELD))} held)")
