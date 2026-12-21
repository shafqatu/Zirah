#!/usr/bin/env bash
# Builds Zirah USB Maker for macOS: one app for Apple Silicon and Intel Macs
# (a universal binary). Results in dist/:
#   Zirah-USB-Maker-<version>-macos-universal.dmg
#   Zirah-USB-Maker-<version>-macos-universal.app.zip
#
# Signing and notarisation (optional; without them the app is ad-hoc signed
# and people open it the first time from System Settings › Privacy & Security):
#   APPLE_SIGNING_IDENTITY  "Developer ID Application: Name (TEAMID)", in your keychain
#   APPLE_ID, APPLE_PASSWORD (an app-specific password), APPLE_TEAM_ID  to notarise
set -euo pipefail
cd "$(dirname "$0")/.."

[ "$(uname -s)" = Darwin ] || { echo "Run this on a Mac." >&2; exit 1; }
command -v cargo >/dev/null || { echo "Needs Rust: https://rustup.rs" >&2; exit 1; }
command -v npm >/dev/null || { echo "Needs Node.js, for the Tauri command-line tool." >&2; exit 1; }
for t in aarch64-apple-darwin x86_64-apple-darwin; do
  rustup target list --installed | grep -qx "$t" || { echo "Needs the Rust target $t:  rustup target add $t" >&2; exit 1; }
done
[ -x node_modules/.bin/tauri ] || npm ci --no-fund --no-audit
python3 scripts/notices.py
# CI passes unset secrets as empty strings; Tauri must not see those.
for v in APPLE_CERTIFICATE APPLE_CERTIFICATE_PASSWORD APPLE_SIGNING_IDENTITY APPLE_ID APPLE_PASSWORD APPLE_TEAM_ID; do
  [ -n "${!v:-}" ] || unset "$v"
done

# CI=true skips styling the .dmg's Finder window, an AppleScript that would
# otherwise ask for permission to control Finder.
CI=true npx tauri build --target universal-apple-darwin --bundles app,dmg "$@"

VERSION=$(node -p "require('./src-tauri/tauri.conf.json').version")
OUT=target/universal-apple-darwin/release/bundle
NAME="Zirah-USB-Maker-$VERSION-macos-universal"
mkdir -p dist
cp "$OUT"/dmg/*.dmg "dist/$NAME.dmg"
rm -f "dist/$NAME.app.zip"
ditto -c -k --keepParent "$OUT/macos/Zirah USB Maker.app" "dist/$NAME.app.zip"
lipo -archs "$OUT/macos/Zirah USB Maker.app/Contents/MacOS/zirah-usb-maker"
(cd dist && shasum -a 256 "$NAME.dmg" "$NAME.app.zip")
