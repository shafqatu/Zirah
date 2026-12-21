#!/bin/sh
# Build what the bridge tests need and run them (they start their own private
# session bus, so no dbus-run-session is needed).
#   tests/run-bridge-tests.sh BUILD_DIR
# BUILD_DIR: configured with ZIRAH_ONLY="nearby-firefox" (or a full build).
set -eu
build=${1:?usage: run-bridge-tests.sh BUILD_DIR}
here=$(cd "$(dirname "$0")" && pwd)
ninja -C "$build" zirah-nearby-bridge zirah-nearby-bridge-test zirah-nearby-window-fake zirah-nearby-xpi
exec python3 "$here/bridge_test.py" "$build"
