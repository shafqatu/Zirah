#!/usr/bin/env bash
# Build Delta Chat's core as its JSON-RPC program (deltachat-rpc-server, the
# engine behind Zirah Chat, src/chat) from its own source into a Debian
# package for one architecture, kept in out/prebuilt/:
#   out/prebuilt/deltachat-rpc-server_<version>-0zirah1_<arm64|amd64>.deb
# scripts/build.sh adds out/prebuilt/*.deb to Zirah's own package repository.
# The build runs in the build VM, in a throwaway Debian 13 root made by mkosi
# (mkosi/deltachat/; x86-64 emulated), never in an image.
#
# Usage: scripts/build-deltachat.sh ARCH    (arm64 or x86-64)
#
# The source is the core's release tag, checked against the SHA-256 below;
# cargo takes the crates its Cargo.lock names (--locked). A new core: change
# VERSION and SHA256 (from the tag's tarball), build both arches, and read
# the core's CHANGELOG for JSON-RPC changes Zirah Chat must follow.
#
# Environment: ZIRAH_BUILD_BY=<name> (shown to whoever waits for the build
# lock); ZIRAH_BUILD_LOCK_HELD=1 when scripts/build.sh calls it.
set -euo pipefail

VERSION=2.73.0
SHA256=d10b6ee3af03c3399b0743f02b9589aabafaaf8336ae1b576a52697dbfd15543
URL="https://github.com/chatmail/core/archive/refs/tags/v$VERSION.tar.gz"
VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

ARCH="${1:-}"
case "$ARCH" in
    arm64) DEBARCH=arm64 ;;
    x86-64) DEBARCH=amd64 ;;
    *) sed -n '2,18p' "$0" >&2; exit 1 ;;
esac
OUT="$ROOT/out/prebuilt"
DEB="deltachat-rpc-server_${VERSION}-0zirah1_${DEBARCH}.deb"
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
    echo "$$ deltachat-rpc-server $VERSION for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-deltachat
limactl shell "$VM" -- sudo bash -euo pipefail -c "
    mkdir -p '$W/$ARCH' '$W/cache'
    cd '$W'
    # The source, once, checked
    if [ ! -f 'core-$VERSION.tar.gz' ] || ! echo '$SHA256  core-$VERSION.tar.gz' | sha256sum -c --quiet; then
        rm -f 'core-$VERSION.tar.gz.part'
        curl -fsSL --proto '=https' -o 'core-$VERSION.tar.gz.part' '$URL'
        echo '$SHA256  core-$VERSION.tar.gz.part' | sha256sum -c --quiet || { echo 'Delta Chat core source: wrong checksum' >&2; exit 1; }
        mv 'core-$VERSION.tar.gz.part' 'core-$VERSION.tar.gz'
    fi
    rm -rf '$W/$ARCH/src' '$W/$ARCH/out'
    mkdir -p '$W/$ARCH/src' '$W/$ARCH/out' '$W/$ARCH/build' '$W/$ARCH/workspace'
    tar -xzf 'core-$VERSION.tar.gz' -C '$W/$ARCH/src' --strip-components=1
    mkosi -C '$ROOT/mkosi/deltachat' --architecture='$ARCH' \
        --build-sources='$W/$ARCH/src:core,$ROOT/scripts/notices:notices' \
        --workspace-directory='$W/$ARCH/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/$ARCH/build' --output-directory='$W/$ARCH/out' -f build
    # The build script leaves the package in its build folder (mkosi names
    # a folder in it after the distribution and architecture)
    deb=\$(find '$W/$ARCH/build' -name '$DEB' -newer '$W/$ARCH/src' | head -n 1)
    [ -n \"\$deb\" ] || { echo 'No $DEB made' >&2; exit 1; }
    cp \"\$deb\" '$OUT/$DEB'
"
ls -l "$OUT/$DEB"
