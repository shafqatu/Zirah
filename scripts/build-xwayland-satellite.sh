#!/usr/bin/env bash
# Build xwayland-satellite (a rootless X server for apps that only draw with
# X11, run inside Linux boxes that ask for it: Lockers' "Apps that need
# X11", src/lockers/zirah-box-x11) from its own source into a Debian
# package for one architecture, kept in out/prebuilt/:
#   out/prebuilt/zirah-xwayland-satellite_<version>-0zirah3_<arm64|amd64>.deb
# scripts/build.sh adds it to Zirah's own package repository and the image
# when it's there; without it the image builds as before and Lockers says
# the X11 switch isn't available in this copy of Zirah.
# The build runs in the build VM, in a throwaway Debian 13 root made by mkosi
# (mkosi/xwayland-satellite/), never in an image, with Debian 13's rustc 1.85
# (xwayland-satellite's rust-version). arm64 builds natively in the build VM;
# x86-64 would build in an emulated root (slow: run it by hand, overnight).
#
# The package holds the program twice (since 0zirah2, 13 Dec 2026): built on
# Debian 13 (/usr/libexec/zirah/xwayland-satellite, for boxes with glibc 2.39
# or newer) and built on Rocky Linux 9 (xwayland-satellite-el9, for boxes with
# glibc 2.34 to 2.38: Rocky, Alma and RHEL 9). The Debian build needs 2.39 only
# for two functions Rust's standard library takes from glibc there. The Rocky
# build runs first, with bubblewrap in a root unpacked from Rocky's own
# container image (pinned below, checked against its SHA-256), with Rocky's
# Rust and libxcb from Rocky's signed repositories
# (mkosi/xwayland-satellite/el9-build.sh); the root is kept for next time.
#
# Both builds take Zirah's own patches (mkosi/xwayland-satellite/patches, in
# the order of their names; each says what it's for; since 0zirah3, 18 Dec
# 2026). One that doesn't apply cleanly stops the build.
#
# Usage: scripts/build-xwayland-satellite.sh ARCH    (arm64 or x86-64)
#
# The source is the release tag's tarball (the tag is SSH-signed by its
# author; GitHub shows it verified), checked against the SHA-256 below; the
# crates are fetched by `cargo vendor` and checked against Cargo.lock's
# checksums, then the build is --locked --offline. A new version: change
# VERSION, COMMIT and SHA256 (from the tag's tarball) and check the crates'
# licences in the package's crates.txt.
#
# Environment: ZIRAH_BUILD_BY=<name> (shown to whoever waits for the build
# lock); ZIRAH_BUILD_LOCK_HELD=1 when scripts/build.sh calls it.
set -euo pipefail

VERSION=0.8.3
# The commit the signed tag v0.8.3 points at, for the record
COMMIT=b83eab900644e4c7c77982ce3d44cb490f0c5e1d
SHA256=8b32873d7d740143ce9efa3cfb43c17d0176b89d2e8ffaa497db709f154fc478
URL="https://github.com/Supreeeme/xwayland-satellite/archive/refs/tags/v$VERSION.tar.gz"
# The Debian package's revision (mkosi/xwayland-satellite/mkosi.build.chroot
# says the same)
REV=0zirah3
# Rocky Linux 9's container image (Rocky's CHECKSUM files give these)
ROCKY=9.9-20261112.0
ROCKY_URL="https://dl.rockylinux.org/pub/rocky/9/images"
ROCKY_SHA_aarch64=db077e440c8808e4f94a500d96490758c0112fb79eec53f17f1669e61a38a1b2
ROCKY_SHA_x86_64=ff6bfc89dfbaf123cfcfd063f60ecd6b961d98d60e65e349fd2be44e6249369b
VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

ARCH="${1:-}"
case "$ARCH" in
    arm64) DEBARCH=arm64; RARCH=aarch64 ;;
    x86-64) DEBARCH=amd64; RARCH=x86_64 ;;
    *) sed -n '2,32p' "$0" >&2; exit 1 ;;
