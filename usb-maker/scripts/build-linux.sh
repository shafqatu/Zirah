#!/usr/bin/env bash
# Builds Zirah USB Maker on Linux, for the machine's own architecture
# (x86_64 or aarch64). Results in dist/:
#   Zirah-USB-Maker-<version>-linux-<arch>.AppImage   runs on most distributions
#   Zirah-USB-Maker-<version>-linux-<arch>.deb        for Debian, Ubuntu and Zirah
#
# Build on the oldest system you want to support: the AppImage needs at least
# the glibc it was built with. CI uses Ubuntu 22.04 (glibc 2.35).
#
# Needs (Debian/Ubuntu):
#   sudo apt-get install -y build-essential curl file patchelf libfuse2 \
#     libwebkit2gtk-4.1-dev libgtk-3-dev librsvg2-dev libxdo-dev libssl-dev
# plus Rust (https://rustup.rs) and Node.js.
set -euo pipefail
cd "$(dirname "$0")/.."

[ "$(uname -s)" = Linux ] || { echo "Run this on Linux (or let CI do it)." >&2; exit 1; }
pkg-config --exists webkit2gtk-4.1 || { echo "Needs libwebkit2gtk-4.1-dev; see the top of this script." >&2; exit 1; }
[ -x node_modules/.bin/tauri ] || npm ci --no-fund --no-audit
python3 scripts/notices.py

npx tauri build --bundles appimage,deb "$@"

VERSION=$(node -p "require('./src-tauri/tauri.conf.json').version")
ARCH=$(uname -m)
OUT=target/release/bundle
NAME="Zirah-USB-Maker-$VERSION-linux-$ARCH"
mkdir -p dist
cp "$OUT"/appimage/*.AppImage "dist/$NAME.AppImage"
cp "$OUT"/deb/*.deb "dist/$NAME.deb"
chmod +x "dist/$NAME.AppImage"
(cd dist && sha256sum "$NAME.AppImage" "$NAME.deb")
