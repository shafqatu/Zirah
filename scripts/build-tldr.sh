#!/usr/bin/env bash
# Make tldr's pages for Zirah's Terminal (the short examples `tldr tar` shows)
# from the tldr-pages project's release (CC BY 4.0,
# https://github.com/tldr-pages/tldr), as a package kept in out/prebuilt/:
#   out/prebuilt/zirah-tldr-pages_<version>-0zirah1_all.deb
#   → /usr/share/zirah/tldr/cache/tldr-pages/pages{,.<language>}/{common,linux}/
# where tealdeer (Debian's tldr) reads them (/usr/share/zirah/tldr/config.toml;
# its own updates are off: the pages come with Zirah's updates). English and
# the languages Zirah has that tldr-pages has too; the pages for other
# systems (macOS, Windows, BSD…) are left out.
#
# The download happens once, in the build VM (github.com, 23 MB), pinned to
# one release and its SHA-256 below (OK'd 2 January 2027); it is kept in
# /var/tmp/ferrix-tldr/src. A new release: change VERSION and SHA256 together,
# after reading its LICENSE.md.
#
# Usage: scripts/build-tldr.sh
set -euo pipefail

VERSION=2.3
URL="https://github.com/tldr-pages/tldr/releases/download/v$VERSION/tldr.zip"
SHA256=313a784e5c24bcd0fc3c25651f5f3cad9944c9b34512e09e06e957fb8329940c
# Zirah's languages (src/language/translations) that tldr-pages has, as its
# folders name them: Zirah's pt is Portugal's (pages.pt_PT), zh_CN is pages.zh.
# Zirah's af, et, fil, hr, hu, lt, lv, ms, ps, sk and sl have none (2.3):
# people there get the English pages.
LANGS="ar ca cs da de es fi fr hi id it nb nl pl pt_PT pt_BR ro sv sw tr ur vi zh"

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/out/prebuilt"
W=/var/tmp/ferrix-tldr
mkdir -p "$OUT"

limactl shell "$VM" -- bash -euo pipefail -c "
    mkdir -p '$W/src' '$W/pkg'
    cd '$W/src'
    Z=tldr-$VERSION.zip
    if ! { [ -s \$Z ] && echo '$SHA256  '\$Z | sha256sum -c --quiet; }; then
        rm -f tldr-*.zip *.part
        curl -fsSL --proto '=https' -A 'Zirah-build https://github.com/shafqatu/Zirah' -o \$Z.part '$URL'
        if ! echo '$SHA256  '\$Z.part | sha256sum -c --quiet; then
            rm -f \$Z.part
            echo 'build-tldr: the download is not tldr-pages $VERSION as pinned (SHA-256 differs)' >&2
            exit 1
        fi
        mv \$Z.part \$Z
    fi
    P='$W/pkg/root'
    rm -rf \"\$P\"
    install -d \"\$P/DEBIAN\" \"\$P/usr/share/zirah/tldr/cache/tldr-pages\" \"\$P/usr/share/doc/zirah-tldr-pages\"
    python3 -I - \"\$Z\" \"\$P/usr/share/zirah/tldr/cache/tldr-pages\" '$LANGS' <<'PY'
import os, sys, zipfile
zip_path, dest, langs = sys.argv[1], sys.argv[2], sys.argv[3].split()
keep = {'pages'} | {'pages.' + l for l in langs}
z = zipfile.ZipFile(zip_path)
found = set()
for info in z.infolist():
    parts = info.filename.split('/')
    if len(parts) != 3 or parts[0] not in keep or parts[1] not in ('common', 'linux') or not parts[2].endswith('.md'):
        continue
    if '..' in parts or parts[2].startswith('.'):
        continue
    os.makedirs(os.path.join(dest, parts[0], parts[1]), exist_ok=True)
    with open(os.path.join(dest, *parts), 'wb') as f:
        f.write(z.read(info))
    found.add(parts[0])
missing = sorted(keep - found)
if missing:
    sys.exit('build-tldr: no pages in the release for ' + ', '.join(missing))
PY
    cat > \"\$P/usr/share/doc/zirah-tldr-pages/copyright\" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: tldr-pages
Source: $URL

Files: usr/share/zirah/tldr/cache/tldr-pages/*
Copyright: 2014-present the tldr-pages team (https://github.com/orgs/tldr-pages/people)
 and contributors (https://github.com/tldr-pages/tldr/graphs/contributors)
License: CC-BY-4.0
 Creative Commons Attribution 4.0 International,
 https://creativecommons.org/licenses/by/4.0/
 Changed by Zirah: only the pages for Linux and for every system (common), in
 English and in the languages Zirah has; otherwise unchanged.
EOF
    chmod -R u=rwX,go=rX \"\$P/usr\"
    SIZE=\$(du -k -s \"\$P/usr\" | cut -f1)
    V='$VERSION-0zirah1'
    cat > \"\$P/DEBIAN/control\" <<EOF
Package: zirah-tldr-pages
Version: \$V
Architecture: all
Maintainer: Zirah <https://github.com/shafqatu/Zirah>
Installed-Size: \$SIZE
Section: doc
Priority: optional
Description: Short examples for commands, for tldr in Zirah's Terminal
 The tldr-pages project's pages ($VERSION) for Linux and every system, in
 English and in the languages Zirah has, read by tealdeer (tldr). Nothing
 is fetched: new pages come with Zirah's updates. Pages: CC BY 4.0, the
 tldr-pages team and contributors.
EOF
    rm -f '$W/pkg/'*.deb
    dpkg-deb --root-owner-group -Zxz --build \"\$P\" '$W/pkg/zirah-tldr-pages_'\"\$V\"'_all.deb' > /dev/null
    rm -rf \"\$P\"
    rm -f '$OUT/'zirah-tldr-pages_*_all.deb
    cp '$W/pkg/zirah-tldr-pages_'\"\$V\"'_all.deb' '$OUT/'
    echo \"out/prebuilt/zirah-tldr-pages_\${V}_all.deb\"
"
