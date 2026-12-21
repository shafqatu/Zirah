#!/bin/bash
# Builds Zirah's Windows apps runtime (Wine, and on arm64 Hangover's FEX and
# Box64) for one architecture, inside the build VM, as root. Started by
# scripts/build-wine.sh as a detached process (nice 19, idle I/O); never run
# it by hand on the Mac.
#
#   vm-build.sh ARCH REPO [prepare|build|package|all]
#
# Work folder: /var/tmp/ferrix-wine/ARCH (kept between runs: the second build
# after a patch recompiles only what the patch touched). Downloads are shared
# in /var/tmp/ferrix-wine/dl. The finished package goes to
# REPO/out/prebuilt/zirah-windows-runtime_<version>_<arm64|amd64>.deb.
#
# The compile runs in a throwaway Debian 13 root made by mmdebstrap (on
# x86-64: arm64 plus amd64's development files, cross-compiled; Wine's
# Windows half is made by llvm-mingw either way), two jobs, and is paused
# (SIGSTOP) while an image build (mkosi) runs, so it never slows one down.
set -Eeuo pipefail
ARCH="$1"; REPO="$2"; WHAT="${3:-all}"
HERE="$REPO/mkosi/wine"
. "$HERE/sources.sh"
W=/var/tmp/ferrix-wine
A="$W/$ARCH"
mkdir -p "$W/dl" "$A"
exec >> "$A/build.log" 2>&1
rm -f "$A/DONE" "$A/FAILED"
echo $$ > "$A/PID"
trap 'echo "FAILED at line $LINENO (stage ${STAGE:-?})"; echo "${STAGE:-?} line $LINENO" > "$A/FAILED"; rm -f "$A/PID"' ERR
echo "=== $(date '+%F %T') vm-build.sh $ARCH $WHAT"

case "$ARCH" in
    arm64) DEBARCH=arm64 ;;
    x86-64) DEBARCH=amd64 ;;
    *) echo "unknown arch $ARCH"; exit 2 ;;
esac

# fetch URL SHA256 FILE: download once, check, or take the checksum (first use)
fetch() {
    local url="$1" sum="$2" f="$W/dl/$3" lk
    # Both arches share the downloads: one at a time per file
    exec {lk}>"$f.lock"
    flock "$lk"
    if [ -f "$f" ] && { [ -z "$sum" ] || echo "$sum  $f" | sha256sum -c --quiet; }; then
        :
    else
        rm -f "$f.part"
        curl -fsSL --retry 3 --proto '=https' -o "$f.part" "$url"
        if [ -n "$sum" ]; then
            echo "$sum  $f.part" | sha256sum -c --quiet || { echo "wrong checksum: $url"; return 1; }
        fi
        mv "$f.part" "$f"
    fi
    if [ -z "$sum" ]; then
        echo "first-use checksum: $3 $(sha256sum "$f" | cut -d' ' -f1)" | tee -a "$A/first-use-checksums.txt"
    fi
    exec {lk}>&-
}

