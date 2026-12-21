#!/bin/bash
# Nearby Share's engine tests, in the build VM: builds the test service and
# runs test_nearby.py against a LocalSend peer (peer.py) on this machine.
#   tests/run-tests.sh [BUILD_DIR]      (default /var/tmp/ferrix-dev-nearby-test, a test build)
set -euo pipefail
B=${1:-/var/tmp/ferrix-dev-nearby-test}
S=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$B"
[ -f "$B/build.ninja" ] || cmake -S "$S" -B "$B" -G Ninja -DZIRAH_ONLY=nearby -DZIRAH_NEARBY_ENGINE_ONLY=ON -DZIRAH_NEARBY_TESTING=ON >/dev/null
nice -n 15 ninja -C "$B" -j2 zirah-nearby-service >/dev/null
exec dbus-run-session -- python3 "$S/nearby/tests/test_nearby.py" "$B"
