#!/usr/bin/env bash
# Build Zirah's Windows apps runtime (Wine; on arm64 also Hangover's FEX and
# Box64 translators; Wine Mono, Wine Gecko, Debian's DXVK on x86-64) into
#   out/prebuilt/zirah-windows-runtime_<version>-0zirah1_<arm64|amd64>.deb
# scripts/build.sh puts it in the image when it's there (src/windows needs it
# to run anything; without it, opening a Windows program says it isn't
# available in this copy of Zirah).
#
# Usage: scripts/build-wine.sh ARCH [prepare|build|package|all|status|log]
#   ARCH     arm64 or x86-64
#   prepare  make the compile root and fetch the sources (mostly downloads)
#   build    compile (hours the first time, at two jobs; minutes after a patch)
#   package  make the .deb and copy it to out/prebuilt/
#   all      the three in a row (default)
#   status   what the last run did; log: its last 40 lines
#
# It runs inside the build VM as a detached process (nice 19, idle I/O; its
# pid in /var/tmp/ferrix-wine/ARCH/PID) and pauses itself while an image
# build runs, so it doesn't take the image-build lock; this command returns
# at once. (Not a systemd-run unit: the VM's systemd can't make cgroups for
# new units since 11 Dec, "Failed to create cgroup /system.slice/...".) Wait for
# /var/tmp/ferrix-wine/ARCH/DONE (or FAILED) in the VM. Versions, sources and
# checksums: mkosi/wine/sources.sh. Zirah's changes to Wine:
# mkosi/wine/patches/*.patch (applied in order, to both architectures).
set -euo pipefail
VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ARCH="${1:-}"; WHAT="${2:-all}"
case "$ARCH" in arm64|x86-64) ;; *) sed -n '2,23p' "$0" >&2; exit 1 ;; esac
A=/var/tmp/ferrix-wine/$ARCH
running() { limactl shell "$VM" -- timeout 20 bash -c "p=\$(cat $A/PID 2>/dev/null) && [ -n \"\$p\" ] && sudo kill -0 \$p 2>/dev/null"; }
case "$WHAT" in
    status)
        if running; then echo running; else echo "not running"; fi
        limactl shell "$VM" -- timeout 20 bash -c "cat $A/DONE $A/FAILED 2>/dev/null || true; grep -E '^(---|===|FAILED|first-use)' $A/build.log 2>/dev/null | tail -n 8"
        exit 0 ;;
    log)
        limactl shell "$VM" -- timeout 20 tail -n 40 "$A/build.log"; exit 0 ;;
    prepare|build|package|all) ;;
    *) sed -n '2,23p' "$0" >&2; exit 1 ;;
esac
if running; then
    echo "The $ARCH build is already running (scripts/build-wine.sh $ARCH status)" >&2; exit 1
fi
limactl shell "$VM" -- timeout 30 bash -c "cd / && sudo mkdir -p $A && sudo setsid -f nice -n 19 ionice -c 3 \
    /bin/bash '$ROOT/mkosi/wine/vm-build.sh' '$ARCH' '$ROOT' '$WHAT' < /dev/null > /dev/null 2>&1"
echo "Started the $ARCH runtime build ($WHAT) in $VM. Progress: scripts/build-wine.sh $ARCH status | log"
