#!/bin/bash
# Refreshes the roots Windows trusts for signed programs and their timestamps, which
# Zirah's Windows apps check signatures against (scripts/code-signing-roots.py says
# how they are trusted). Run it now and then; review and commit what changes.
#   scripts/code-signing-roots.sh
# Writes mkosi/mkosi.extra/usr/share/zirah/windows/{code-signing,timestamping}-roots.pem
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="$ROOT/mkosi/mkosi.extra/usr/share/zirah/windows"
VM=${ZIRAH_VM:-ferrix-build}
mkdir -p "$OUT"
if [ "$(uname -s)" = Darwin ]; then
  # macOS's openssl is LibreSSL; the build VM has OpenSSL 3 and sees this folder
  exec timeout 900 limactl shell --workdir "$ROOT" "$VM" -- python3 -I "$ROOT/scripts/code-signing-roots.py" "$OUT"
fi
exec timeout 900 python3 -I "$ROOT/scripts/code-signing-roots.py" "$OUT"