# git_at DIR REPO COMMIT: exactly that commit (and its submodules), shallow
git_at() {
    local dir="$1" repo="$2" commit="$3"
    if [ -d "$dir/.git" ] && [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" = "$commit" ]; then
        git -C "$dir" reset -q --hard
        git -C "$dir" clean -q -fdx
        return 0
    fi
    rm -rf "$dir"; mkdir -p "$dir"
    git -C "$dir" init -q
    git -C "$dir" remote add origin "$repo"
    git -C "$dir" fetch -q --depth 1 origin "$commit"
    git -C "$dir" checkout -q FETCH_HEAD
    [ "$(git -C "$dir" rev-parse HEAD)" = "$commit" ] || { echo "$repo: not $commit"; return 1; }
    if [ -f "$dir/.gitmodules" ]; then
        git -C "$dir" submodule -q update --init --recursive --depth 1 || \
            git -C "$dir" submodule -q update --init --recursive
    fi
}

# What the compile root holds
DEVLIBS="libfreetype-dev libfontconfig-dev libgnutls28-dev libpulse-dev libasound2-dev
 libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libwayland-dev libxkbcommon-dev
 libxkbregistry-dev libvulkan-dev libegl-dev libgl-dev libudev-dev libusb-1.0-0-dev
 libdbus-1-dev libcups2-dev libv4l-dev libsdl2-dev libkrb5-dev libunwind-dev
 libpcsclite-dev libx11-dev libxext-dev libxrender-dev libxrandr-dev libxi-dev
 libxcursor-dev libxinerama-dev libxcomposite-dev libxfixes-dev libxxf86vm-dev
 libxshmfence-dev libavcodec-dev libavformat-dev libavutil-dev libswresample-dev"
TOOLS="build-essential gcc g++ flex bison gettext pkgconf python3 perl git ca-certificates
 curl xz-utils cmake ninja-build make libwayland-bin dpkg-dev file patch autoconf"

make_root() {
    STAGE=root
    [ -f "$A/root/.zirah-root-ok" ] && return 0
    rm -rf "$A/root"
    local inc arches=arm64
    if [ "$ARCH" = arm64 ]; then
        inc="$TOOLS $DEVLIBS"
    else
        arches=arm64,amd64
        # the compiler for Linux x86-64 and amd64's development files
        # (and FreeType for this computer: Wine's own build tools make its bitmap fonts with it)
        inc="$TOOLS libfreetype-dev crossbuild-essential-amd64 $(for p in $DEVLIBS; do printf '%s:amd64 ' "$p"; done)"
    fi
    mmdebstrap --variant=apt --architectures="$arches" --components=main \
        --include="$(echo $inc | tr ' ' ',')" \
        --aptopt='APT::Install-Recommends "false"' \
        trixie "$A/root" \
        "deb https://deb.debian.org/debian trixie main" \
        "deb https://deb.debian.org/debian trixie-updates main" \
        "deb https://deb.debian.org/debian-security trixie-security main"
    touch "$A/root/.zirah-root-ok"
}

get_sources() {
    STAGE=sources
    mkdir -p "$A/src"
    fetch "$LLVM_MINGW_URL" "$LLVM_MINGW_SHA256" "$LLVM_MINGW_NAME.tar.xz"
    if [ ! -x "$A/root/opt/llvm-mingw/bin/clang" ]; then
        rm -rf "$A/root/opt/llvm-mingw"; mkdir -p "$A/root/opt/llvm-mingw"
        tar -xJf "$W/dl/$LLVM_MINGW_NAME.tar.xz" -C "$A/root/opt/llvm-mingw" --strip-components=1
    fi
    if [ "$ARCH" = arm64 ]; then
        fetch "$BYLAWS_MINGW_URL" "$BYLAWS_MINGW_SHA256" "$BYLAWS_MINGW_NAME.tar.xz"
        if [ ! -x "$A/root/opt/bylaws-mingw/bin/clang" ]; then
            rm -rf "$A/root/opt/bylaws-mingw"; mkdir -p "$A/root/opt/bylaws-mingw"
            tar -xJf "$W/dl/$BYLAWS_MINGW_NAME.tar.xz" -C "$A/root/opt/bylaws-mingw" --strip-components=1
        fi
        git_at "$A/src/wine" "$HANGOVER_WINE_REPO" "$HANGOVER_WINE_COMMIT"
        git_at "$A/src/fex" "$FEX_REPO" "$FEX_COMMIT"
        git_at "$A/src/box64" "$BOX64_REPO" "$BOX64_COMMIT"
        fetch "$MONO_ARM64_URL" "$MONO_ARM64_SHA256" "wine-mono-$MONO_VERSION-arm64.tar.xz"
    else
        fetch "$WINE_URL" "$WINE_SHA256" "wine-$WINE_VERSION.tar.xz"
        # a fresh tree each time, so the patches apply to Wine as released
        # (unchanged files keep the tarball's times: make rebuilds only what
        # a patch touched)
        rm -rf "$A/src/wine"; mkdir -p "$A/src/wine"
        tar -xJf "$W/dl/wine-$WINE_VERSION.tar.xz" -C "$A/src/wine" --strip-components=1
        fetch "$MONO_X86_URL" "$MONO_X86_SHA256" "wine-mono-$MONO_VERSION-x86.tar.xz"
    fi
    # Gecko has no ARM build: on arm64 the 32- and 64-bit x86 ones run translated
    fetch "$GECKO_X86_URL" "$GECKO_X86_SHA256" "wine-gecko-$GECKO_VERSION-x86.tar.xz"
    fetch "$GECKO_X86_64_URL" "$GECKO_X86_64_SHA256" "wine-gecko-$GECKO_VERSION-x86_64.tar.xz"

    # Zirah's changes to Wine
    STAGE=patches
    local p
    for p in "$HERE"/patches/*.patch; do
        [ -e "$p" ] || continue
        echo "patch: $(basename "$p")"
        patch -d "$A/src/wine" -p1 --forward --no-backup-if-mismatch < "$p"
    done
    # Patches that touch Wine's generated files' sources need them made again
    # (configure and the Makefile list): only when a patch says so
    if grep -q '^+++ [^ ]*/configure\.ac' "$HERE"/patches/*.patch 2>/dev/null; then
        echo "a patch changes configure.ac: autoreconf"
        chroot_run "cd /work/src/wine && autoreconf -f"
    fi
}

# chroot_run CMD: in the compile root, with the work folders bound in, in a
# session of its own (so the mkosi watcher can pause the whole compile)
chroot_run() {
    mkdir -p "$A/build" "$A/dest" "$A/out"
    setsid --wait unshare --mount --propagation private bash -c '
        set -e
        R="$1"; A="$2"; HERE="$3"
        mkdir -p "$R/work/src" "$R/work/build" "$R/work/dest" "$R/work/out" "$R/work/zirah" "$R/work/dl"
        mount --rbind /dev "$R/dev"
        mount -t proc proc "$R/proc"
        mount --bind "$A/src" "$R/work/src"
        mount --bind "$A/build" "$R/work/build"
        mount --bind "$A/dest" "$R/work/dest"
        mount --bind "$A/out" "$R/work/out"
        mount --bind -o ro "$HERE" "$R/work/zirah"
        mount --bind -o ro "$(dirname "$A")/dl" "$R/work/dl"
        cp /etc/resolv.conf "$R/etc/resolv.conf" 2>/dev/null || true
        shift 3
        exec nice -n 19 chroot "$R" /usr/bin/env -i PATH=/usr/local/bin:/usr/bin:/bin HOME=/root \
            LANG=C.UTF-8 TERM=dumb bash -c "$*"
    ' _ "$A/root" "$A" "$HERE" "$@"
}

# Pause the compile while an image build runs (it needs the memory and CPU)
watch_mkosi() {
    local paused=no
    while sleep 20; do
        local sids
        sids=$(ps -eo sid=,args= | awk '/build-in-root\.sh/ && !/awk/ {print $1}' | sort -u)
        [ -n "$sids" ] || continue
        if pgrep -x mkosi > /dev/null; then
            if [ "$paused" = no ]; then
                for s in $sids; do pkill -STOP -s "$s" || true; done
                echo "$(date '+%T') paused: an image build is running"; paused=yes
            fi
        elif [ "$paused" = yes ]; then
            for s in $sids; do pkill -CONT -s "$s" || true; done
            echo "$(date '+%T') going on"; paused=no
        fi
    done
}

compile() {
    STAGE=compile
    watch_mkosi & local watcher=$!
    trap 'kill $watcher 2>/dev/null || true' RETURN
    # a failed compile returns here too (set -e would leave the watcher running)
    chroot_run "bash /work/zirah/build-in-root.sh $ARCH" || return
}

package() {
    STAGE=package
    chroot_run "bash /work/zirah/package.sh $ARCH"
    local deb
    deb=$(ls -t "$A/out/${PKG}_${PKG_VERSION}_${DEBARCH}.deb")
    mkdir -p "$REPO/out/prebuilt"
    cp "$deb" "$REPO/out/prebuilt/"
    echo "made $REPO/out/prebuilt/$(basename "$deb") ($(du -h "$deb" | cut -f1))"
}

case "$WHAT" in
    prepare) make_root; get_sources ;;
    build) compile ;;
    package) package ;;
    all) make_root; get_sources; compile; package ;;
    *) echo "unknown stage $WHAT"; exit 2 ;;
esac
STAGE=done
echo "=== $(date '+%F %T') $WHAT done"
echo "$WHAT $(date '+%F %T')" > "$A/DONE"
rm -f "$A/PID"
