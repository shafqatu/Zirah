#!/bin/bash
# Tests for zirah-growfs (growfs.cpp), the file-system step of growing Your
# files at start-up, on loop devices: for ext4 and btrfs (and XFS where
# mkfs.xfs is there),
#
#   - nothing is done, and nothing said, while the file system fills its device
#   - a file system made smaller than its device grows to it (Disks grew the
#     part, but its file-system step failed)
#   - after its device grew, the file system grows to it, and says so once
#   - the files on it are still there
#
# Needs root (loop devices, mounting). Only its own loop devices are touched.
# In Zirah's build VM:
#   sudo bash growfs-test.sh /path/to/zirah-growfs
set -u
TOOL=${1:?usage: growfs-test.sh ZIRAH-GROWFS}
W=$(mktemp -d /var/tmp/growfs-test.XXXXXX)
LOOP=
MiB=$((1024 * 1024))

passed=0 failed=0
ok() { echo "PASS  $*"; passed=$((passed + 1)); }
bad() { echo "FAIL  $*"; failed=$((failed + 1)); }
check() { local name=$1; shift; if "$@"; then ok "$name"; else bad "$name"; fi; }

detach() {
    mountpoint -q "$W/m" && umount "$W/m"
    [ -n "$LOOP" ] && losetup -d "$LOOP"
    LOOP=
}
cleanup() { detach; rm -rf "$W"; }
trap cleanup EXIT

size() { df -B1 --output=size "$W/m" | tail -1 | tr -d ' '; }

# KIND SMALLER MKFS...: a 400 MiB device (btrfs and XFS need 256 and 300), its
# file system made SMALLER MiB smaller first (0: as big as the device)
one() {
    local kind=$1 smaller=$2 out rc before after
    shift 2
    rm -f "$W/disk"
    truncate -s $((400 * MiB)) "$W/disk"
    LOOP=$(losetup -f --show "$W/disk") || { bad "$kind: a loop device"; return; }
    if [ "$smaller" -gt 0 ]; then
        case $kind in
            ext4) "$@" "$LOOP" $(((400 - smaller) * 1024))k ;;
            btrfs) "$@" -b $(((400 - smaller) * MiB)) "$LOOP" ;;
            xfs) "$@" -d size=$(((400 - smaller) * MiB)) "$LOOP" ;;
        esac
    else
        "$@" "$LOOP"
    fi > "$W/mkfs.log" 2>&1 || { bad "$kind: mkfs ($(tail -1 "$W/mkfs.log"))"; detach; return; }
    mkdir -p "$W/m"
    mount "$LOOP" "$W/m" || { bad "$kind: mount"; detach; return; }
    echo kept > "$W/m/file"

    before=$(size)
    out=$("$TOOL" "$W/m" 2>&1); rc=$?
    after=$(size)
    if [ "$smaller" -gt 0 ]; then
        check "$kind: made $smaller MiB smaller than its device, it grows to it" \
            test "$rc" = 0 -a "$after" -gt $((before + (smaller - 20) * MiB))
        check "$kind: and says so" grep -q "^Grew $W/m from " <<<"$out"
    else
        check "$kind: as big as its device, nothing is done or said" test "$rc" = 0 -a -z "$out" -a "$after" = "$before"
    fi

    # The device grows (as systemd-repart or Disks grows the part)
    truncate -s $((800 * MiB)) "$W/disk"
    losetup -c "$LOOP"
    before=$(size)
    out=$("$TOOL" "$W/m" 2>&1); rc=$?
    after=$(size)
    check "$kind: its device grew by 400 MiB, it grows with it" test "$rc" = 0 -a "$after" -gt $((before + 350 * MiB))
    check "$kind: and says so" grep -q "^Grew $W/m from " <<<"$out"
    out=$("$TOOL" "$W/m" 2>&1); rc=$?
    check "$kind: once grown, nothing more is done or said" test "$rc" = 0 -a -z "$out" -a "$(size)" = "$after"
    check "$kind: its files are still there" grep -qx kept "$W/m/file"
    detach
}

for smaller in 0 100; do
    one ext4 "$smaller" mkfs.ext4 -q -F
    one btrfs "$smaller" mkfs.btrfs -q -f
    if command -v mkfs.xfs > /dev/null; then one xfs "$smaller" mkfs.xfs -q -f; else echo "SKIP  xfs: no mkfs.xfs here"; fi
done

out=$("$TOOL" 2>&1); rc=$?
check "no mount point: usage, exit 2" test "$rc" = 2
out=$("$TOOL" "$W/nothing-here" 2>&1); rc=$?
check "a path that isn't there: exit 1, and why" test "$rc" = 1 -a -n "$out"
# Not a kind it grows (tmpfs): nothing to do
mkdir -p "$W/t" && mount -t tmpfs -o size=1M tmpfs "$W/t"
out=$("$TOOL" "$W/t" 2>&1); rc=$?
umount "$W/t"
check "tmpfs: nothing to do" test "$rc" = 0 -a -z "$out"

echo "$passed passed, $failed failed"
[ "$failed" = 0 ]
