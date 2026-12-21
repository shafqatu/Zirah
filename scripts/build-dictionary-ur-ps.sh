#!/usr/bin/env bash
# Make Zirah Dictionary's Urdu, Pashto and English (docs/design.md, "Zirah
# Dictionary: Urdu, Pashto and English") as a package kept in out/prebuilt/:
#   out/prebuilt/zirah-dictionary-ur-ps_<YYYY.MM.DD>-0zirah1_all.deb
#   → /usr/share/zirah/dictionary/ur-ps/zirah-{urd,pus,eng}-*.{index.gz,dict.dz}
#     and zirah-{urd,pus}.forms.gz (scripts/dictionary-ur-ps.py makes them)
# scripts/build.sh adds out/prebuilt/*.deb to Zirah's own package repository
# and runs this first when the package is missing (if that fails, the image is
# built without these dictionaries; English and the FreeDict add-ons still work).
#
# The downloads happen once, in the build VM (about 59 MB), and are kept in
# /var/tmp/ferrix-dictionary-ur-ps/src with their SHA-256 sums:
#   urdu.jsonl, pashto.jsonl  Wiktionary's Urdu and Pashto words as kaikki.org
#                             extracts them (CC BY-SA 4.0 and GFDL)
#   oped.xml                  OPED, Open Pashto-English Dictionary, Austrian
#                             Academy of Sciences, Zenodo 17487678 (CC BY 4.0)
# ZIRAH_DICTIONARY_REFRESH=1 downloads them again.
#
# Usage: scripts/build-dictionary-ur-ps.sh
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/out/prebuilt"
W=/var/tmp/ferrix-dictionary-ur-ps
mkdir -p "$OUT"

limactl shell "$VM" -- bash -euo pipefail -c "
    mkdir -p '$W/src' '$W/pkg'
    cd '$W/src'
    if [ '${ZIRAH_DICTIONARY_REFRESH:-0}' = 1 ] || [ ! -s urdu.jsonl ] || [ ! -s pashto.jsonl ] || [ ! -s oped.xml ] \
        || ! sha256sum -c --quiet SHA256SUMS; then
        rm -f urdu.jsonl pashto.jsonl oped.xml SHA256SUMS ./*.part
        get() { curl -fsSL --proto '=https' -A 'Zirah-build' -o \"\$1.part\" \"\$2\" && mv \"\$1.part\" \"\$1\"; }
        get urdu.jsonl https://kaikki.org/dictionary/Urdu/kaikki.org-dictionary-Urdu.jsonl
        get pashto.jsonl https://kaikki.org/dictionary/Pashto/kaikki.org-dictionary-Pashto.jsonl
        get oped.xml 'https://zenodo.org/records/17487678/files/3_oped-archive_2025-10-30.xml?download=1'
        sha256sum urdu.jsonl pashto.jsonl oped.xml > SHA256SUMS
        date -u +%Y%m%d > DATE
    fi
    DATE=\$(cat DATE)
    P='$W/pkg/root'
    rm -rf \"\$P\"
    install -d \"\$P/DEBIAN\" \"\$P/usr/share/zirah/dictionary/ur-ps\" \"\$P/usr/share/doc/zirah-dictionary-ur-ps\"
    python3 -I '$ROOT/scripts/dictionary-ur-ps.py' '$W/src' \"\$P/usr/share/zirah/dictionary/ur-ps\" >&2
    V=\"\${DATE:0:4}.\${DATE:4:2}.\${DATE:6:2}-0zirah1\"
    cat > \"\$P/usr/share/doc/zirah-dictionary-ur-ps/copyright\" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: Wiktionary (Urdu and Pashto entries); OPED
Source: https://kaikki.org/dictionary/Urdu/ and https://kaikki.org/dictionary/Pashto/
 (Wiktionary, extracted by kaikki.org with wiktextract), and
 https://zenodo.org/records/17487678 (OPED), downloaded \$DATE
Comment: Changed by Zirah (scripts/dictionary-ur-ps.py): turned into dictd's
 file format; English-Urdu and English-Pashto turned round from the other
 direction; Urdu-Pashto and Pashto-Urdu matched through shared English meanings.

Files: usr/share/zirah/dictionary/ur-ps/zirah-urd-* usr/share/zirah/dictionary/ur-ps/zirah-eng-urd.*
 usr/share/zirah/dictionary/ur-ps/zirah-urd.forms.gz
Copyright: Wiktionary contributors (https://en.wiktionary.org)
License: CC-BY-SA-4.0 or GFDL-1.3+

Files: usr/share/zirah/dictionary/ur-ps/zirah-pus-* usr/share/zirah/dictionary/ur-ps/zirah-eng-pus.*
 usr/share/zirah/dictionary/ur-ps/zirah-pus.forms.gz
Copyright: OPED: Austrian Academy of Sciences (ÖAW), Open Pashto-English Dictionary
 Wiktionary contributors (https://en.wiktionary.org)
License: CC-BY-4.0 and (CC-BY-SA-4.0 or GFDL-1.3+)
Comment: OPED's entries under CC BY 4.0; the Pashto words OPED lacks come from
 Wiktionary (CC BY-SA 4.0 or GFDL), so these files as a whole are CC BY-SA 4.0.

License: CC-BY-4.0
 Creative Commons Attribution 4.0 International,
 https://creativecommons.org/licenses/by/4.0/

License: CC-BY-SA-4.0
 Creative Commons Attribution-ShareAlike 4.0 International,
 https://creativecommons.org/licenses/by-sa/4.0/

License: GFDL-1.3+
 GNU Free Documentation License 1.3 or later; on Debian systems the full
 text is in /usr/share/common-licenses/GFDL-1.3.
EOF
    chmod -R u=rwX,go=rX \"\$P/usr\"
    SIZE=\$(du -k -s \"\$P/usr\" | cut -f1)
    cat > \"\$P/DEBIAN/control\" <<EOF
Package: zirah-dictionary-ur-ps
Version: \$V
Architecture: all
Maintainer: Zirah <https://github.com/shafqatu/Zirah>
Installed-Size: \$SIZE
Section: misc
Priority: optional
Description: Zirah Dictionary's Urdu, Pashto and English
 Urdu-English and English-Urdu (Wiktionary), Pashto-English and
 English-Pashto (OPED and Wiktionary), and Urdu-Pashto both ways, matched
 through English, for Zirah Dictionary. Looked up on the computer; nothing
 is sent anywhere. Data: Wiktionary (CC BY-SA 4.0), OPED (CC BY 4.0).
EOF
    rm -f '$W/pkg/'*.deb
    dpkg-deb --root-owner-group -Zxz --build \"\$P\" '$W/pkg/zirah-dictionary-ur-ps_'\"\$V\"'_all.deb' > /dev/null
    rm -f '$OUT/'zirah-dictionary-ur-ps_*_all.deb
    cp '$W/pkg/zirah-dictionary-ur-ps_'\"\$V\"'_all.deb' '$OUT/'
    du -k -s \"\$P/usr\" >&2
    echo \"out/prebuilt/zirah-dictionary-ur-ps_\${V}_all.deb\"
"
