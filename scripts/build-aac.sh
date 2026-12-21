#!/usr/bin/env bash
# Build AAC music for Bluetooth headphones (src/earbuds) for one architecture,
# kept in out/prebuilt/:
#   zirah-bluetooth-aac_<Debian's pipewire version>+0zirah1_<arm64|amd64>.deb
#       PipeWire's own AAC codec, the one file Debian leaves out
#   libfdk-aac2t64_<version>_<arm64|amd64>.deb
#       the AAC library it needs: Debian's own package, unchanged, from Debian's
#       "non-free" part, which the image's own package list never uses
# When Debian updates PipeWire to another upstream version the codec no longer
# installs and this has to run again. Neither goes into the image (the legal
# check, 21 Dec 2026: Fraunhofer's licence gives no patent rights): the "aac"
# add-on takes the codec from here (scripts/build-addon.sh aac, with
# mkosi/addons/aac/build.sh) and the library from Debian with apt; people pick
# it in Control Panel › Bluetooth (run this by hand, once per architecture,
# before building that add-on). The
# build runs in the build VM, in a throwaway Debian 13 root made by mkosi
# (mkosi/aac/; x86-64 emulated), never in an image.
#
# Usage: scripts/build-aac.sh ARCH    (arm64 or x86-64)
#
# Source and library are fetched in the build VM with apt (its own setup:
# trixie, trixie-updates, trixie-security), so Debian's signed index and the
# files' hashes vouch for them.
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
    *) sed -n '2,21p' "$0" >&2; exit 1 ;;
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
    echo "$$ Bluetooth AAC for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-aac
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    mkdir -p '$W/$ARCH/out' '$W/$ARCH/build' '$W/$ARCH/workspace' '$W/cache' '$W/apt/$ARCH/lists/partial' '$W/apt/cache/archives/partial' '$W/dl'
    # Debian's own PipeWire source and AAC library, with apt's checks (its
    # signed index, then the files' hashes), through an apt setup of this
    # build's own: Debian 13 with its updates and security updates
    K=/usr/share/keyrings/debian-archive-keyring.gpg
    { echo \"deb-src [signed-by=\$K] http://deb.debian.org/debian trixie main\"
      echo \"deb-src [signed-by=\$K] http://deb.debian.org/debian trixie-updates main\"
      echo \"deb-src [signed-by=\$K] http://security.debian.org/debian-security trixie-security main\"
      echo \"deb [arch=$DEBARCH signed-by=\$K] http://deb.debian.org/debian trixie non-free\"
      echo \"deb [arch=$DEBARCH signed-by=\$K] http://security.debian.org/debian-security trixie-security non-free\"; } > '$W/apt/$ARCH/sources.list'
    A=\"-o Dir::Etc::SourceList=$W/apt/$ARCH/sources.list -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists=$W/apt/$ARCH/lists -o Dir::Cache=$W/apt/cache -o APT::Architecture=$DEBARCH -o APT::Architectures=$DEBARCH\"
    apt-get \$A -qq update
    # The newest PipeWire of the three: ours is that + 0zirah1
    VERSION=
    for v in \$(apt-cache \$A showsrc --only-source pipewire | sed -n 's/^Version: //p'); do
        if [ -z \"\$VERSION\" ] || dpkg --compare-versions \"\$v\" gt \"\$VERSION\"; then VERSION=\$v; fi
    done
    [ -n \"\$VERSION\" ] || { echo 'No pipewire source in trixie or trixie-security' >&2; exit 1; }
    echo \"pipewire \$VERSION: making zirah-bluetooth-aac \$VERSION+0zirah1\" >&2
    DEB=zirah-bluetooth-aac_\$VERSION+0zirah1_$DEBARCH.deb
    cd '$W/dl'
    [ -f pipewire_\$VERSION.dsc ] || apt-get \$A -qq source --download-only pipewire=\$VERSION
    rm -f libfdk-aac2t64_*_$DEBARCH.deb
    apt-get \$A -qq download libfdk-aac2t64:$DEBARCH
    LIB=\$(find . -maxdepth 1 -name 'libfdk-aac2t64_*_$DEBARCH.deb' | head -n 1)
    [ -n \"\$LIB\" ] || { echo 'No libfdk-aac2t64 for $DEBARCH' >&2; exit 1; }
    rm -rf '$W/$ARCH/src'; mkdir -p '$W/$ARCH/src'
    dpkg-source -x pipewire_\$VERSION.dsc '$W/$ARCH/src/pipewire' > /dev/null
    cp pipewire_\$VERSION.dsc '$W/$ARCH/src/pipewire/zirah-source.dsc'
    echo \"\$VERSION\" > '$W/$ARCH/src/pipewire/zirah-version'
    mkosi -C '$ROOT/mkosi/aac' --architecture='$ARCH' \
        --build-sources='$W/$ARCH/src/pipewire:pipewire' \
        --workspace-directory='$W/$ARCH/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/$ARCH/build' --output-directory='$W/$ARCH/out' -f build
    deb=\$(find '$W/$ARCH/build' -name \"\$DEB\" | head -n 1)
    [ -n \"\$deb\" ] || { echo \"No \$DEB made\" >&2; exit 1; }
    # Only the new ones stay
    for old in '$OUT'/zirah-bluetooth-aac_*_$DEBARCH.deb; do [ \"\$old\" = '$OUT'/\$DEB ] || rm -f \"\$old\"; done
    for old in '$OUT'/libfdk-aac2t64_*_$DEBARCH.deb; do [ \"\$old\" = '$OUT'/\$(basename \"\$LIB\") ] || rm -f \"\$old\"; done
    cp \"\$deb\" '$OUT'/\$DEB
    cp \"\$LIB\" '$OUT'/
"
ls -l "$OUT"/zirah-bluetooth-aac_*_"$DEBARCH".deb "$OUT"/libfdk-aac2t64_*_"$DEBARCH".deb
