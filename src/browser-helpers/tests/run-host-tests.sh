#!/bin/sh
# Build what the browser socket's tests need and run them on a private session bus.
#   tests/run-host-tests.sh BUILD_DIR
# BUILD_DIR: configured with -DZIRAH_KEYRING_TEST_HOOKS=ON and
# ZIRAH_ONLY="keyring;passwords-firefox;downloads-firefox;browser-helpers"
# (never a folder whose programs go into an image: its keyring takes test switches).
set -eu
build=${1:?usage: run-host-tests.sh BUILD_DIR}
here=$(cd "$(dirname "$0")" && pwd)
ninja -C "$build" zirah-browser-host-test zirah-browser-shim zirah-browser-extensions zirah-passwords-bridge \
    zirah-downloads-bridge-test zirah-downloads-fake zirah-keyring zirah-keyring-tests
exec dbus-run-session -- python3 "$here/host_test.py" "$build"
