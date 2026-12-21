#!/usr/bin/env bash
# Build obexd (bluez-obexd) for Zirah Phone from Debian 13's own BlueZ 5.82
# source, without Evolution's libraries, into a Debian package for one
# architecture, kept in out/prebuilt/:
#   out/prebuilt/bluez-obexd_<Debian's bluez version>+0zirah1_<arm64|amd64>.deb
# e.g. bluez-obexd_5.82-1.1+0zirah1_arm64.deb. "+0zirah1" sorts above
# Debian's own version and below its next security update (5.82-1.1+deb13u1):
# that update then replaces ours (bringing back Evolution's libraries) until
# this script is run again, which takes the newest bluez that trixie and
# trixie-security have. Run it before every release.
# scripts/build.sh adds it to Zirah's own package repository when it's there
# (it never builds it: run this by hand, once per architecture). The build
# runs in the build VM, in a throwaway Debian 13 root made by mkosi
# (mkosi/obexd/; x86-64 emulated), never in an image.
#
# Usage: scripts/build-obexd.sh ARCH    (arm64 or x86-64)
#
# The source is fetched in the build VM with apt-get source (its own apt
# setup: trixie, trixie-updates, trixie-security), so Debian's signed index and
# the files' hashes vouch for it, and unpacked with dpkg-source (Debian's
# patches applied). The version is the newest of those, never written here.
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
    *) sed -n '2,22p' "$0" >&2; exit 1 ;;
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
    echo "$$ obexd for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-obexd
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    mkdir -p '$W/$ARCH/out' '$W/$ARCH/build' '$W/$ARCH/workspace' '$W/cache' '$W/apt/lists/partial' '$W/apt/cache/archives/partial' '$W/dl'
    # Debian's own source of bluez, with apt's checks (its signed index, then
    # the files' hashes), through an apt setup of this build's own: Debian 13
    # with its updates and security updates
    K=/usr/share/keyrings/debian-archive-keyring.gpg
    { echo \"deb-src [signed-by=\$K] http://deb.debian.org/debian trixie main\"
      echo \"deb-src [signed-by=\$K] http://deb.debian.org/debian trixie-updates main\"
      echo \"deb-src [signed-by=\$K] http://security.debian.org/debian-security trixie-security main\"; } > '$W/apt/sources.list'
    A=\"-o Dir::Etc::SourceList=$W/apt/sources.list -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists=$W/apt/lists -o Dir::Cache=$W/apt/cache\"
    apt-get \$A -qq update
    # The newest bluez of the three: ours is that + 0zirah1
    VERSION=
    for v in \$(apt-cache \$A showsrc --only-source bluez | sed -n 's/^Version: //p'); do
        if [ -z \"\$VERSION\" ] || dpkg --compare-versions \"\$v\" gt \"\$VERSION\"; then VERSION=\$v; fi
    done
    [ -n \"\$VERSION\" ] || { echo 'No bluez source in trixie or trixie-security' >&2; exit 1; }
    echo \"bluez \$VERSION: making bluez-obexd \$VERSION+0zirah1\" >&2
    DEB=bluez-obexd_\$VERSION+0zirah1_$DEBARCH.deb
    cd '$W/dl'
    [ -f bluez_\$VERSION.dsc ] || apt-get \$A -qq source --download-only bluez=\$VERSION
    rm -rf '$W/$ARCH/src'; mkdir -p '$W/$ARCH/src'
    dpkg-source -x bluez_\$VERSION.dsc '$W/$ARCH/src/bluez' > /dev/null
    cp bluez_\$VERSION.dsc '$W/$ARCH/src/bluez/zirah-source.dsc'
    echo \"\$VERSION\" > '$W/$ARCH/src/bluez/zirah-version'
    mkosi -C '$ROOT/mkosi/obexd' --architecture='$ARCH' \
        --build-sources='$W/$ARCH/src/bluez:bluez' \
        --workspace-directory='$W/$ARCH/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/$ARCH/build' --output-directory='$W/$ARCH/out' -f build
    deb=\$(find '$W/$ARCH/build' -name \"\$DEB\" | head -n 1)
    [ -n \"\$deb\" ] || { echo \"No \$DEB made\" >&2; exit 1; }
    # Only the new one stays (an older Zirah build of it would sort above or beside it)
    for old in '$OUT'/bluez-obexd_*_$DEBARCH.deb; do [ \"\$old\" = '$OUT'/\$DEB ] || rm -f \"\$old\"; done
    cp \"\$deb\" '$OUT'/\$DEB
"
ls -l "$OUT"/bluez-obexd_*_"$DEBARCH".deb
