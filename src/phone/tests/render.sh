#!/bin/bash
# render.sh THEME OUTDIR PAGE… : the Phone window from made-up data (sample.py), headless
# (build VM), on USB Maker's backdrop pictures, for the design checks.
# PAGE: answer works android-app android-key android-allow iphone-pair iphone-pair-texts
#       iphone-pair-hidden iphone-pair-off iphone-pair-none iphone-pair-asking iphone-switches
#       messages group iphone-messages iphone-away new notifications calls phone ringing
set -u
T="$1"; O="$2"; shift 2
B=${PHONE_BUILD:-/var/tmp/ferrix-dev-nx-ph/build}
S=$(cd "$(dirname "$0")/../../.." && pwd)
H=/tmp/ph-home-${T// /}
rm -rf "$H"; mkdir -p "$H/.config/zirah" "$O"
case "$T" in Frosted) W=wall-frosted.jpg;; Glass) W=wall-glass.jpg;; Gel) W=wall-gel.jpg;; "Unix Classic") W=wall-unix.jpg;; "Gray Classic") W=wall-gray.jpg;; *) W=wall-mono.png;; esac
printf '{"theme":"%s","wallpapers":{"%s":"%s"}}' "$T" "$T" "$S/usb-maker/ui/look/$W" > "$H/.config/zirah/shell.json"
for page in "$@"; do
  python3 "$(dirname "$0")/sample.py" "$page" > "$H/sample.json"
  out="$O/${T// /}-$page.png"
  HOME="$H" XDG_CONFIG_HOME="$H/.config" QT_QPA_PLATFORM=offscreen QML_IMPORT_PATH=$B/qml ZIRAH_PHONE_SAMPLE="$H/sample.json" \
    ZIRAH_SNAPSHOT="$out" ZIRAH_SNAPSHOT_DELAY=1800 timeout 25 $B/phone/zirah-phone 2>&1 | grep -iE "qml|warning|error|TypeError|ReferenceError" | sort -u | head -20
  echo "$out"
done
