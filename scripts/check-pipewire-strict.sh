#!/bin/bash
# check-pipewire-strict.sh [DEBIAN_PIPEWIRE_CONF]
#
# Zirah's Strict PipeWire config (mkosi/mkosi.extra/usr/share/zirah/pipewire-strict/pipewire.conf,
# docs/design.md "Zirah Camera") is a copy of Debian's /usr/share/pipewire/pipewire.conf with two
# changes marked "Zirah Strict". Run this on every PipeWire update: it removes Zirah's header and
# its marked lines from the copy and diffs the rest against Debian's file. No output, exit 0: the
# copy is still Debian's. Otherwise the differences are shown (exit 1): bring the copy up to date.
#
# Default DEBIAN_PIPEWIRE_CONF: the build VM's /usr/share/pipewire/pipewire.conf (pipewire package).
set -euo pipefail
R="$(cd "$(dirname "$0")/.." && pwd)"
COPY="$R/mkosi/mkosi.extra/usr/share/zirah/pipewire-strict/pipewire.conf"
DEB="${1:-/usr/share/pipewire/pipewire.conf}"
if [ ! -r "$DEB" ]; then
  echo "check-pipewire-strict: no $DEB here; run it in the build VM or pass Debian's file" >&2
  exit 2
fi
strip() {
  # Zirah's header (through "Debian's pipewire.conf follows") and each "# Zirah Strict" note with the line after it
  awk 'BEGIN { header = 1 }
       header { if (/^# ---- Debian.s pipewire.conf follows ----$/) header = 0; next }
       /# Zirah Strict/ { skip = 1; next }
       skip { skip = 0; next }
       { print }' "$1"
}
if diff -u <(cat "$DEB") <(strip "$COPY"); then
  exit 0
fi
echo "check-pipewire-strict: Debian's pipewire.conf changed; update $COPY (keep the two Zirah Strict changes)" >&2
exit 1
