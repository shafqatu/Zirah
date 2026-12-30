#!/usr/bin/env bash
# Builds Zirah Remote on Linux, for the machine's own architecture (x86_64 or
# aarch64), with OpenSSL 3.5 built into it. Results in dist/:
#   Zirah-Remote-<version>-linux-<arch>.AppImage   runs on most distributions
#   Zirah-Remote-<version>-linux-<arch>.deb        for Debian and Ubuntu
#
# Build on the oldest system you want to support: the AppImage needs at least
# the glibc it was built with. CI uses Ubuntu 22.04 (glibc 2.35).
#
# The Zirah's screen is shown with WebCodecs, which WebKitGTK gives through
# GStreamer: the computer it runs on needs GStreamer's H.264 decoder
# (gstreamer1.0-libav, which the .deb recommends). It isn't put inside the
# AppImage. Without it, the app says so when it connects.
#
# Needs (Debian/Ubuntu):
#   sudo apt-get install -y build-essential curl file patchelf libfuse2 perl \
#     libwebkit2gtk-4.1-dev libgtk-3-dev librsvg2-dev libxdo-dev
# plus Rust (https://rustup.rs) and Node.js. (No libssl-dev: OpenSSL is built in.)
set -euo pipefail
cd "$(dirname "$0")/.."

[ "$(uname -s)" = Linux ] || { echo "Run this on Linux (or let CI do it)." >&2; exit 1; }
pkg-config --exists webkit2gtk-4.1 || { echo "Needs libwebkit2gtk-4.1-dev; see the top of this script." >&2; exit 1; }
command -v perl >/dev/null || { echo "Needs perl, to configure OpenSSL." >&2; exit 1; }
[ -x node_modules/.bin/tauri ] || npm ci --no-fund --no-audit
python3 scripts/notices.py

node_modules/.bin/tauri build --bundles appimage,deb "$@"

VERSION=$(node -p "require('./src-tauri/tauri.conf.json').version")
ARCH=$(uname -m)
OUT=target/release/bundle
NAME="Zirah-Remote-$VERSION-linux-$ARCH"
BIN=target/release/zirah-remote

# No OpenSSL looked for on the computer at run time
if ldd "$BIN" | grep -Eiq 'libcrypto|libssl'; then
  ldd "$BIN"
  echo "The app links a libcrypto it would look for on the computer; it must carry its own." >&2
  exit 1
fi

mkdir -p dist
cp "$OUT"/appimage/*.AppImage "dist/$NAME.AppImage"
cp "$OUT"/deb/*.deb "dist/$NAME.deb"
chmod +x "dist/$NAME.AppImage"
(cd dist && sha256sum "$NAME.AppImage" "$NAME.deb")
