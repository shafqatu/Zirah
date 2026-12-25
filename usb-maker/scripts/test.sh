#!/usr/bin/env bash
# Tests Zirah USB Maker without touching any real disk:
#   1. the engine's unit tests;
#   2. the command line writes an image to a test file and reads it back;
#   3. (macOS) the same through a disk image attached as a device (hdiutil),
#      so the raw-device path, unmounting and ejecting run too;
#   4. the window goes through the whole flow by itself and writes the test file;
#   5. a .zst split into parts as a release carries it (scripts/image-pack.py):
#      checked, joined and written; refused with a part missing (nothing
#      written); and written by the window.
#
#   scripts/test.sh [IMAGE]
# IMAGE defaults to the newest out/x86-64-hardware/*.raw in the Zirah repo,
# else a small made-up image. Scratch files go in $TMPDIR (removed afterwards).
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(cd .. && pwd)"

IMG="${1:-$(ls -t "$ROOT"/out/x86-64-hardware/*.raw 2>/dev/null | head -1 || true)}"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/zirah-usb-test.XXXXXX")"
DEV=""
cleanup() {
  [ -n "$DEV" ] && hdiutil detach "/dev/$DEV" -force >/dev/null 2>&1 || true
  rm -rf "$WORK"
}
trap cleanup EXIT
sha() { if command -v sha256sum >/dev/null; then sha256sum; else shasum -a 256; fi | cut -c1-64; }
# Whether the first bytes of $2 are exactly the image $1, checked separately from the app.
same() { [ "$(head -c "$SIZE" "$2" | sha)" = "$IMG_SHA" ]; }

echo "== 1. Unit tests"
cargo test -p zirah-usb-core --quiet

echo "== Building"
cargo build -p zirah-usb-maker --quiet
BIN=target/debug/zirah-usb-maker

if [ -z "$IMG" ]; then
  echo "No Zirah image found; making a small test image."
  IMG="$WORK/test.raw"
  # 64 MiB of varied bytes is enough to exercise several 4 MiB chunks.
  head -c $((64 << 20)) /dev/urandom > "$IMG"
fi
SIZE=$(wc -c < "$IMG" | tr -d ' ')
IMG_SHA=$(sha < "$IMG")
echo "Image: $IMG ($SIZE bytes, SHA-256 $IMG_SHA)"
INFO=$("$BIN" inspect "$IMG") || { echo "The image is incomplete or unreadable; build it again first." >&2; exit 1; }
# The least a stick must hold: the image, and for a sealed Zirah the data
# partition its first start makes too.
NEED=$(printf '%s\n' "$INFO" | sed -n 's/^  "stickNeed": \([0-9]*\).*/\1/p')
echo "A stick needs $NEED bytes for it."

echo "== 2. Command line, to a test file"
TARGET="$WORK/stick.img"
# A sparse 'stick' 1 GiB bigger than a stick needs, so the old-backup-GPT clearing runs too.
dd if=/dev/zero of="$TARGET" bs=1 count=0 seek=$((NEED + (1 << 30))) 2>/dev/null
ZIRAH_USB_TEST_TARGET="$TARGET" "$BIN" write "$IMG" test
same "$IMG" "$TARGET" && echo "Checked separately: the test file holds the image."
if [ "$NEED" -gt "$SIZE" ]; then
  # A sealed Zirah: a stick that holds the image but not its data is refused.
  SMALL="$WORK/small.img"
  dd if=/dev/zero of="$SMALL" bs=1 count=0 seek=$((NEED - (1 << 20))) 2>/dev/null
  if ZIRAH_USB_TEST_TARGET="$SMALL" "$BIN" write "$IMG" test 2> "$WORK/small.txt"; then
    echo "A stick too small for Zirah was written to." >&2; exit 1
  fi
  grep -q "too small for Zirah" "$WORK/small.txt" || { cat "$WORK/small.txt" >&2; exit 1; }
  echo "Refused a stick 1 MiB short: $(head -1 "$WORK/small.txt")"
  rm -f "$SMALL"
fi

if [ "$(uname -s)" = Darwin ]; then
  echo "== 3. Command line, to a disk image attached as a device"
  DISKIMG="$WORK/device.img"
  dd if=/dev/zero of="$DISKIMG" bs=1 count=0 seek=$((NEED + (64 << 20))) 2>/dev/null
  DEV=$(hdiutil attach -nomount -imagekey diskimage-class=CRawDiskImage "$DISKIMG" 2>/dev/null | awk 'NR==1{sub("/dev/","",$1); print $1}')
  OWNER=$(stat -f %Su "/dev/r$DEV")
  echo "Attached as /dev/$DEV (owner: $OWNER)"
  ZIRAH_USB_ALLOW_DISK_IMAGES=1 "$BIN" list
  if [ "$OWNER" = "$(id -un)" ]; then
    ZIRAH_USB_ALLOW_DISK_IMAGES=1 "$BIN" write "$IMG" "$DEV" --confirm "$DEV"
    hdiutil detach "/dev/$DEV" -force >/dev/null 2>&1 || true
    DEV=""
    same "$IMG" "$DISKIMG" && echo "Checked separately: the disk image holds the image."
  else
    # Writing it would bring up the administrator prompt; a test shouldn't.
    echo "Skipped: /dev/r$DEV isn't yours, so writing it would ask for an administrator's password."
  fi
