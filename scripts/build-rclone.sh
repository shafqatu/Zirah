#!/usr/bin/env bash
# Build rclone (the engine behind cloud drives in Files, src/clouds) from its
# own source into a Debian package for one architecture, kept in out/prebuilt/:
#   out/prebuilt/zirah-rclone_<version>-0zirah1_<arm64|amd64>.deb
# scripts/build.sh adds out/prebuilt/*.deb to Zirah's own package repository
# and runs this first when the package for its architecture is missing (if
# that fails, the image is built without cloud drives).
# The build runs in the build VM, in a throwaway Debian 13 root made by mkosi
# (mkosi/rclone/), never in an image. Go cross-compiles, so both
# architectures build natively in the (arm64) build VM.
#
# Usage: scripts/build-rclone.sh ARCH    (arm64 or x86-64)
#
# The source is rclone's release tag, checked against the SHA-256 below; Go
# takes the modules its go.mod names, checked against go.sum. A new rclone:
# change VERSION and SHA256 (from the tag's tarball), build both arches.
# The test-only made-up Nextcloud (mkosi/rclone/zirah-fakecloud.go) is left
# in the VM at /var/tmp/ferrix-rclone/out/zirah-fakecloud-<arch>.
#
# Environment: ZIRAH_BUILD_BY=<name> (shown to whoever waits for the build
# lock); ZIRAH_BUILD_LOCK_HELD=1 when scripts/build.sh calls it.
set -euo pipefail

VERSION=1.76.0
SHA256=8cb7e5d576fe9a3aef8b1a0785e2ffc6c1953f8ed109f42000b0b86718f6628b
URL="https://github.com/rclone/rclone/archive/refs/tags/v$VERSION.tar.gz"
VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

ARCH="${1:-}"
case "$ARCH" in
    arm64) DEBARCH=arm64 ;;
    x86-64) DEBARCH=amd64 ;;
    *) sed -n '2,22p' "$0" >&2; exit 1 ;;
esac
OUT="$ROOT/out/prebuilt"
DEB="zirah-rclone_${VERSION}-0zirah1_${DEBARCH}.deb"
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
    echo "$$ rclone $VERSION for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-rclone
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    mkdir -p '$W/build' '$W/cache' '$W/out' '$W/workspace'
    cd '$W'
    # The source, once, checked
    if [ ! -f 'rclone-$VERSION.tar.gz' ] || ! echo '$SHA256  rclone-$VERSION.tar.gz' | sha256sum -c --quiet; then
        rm -f 'rclone-$VERSION.tar.gz.part'
        curl -fsSL --proto '=https' -o 'rclone-$VERSION.tar.gz.part' '$URL'
        echo '$SHA256  rclone-$VERSION.tar.gz.part' | sha256sum -c --quiet || { echo 'rclone source: wrong checksum' >&2; exit 1; }
        mv 'rclone-$VERSION.tar.gz.part' 'rclone-$VERSION.tar.gz'
    fi
    rm -rf '$W/src'
    mkdir -p '$W/src'
    tar -xzf 'rclone-$VERSION.tar.gz' -C '$W/src' --strip-components=1
    touch '$W/src/.unpacked'
    mkosi -C '$ROOT/mkosi/rclone' \
        --build-sources='$W/src:rclone,$ROOT/mkosi/rclone:zirah,$ROOT/scripts/notices:notices' \
        --environment=ZIRAH_GOARCH='$DEBARCH' \
        --workspace-directory='$W/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/build' --output-directory='$W/out' -f build
    # The build script leaves the package in its build folder (mkosi names
    # a folder in it after the distribution and architecture)
    deb=\$(find '$W/build' -name '$DEB' -newer '$W/src/.unpacked' | head -n 1)
    [ -n \"\$deb\" ] || { echo 'No $DEB made' >&2; exit 1; }
    cp \"\$deb\" '$OUT/$DEB'
    srv=\$(find '$W/build' -name 'zirah-fakecloud-$DEBARCH' -path '*/deb/*' -newer '$W/src/.unpacked' | head -n 1)
    [ -z \"\$srv\" ] || cp \"\$srv\" '$W/out/'
"
ls -l "$OUT/$DEB"
