#!/usr/bin/env bash
# Build Zirah's lean MuPDF for Zirah Reader's books (the sealed helper
# zirah-reader-book) from Debian 13's own mupdf source, without the fonts
# MuPDF carries for other scripts (mkosi/mupdf/ says which and why), into two
# Debian packages for one architecture, kept in out/prebuilt/ (today):
#   out/prebuilt/libmupdf25.1_1.25.1+ds1-6+deb13u1+zirah1_<arm64|amd64>.deb
#   out/prebuilt/libmupdf-dev_1.25.1+ds1-6+deb13u1+zirah1_<arm64|amd64>.deb
# scripts/build.sh adds them to Zirah's own package repository when they're
# there, where their version wins over Debian's (it never builds them: run
# this by hand, once per architecture). Without them, or once Debian ships a
# newer mupdf (a security fix), images get Debian's libmupdf25.1 (about 72 MB)
# and books still open. The build runs in the build VM, in a throwaway Debian
# 13 root made by mkosi (x86-64 emulated: slow), never in an image.
#
# Usage: scripts/build-mupdf.sh ARCH    (arm64 or x86-64)
#
# The source is the newest mupdf Debian 13 has (trixie or trixie-security),
# never a pinned version: run this again before a release and the lean
# library is made from Debian's latest fixes. It is fetched in the build VM
# with apt-get source (its own apt setup), so Debian's signed index and the
# files' hashes vouch for it, and unpacked with dpkg-source (Debian's patches
# applied). Older Zirah builds of this architecture are replaced.
#
# Environment: ZIRAH_BUILD_BY=<name> (shown to whoever waits for the build
# lock); ZIRAH_BUILD_LOCK_HELD=1 when called with the lock already held.
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ARCH="${1:-}"
case "$ARCH" in
    arm64) DEBARCH=arm64 ;;
    x86-64) DEBARCH=amd64 ;;
    *) sed -n '2,25p' "$0" >&2; exit 1 ;;
esac
# (ZIRAH_PREBUILT_OUT: somewhere else first, to try the packages before images take them)
OUT="${ZIRAH_PREBUILT_OUT:-$ROOT/out/prebuilt}"
mkdir -p "$OUT"

# One build at a time in the VM (the same lock as scripts/build.sh)
if [ "${ZIRAH_BUILD_LOCK_HELD:-0}" != 1 ]; then
    LOCK="$ROOT/out/.build.lock"
    waited=no
    while ! mkdir "$LOCK" 2>/dev/null; do
        holder=$(cat "$LOCK/owner" 2>/dev/null || true)
        pid=${holder%% *}
        if [ -n "$pid" ] && ! kill -0 "$pid" 2>/dev/null; then rm -rf "$LOCK"; continue; fi
        [ "$waited" = yes ] || echo "Waiting for the build that is running (${holder#* })" >&2
        waited=yes
        sleep 30
    done
    trap 'rm -rf "$LOCK"' EXIT
    echo "$$ MuPDF for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-mupdf
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    # The VM's /var/tmp is everyone's (1777): whatever happens in this build,
    # it is left that way (on 4 Dec it was found 0755 after a build here)
    guard() { [ \"\$(stat -c %a /var/tmp)\" = 1777 ] || { echo 'build-mupdf: /var/tmp had been changed, set back to 1777' >&2; chmod 1777 /var/tmp; }; }
    trap guard EXIT
    guard
    mkdir -p '$W/$ARCH/out' '$W/$ARCH/build' '$W/$ARCH/workspace' '$W/cache' '$W/apt/lists/partial' '$W/apt/cache/archives/partial' '$W/dl'
    # Debian's own source of mupdf, with apt's checks (its signed index, then
    # the files' hashes), through an apt setup of this build's own (the
    # security archive too: Debian's fixes come out there first)
    printf '%s\n' \
        'deb-src [signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian trixie main' \
        'deb-src [signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian-security trixie-security main' \
        > '$W/apt/sources.list'
    A=\"-o Dir::Etc::SourceList=$W/apt/sources.list -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists=$W/apt/lists -o Dir::Cache=$W/apt/cache\"
    apt-get \$A -qq update
    # The newest mupdf source there
    VERSION=
    for v in \$(apt-cache \$A showsrc mupdf | sed -n 's/^Version: //p'); do
        if [ -z \"\$VERSION\" ] || dpkg --compare-versions \"\$v\" gt \"\$VERSION\"; then VERSION=\$v; fi
    done
    [ -n \"\$VERSION\" ] || { echo 'No mupdf source in Debian 13' >&2; exit 1; }
    echo \"Debian 13's newest mupdf: \$VERSION\"
    cd '$W/dl'
    [ -f mupdf_\$VERSION.dsc ] || apt-get \$A -qq source --download-only mupdf=\$VERSION
    rm -rf '$W/$ARCH/src'; mkdir -p '$W/$ARCH/src'
    dpkg-source -x mupdf_\$VERSION.dsc '$W/$ARCH/src/mupdf' > /dev/null
    cp mupdf_\$VERSION.dsc '$W/$ARCH/src/mupdf/zirah-source.dsc'
    mkosi -C '$ROOT/mkosi/mupdf' --architecture='$ARCH' \
        --build-sources='$W/$ARCH/src/mupdf:mupdf' \
        --workspace-directory='$W/$ARCH/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/$ARCH/build' --output-directory='$W/$ARCH/out' -f build
    # Both or neither: images need the two from one build (libmupdf-dev wants
    # its own libmupdf25.1), so each is copied under a passing name first and
    # this architecture's older ones go only then
    lib=\$(find '$W/$ARCH/build' -name \"libmupdf[0-9]*_\${VERSION}+zirah1_$DEBARCH.deb\" | head -n 1)
    dev=\$(find '$W/$ARCH/build' -name \"libmupdf-dev_\${VERSION}+zirah1_$DEBARCH.deb\" | head -n 1)
    [ -n \"\$lib\" ] && [ -n \"\$dev\" ] || { echo 'The two MuPDF packages were not both made' >&2; exit 1; }
    cp \"\$lib\" '$OUT/.mupdf-lib-$DEBARCH.part'
    cp \"\$dev\" '$OUT/.mupdf-dev-$DEBARCH.part'
    rm -f '$OUT'/libmupdf[0-9]*+zirah1_$DEBARCH.deb '$OUT'/libmupdf-dev_*+zirah1_$DEBARCH.deb
    mv -f '$OUT/.mupdf-lib-$DEBARCH.part' '$OUT/'\"\$(basename \"\$lib\")\"
    mv -f '$OUT/.mupdf-dev-$DEBARCH.part' '$OUT/'\"\$(basename \"\$dev\")\"
"
# The unpacked source and the build's own root aren't needed again (the .dsc
# and tarballs in $W/dl and mkosi's package cache are kept for the other
# architecture)
limactl shell "$VM" -- sudo rm -rf --one-file-system "$W/$ARCH"
limactl shell "$VM" -- sudo fstrim / > /dev/null 2>&1 || true
ls -l "$OUT"/libmupdf*+zirah1_"$DEBARCH".deb
