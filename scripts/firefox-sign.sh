#!/usr/bin/env bash
# Builds Zirah's four Firefox add-ons (Passwords, Downloads, Web Apps, Nearby
# Share) in the build VM and has addons.mozilla.org sign them
# (scripts/firefox-sign.py). Commit src/firefox-signed/ afterwards: the image
# build takes the signed copies from there, and Firefox checks signatures
# again once all four are signed.
#
#   AMO_JWT_ISSUER=user:… AMO_JWT_SECRET=… scripts/firefox-sign.sh
#
# Your AMO API key and secret: https://addons.mozilla.org/developers/addon/api/key/
# (an addons.mozilla.org account; the first time AMO asks you to accept its
# developer agreement on the website).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VM=ferrix-build
DEV="${ZIRAH_DEV_DIR:-/var/tmp/ferrix-dev}"
[ -n "${AMO_JWT_ISSUER:-${WEB_EXT_API_KEY:-}}" ] && [ -n "${AMO_JWT_SECRET:-${WEB_EXT_API_SECRET:-}}" ] \
    || { sed -n '2,13p' "$0" >&2; exit 1; }
"$ROOT/scripts/dev.sh" compile passwords-firefox downloads-firefox sites nearby-firefox
OUT="$ROOT/out/firefox-xpi"
rm -rf "$OUT"; mkdir -p "$OUT"
for x in $(limactl shell "$VM" -- find "$DEV" -maxdepth 3 -name 'zirah-*.xpi' -newer "$DEV/build.ninja" 2>/dev/null; limactl shell "$VM" -- find "$DEV" -maxdepth 3 -name 'zirah-*.xpi'); do
    [ -f "$OUT/$(basename "$x")" ] || limactl shell "$VM" -- cat "$x" > "$OUT/$(basename "$x")"
done
ls "$OUT"/*.xpi > /dev/null 2>&1 || { echo "No add-ons were built in $DEV" >&2; exit 1; }
python3 "$ROOT/scripts/firefox-sign.py" "$OUT"/*.xpi
git -C "$ROOT" status --short src/firefox-signed
