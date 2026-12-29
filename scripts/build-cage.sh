#!/usr/bin/env bash
# Build Zirah's cage, the sign-in screen's compositor, from Debian 13's own
# cage source with Zirah's two patches (mkosi/cage/zirah-output-power.patch:
# screen off and on through wlroots' output power protocol, for the sign-in
# screen's rest, src/greeter/rest.h; mkosi/cage/zirah-steel-ground.patch: the
# start-up screen's steel, not black, while no window is there), into a
# Debian package for one architecture, kept in out/prebuilt/ (today):
#   out/prebuilt/cage_0.2.0-2+zirah2_<arm64|amd64>.deb
# scripts/build.sh adds it to Zirah's own package repository when it's there,
# where its version wins over Debian's (it never builds it: run this by hand,
# once per architecture). Without it, or once Debian ships a newer cage (a
# security fix), images get Debian's cage: the sign-in screen then still goes
# darker and the computer still sleeps, but the screen stays lit. The build
# runs in the build VM, in a throwaway Debian 13 root made by mkosi (x86-64
# emulated: slow), never in an image.
#
# Usage: scripts/build-cage.sh ARCH    (arm64 or x86-64)
#
# The source is the newest cage Debian 13 has (trixie or trixie-security),
# never a pinned version: run this again before a release. It is fetched in
# the build VM with apt-get source (its own apt setup), so Debian's signed
# index and the files' hashes vouch for it, and unpacked with dpkg-source
# (Debian's patches applied). Older Zirah builds of this architecture are
# replaced.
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
    *) sed -n '2,26p' "$0" >&2; exit 1 ;;
esac
# (ZIRAH_PREBUILT_OUT: somewhere else first, to try the package before images take it)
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
    echo "$$ cage for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-cage
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    # The VM's /var/tmp is everyone's (1777): whatever happens in this build,
    # it is left that way
    guard() { [ \"\$(stat -c %a /var/tmp)\" = 1777 ] || { echo 'build-cage: /var/tmp had been changed, set back to 1777' >&2; chmod 1777 /var/tmp; }; }
    trap guard EXIT
    guard
    mkdir -p '$W/$ARCH/out' '$W/$ARCH/build' '$W/$ARCH/workspace' '$W/cache' '$W/apt/lists/partial' '$W/apt/cache/archives/partial' '$W/dl'
    # Debian's own source of cage, with apt's checks (its signed index, then
    # the files' hashes), through an apt setup of this build's own (the
    # security archive too: Debian's fixes come out there first)
    # (and the package Debian built from it, for the libraries it needs)
    printf '%s\n' \
        'deb-src [signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian trixie main' \
        'deb-src [signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian-security trixie-security main' \
        'deb [arch=$DEBARCH signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian trixie main' \
        'deb [arch=$DEBARCH signed-by=/usr/share/keyrings/debian-archive-keyring.gpg] http://deb.debian.org/debian-security trixie-security main' \
        > '$W/apt/sources.list'
    A=\"-o Dir::Etc::SourceList=$W/apt/sources.list -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists=$W/apt/lists -o Dir::Cache=$W/apt/cache -o APT::Architecture=$DEBARCH -o APT::Architectures=$DEBARCH\"
    apt-get \$A -qq update
    # The newest cage source there
    VERSION=
    for v in \$(apt-cache \$A showsrc cage | sed -n 's/^Version: //p'); do
        if [ -z \"\$VERSION\" ] || dpkg --compare-versions \"\$v\" gt \"\$VERSION\"; then VERSION=\$v; fi
    done
    [ -n \"\$VERSION\" ] || { echo 'No cage source in Debian 13' >&2; exit 1; }
    echo \"Debian 13's newest cage: \$VERSION\"
    cd '$W/dl'
    [ -f cage_\$VERSION.dsc ] || apt-get \$A -qq source --download-only cage=\$VERSION
    rm -rf '$W/$ARCH/src'; mkdir -p '$W/$ARCH/src/zirah'
    dpkg-source -x cage_\$VERSION.dsc '$W/$ARCH/src/cage' > /dev/null
    cp cage_\$VERSION.dsc '$W/$ARCH/src/cage/zirah-source.dsc'
    # Debian's own package of that version: only its Depends line is used
    rm -f cage_*_$DEBARCH.deb
    apt-get \$A -qq download cage=\$VERSION
    dpkg-deb -f cage_*_$DEBARCH.deb Depends > '$W/$ARCH/src/zirah/debian-depends'
    echo \"Debian's cage needs: \$(cat '$W/$ARCH/src/zirah/debian-depends')\"
    cp '$ROOT/mkosi/cage/zirah-output-power.patch' '$ROOT/mkosi/cage/zirah-steel-ground.patch' '$ROOT/mkosi/cage/wlr-output-power-management-unstable-v1.xml' '$W/$ARCH/src/zirah/'
    mkosi -C '$ROOT/mkosi/cage' --architecture='$ARCH' \
        --build-sources='$W/$ARCH/src/cage:cage,$W/$ARCH/src/zirah:zirah' \
        --workspace-directory='$W/$ARCH/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/$ARCH/build' --output-directory='$W/$ARCH/out' -f build
    deb=\$(find '$W/$ARCH/build' -path '*/deb/*' -name \"cage_\${VERSION}+zirah2_$DEBARCH.deb\" | head -n 1)
    [ -n \"\$deb\" ] || { echo 'No cage package made' >&2; exit 1; }
    cp \"\$deb\" '$OUT/.cage-$DEBARCH.part'
    rm -f '$OUT'/cage_*+zirah[0-9]*_$DEBARCH.deb
    mv -f '$OUT/.cage-$DEBARCH.part' '$OUT/'\"\$(basename \"\$deb\")\"
"
# The unpacked source and the build's own root aren't needed again (the .dsc
# and tarballs in $W/dl and mkosi's package cache are kept for the other
# architecture)
limactl shell "$VM" -- sudo rm -rf --one-file-system "$W/$ARCH"
limactl shell "$VM" -- sudo fstrim / > /dev/null 2>&1 || true
ls -l "$OUT"/cage_*+zirah2_"$DEBARCH".deb