esac
OUT="$ROOT/out/prebuilt"
DEB="zirah-xwayland-satellite_${VERSION}-${REV}_${DEBARCH}.deb"
OCI="Rocky-9-Container-Base-$ROCKY.$RARCH.oci.tar.xz"
RSHA_VAR="ROCKY_SHA_$RARCH"
RSHA="${!RSHA_VAR}"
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
    echo "$$ xwayland-satellite $VERSION for $ARCH, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
    while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
        [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
        waited=yes
        sleep 30
    done
fi

W=/var/tmp/ferrix-xwayland-satellite
MKARCH=$([ "$ARCH" = x86-64 ] && echo "--architecture=x86-64" || true)
# At nice 19, behind the sessions' compiles (nice 10): an x86-64 build runs
# for hours. The nice goes here, in the VM: one on the Mac doesn't reach it.
limactl shell "$VM" -- sudo nice -n 19 bash -euo pipefail -c "
    mkdir -p '$W/build' '$W/cache' '$W/out' '$W/workspace'
    cd '$W'
    # The source, once, checked
    if [ ! -f 'xws-$VERSION.tar.gz' ] || ! echo '$SHA256  xws-$VERSION.tar.gz' | sha256sum -c --quiet; then
        rm -f 'xws-$VERSION.tar.gz.part'
        curl -fsSL --proto '=https' -o 'xws-$VERSION.tar.gz.part' '$URL'
        echo '$SHA256  xws-$VERSION.tar.gz.part' | sha256sum -c --quiet || { echo 'xwayland-satellite source: wrong checksum' >&2; exit 1; }
        mv 'xws-$VERSION.tar.gz.part' 'xws-$VERSION.tar.gz'
    fi
    rm -rf '$W/src'
    mkdir -p '$W/src'
    tar -xzf 'xws-$VERSION.tar.gz' -C '$W/src' --strip-components=1
    patched() { for p in '$ROOT/mkosi/xwayland-satellite/patches/'*.patch; do patch -d "\$1" -p1 --no-backup-if-mismatch -F0 < "\$p"; done; }
    patched '$W/src'
    touch '$W/src/.unpacked'

    # The copy for boxes with glibc 2.34 to 2.38, built in Rocky Linux 9
    E='$W/el9'
    mkdir -p \"\$E\"
    if [ ! -f \"\$E/$OCI\" ] || ! echo '$RSHA  '\"\$E/$OCI\" | sha256sum -c --quiet; then
        rm -f \"\$E/$OCI.part\"
        curl -fsSL --proto '=https' --retry 5 -o \"\$E/$OCI.part\" '$ROCKY_URL/$RARCH/$OCI'
        echo '$RSHA  '\"\$E/$OCI.part\" | sha256sum -c --quiet || { echo 'Rocky Linux 9 image: wrong checksum' >&2; exit 1; }
        mv \"\$E/$OCI.part\" \"\$E/$OCI\"
    fi
    R=\"\$E/root-$ARCH\"
    if [ \"\$(cat \"\$R/.zirah-from\" 2>/dev/null)\" != '$OCI' ]; then
        rm -rf --one-file-system \"\$R\" \"\$E/oci-$ARCH\"
        mkdir -p \"\$R\" \"\$E/oci-$ARCH\"
        tar -xJf \"\$E/$OCI\" -C \"\$E/oci-$ARCH\"
        # Its one layer, by its manifest
        layer=\$(python3 -c 'import json, sys
d = sys.argv[1]
m = json.load(open(d + \"/index.json\"))[\"manifests\"][0][\"digest\"].split(\":\")[1]
layers = json.load(open(d + \"/blobs/sha256/\" + m))[\"layers\"]
assert len(layers) == 1
print(d + \"/blobs/sha256/\" + layers[0][\"digest\"].split(\":\")[1])' \"\$E/oci-$ARCH\")
        tar -xf \"\$layer\" -C \"\$R\" --numeric-owner
        rm -rf \"\$E/oci-$ARCH\"
        echo '$OCI' > \"\$R/.zirah-from\"
    fi
    B=\"\$E/build-$ARCH\"
    rm -rf \"\$B/xws\" \"\$B/out\"
    mkdir -p \"\$B/xws\" \"\$B/out\"
    tar -xzf 'xws-$VERSION.tar.gz' -C \"\$B/xws\" --strip-components=1
    patched \"\$B/xws\"
    install -m 0755 '$ROOT/mkosi/xwayland-satellite/el9-build.sh' \"\$B/el9-build.sh\"
    bwrap --bind \"\$R\" / --bind \"\$B\" /build --proc /proc --dev /dev \
        --ro-bind /etc/resolv.conf /etc/resolv.conf --tmpfs /tmp --unshare-pid --die-with-parent \
        --setenv JOBS 2 /bin/bash /build/el9-build.sh
    [ -x \"\$B/out/xwayland-satellite-el9\" ] || { echo 'No Rocky Linux 9 build made' >&2; exit 1; }

    # An image build may have started during the Rocky build (it takes hours
    # for x86-64): one mkosi at a time in the VM
    while pgrep -x mkosi > /dev/null; do sleep 30; done

    mkosi -C '$ROOT/mkosi/xwayland-satellite' $MKARCH \
        --build-sources='$W/src:xws,$ROOT/mkosi/xwayland-satellite:zirah,$W/el9/build-$ARCH/out:el9' \
        --workspace-directory='$W/workspace' --cache-directory='$W/cache' \
        --build-directory='$W/build' --output-directory='$W/out' -f build
    deb=\$(find '$W/build' -name '$DEB' -newer '$W/src/.unpacked' | head -n 1)
    [ -n \"\$deb\" ] || { echo 'No $DEB made' >&2; exit 1; }
    cp \"\$deb\" '$OUT/$DEB'
"
# Older revisions of it for this architecture go (the image takes what's here)
for old in "$OUT"/zirah-xwayland-satellite_*_"$DEBARCH".deb; do
    [ "$old" = "$OUT/$DEB" ] || rm -f "$old"
done
ls -l "$OUT/$DEB"