fi

echo "== 4. The window, by itself"
rm -f "$TARGET"; dd if=/dev/zero of="$TARGET" bs=1 count=0 seek=$((NEED + (1 << 30))) 2>/dev/null
ZIRAH_USB_TEST_TARGET="$TARGET" ZIRAH_USB_AUTOTEST_IMAGE="$IMG" "${APP_BIN:-$BIN}"
same "$IMG" "$TARGET" && echo "Checked separately: the window wrote the image to the test file."
echo "== 5. A .zst split into parts, as a release carries it"
REL="$WORK/release"; mkdir -p "$REL"
SPLIT="$WORK/split.raw"; SPLIT_SIZE=$((96 << 20))
head -c "$SPLIT_SIZE" /dev/urandom > "$SPLIT"
SPLIT_SHA=$(sha < "$SPLIT")
# Small limits so 96 MiB makes several parts (real releases: 1 GiB parts over 2 GB).
export ZIRAH_IMAGE_PACK_TEST_LIMIT=50000000 ZIRAH_IMAGE_PACK_TEST_PART=$((32 << 20))
python3 -I "$ROOT/scripts/image-pack.py" pack "$SPLIT" "$REL" 0.0.1 x86-64 "$(date +%s)" >/dev/null
python3 -I "$ROOT/scripts/image-pack.py" check "$REL" >/dev/null
unset ZIRAH_IMAGE_PACK_TEST_LIMIT ZIRAH_IMAGE_PACK_TEST_PART
PARTS=( "$REL"/zirah_0.0.1_x86-64.raw.zst.[0-9][0-9][0-9] )
[ "${#PARTS[@]}" -ge 3 ] || { echo "Expected 3 or more parts, got ${#PARTS[@]}" >&2; exit 1; }
LAST="${PARTS[${#PARTS[@]}-1]}"
JSON="$REL/zirah_0.0.1_x86-64.json"
fresh() { rm -f "$TARGET"; dd if=/dev/zero of="$TARGET" bs=1 count=0 seek=$((SPLIT_SIZE + (64 << 20))) 2>/dev/null; }
split_same() { [ "$(head -c "$SPLIT_SIZE" "$TARGET" | sha)" = "$SPLIT_SHA" ]; }
untouched() { [ "$(head -c $((1 << 20)) "$TARGET" | tr -d '\0' | wc -c | tr -d ' ')" = 0 ]; }
# With its description beside it: each part's SHA-256 is checked first. Any part may be chosen.
"$BIN" check "${PARTS[1]}"
fresh; ZIRAH_USB_TEST_TARGET="$TARGET" "$BIN" write "${PARTS[1]}" test
split_same && echo "Checked separately: ${#PARTS[@]} parts joined, unpacked and written."
# Without it: read through to the end before anything is erased.
mv "$JSON" "$WORK/"
"$BIN" check "${PARTS[0]}"
# The last part missing: only reading it through can tell. Refused, nothing written.
mv "$LAST" "$WORK/"
fresh
if ZIRAH_USB_TEST_TARGET="$TARGET" "$BIN" write "${PARTS[0]}" test 2>/dev/null; then echo "A missing last part wasn't noticed" >&2; exit 1; fi
untouched && echo "Refused with the last part missing; nothing was written."
mv "$WORK/$(basename "$LAST")" "$REL/"
# With the description back, a missing last part is told at once.
mv "$WORK/$(basename "$JSON")" "$REL/"; mv "$LAST" "$WORK/"
if "$BIN" inspect "${PARTS[0]}" >/dev/null 2>&1; then echo "The description didn't notice the missing last part" >&2; exit 1; fi
mv "$WORK/$(basename "$LAST")" "$REL/"
# A part missing in between: refused at once.
mv "${PARTS[1]}" "$WORK/"
if "$BIN" inspect "${PARTS[0]}" >/dev/null 2>&1; then echo "A missing part wasn't noticed" >&2; exit 1; fi
mv "$WORK/$(basename "${PARTS[1]}")" "$REL/"
echo "Refused: a part missing in between, or at the end."
# A damaged part (same size): its SHA-256 doesn't match the description.
cp "${PARTS[1]}" "$WORK/keep"
printf 'X' | dd of="${PARTS[1]}" bs=1 seek=1000 conv=notrunc 2>/dev/null
if "$BIN" check "${PARTS[0]}" >/dev/null 2>&1; then echo "A damaged part wasn't noticed" >&2; exit 1; fi
mv "$WORK/keep" "${PARTS[1]}"
echo "Refused: a damaged part."
# The window, with the split image (it waits for the check before erasing).
fresh
ZIRAH_USB_TEST_TARGET="$TARGET" ZIRAH_USB_AUTOTEST_IMAGE="${PARTS[0]}" "${APP_BIN:-$BIN}"
split_same && echo "Checked separately: the window wrote the split image."
echo "All tests passed."
