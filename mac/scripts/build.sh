#!/bin/bash
# Builds Zirah for Mac: mac/dist/Zirah.app (and Zirah-for-Mac-<version>.zip with --zip).
#   mac/scripts/build.sh [--zip]
# Needs Xcode's command line tools (swiftc) and Rust (cargo). Signed ad hoc,
# like USB Maker: the website's download page shows the "Open Anyway" steps.
# The app's window runs on Apple silicon only; it's built for Intel Macs too
# so they see a page that says so instead of an error.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "$here/.." && pwd)
version=${ZIRAH_MAC_VERSION:-0.9.0}
build=${ZIRAH_MAC_BUILD:-$(git -C "$root" rev-list --count HEAD 2>/dev/null || echo 1)}
out="$here/dist"
app="$out/Zirah.app"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

echo "Zirah for Mac $version ($build)"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Helpers" "$app/Contents/Resources/ui"

# The helper: downloads, checks and unpacks Zirah (USB Maker's engine)
echo "· the helper (Rust)"
(cd "$here/fetch" && ZIRAH_RELEASES_REPO=${ZIRAH_RELEASES_REPO:-shafqatu/Zirah} cargo build --release --quiet)
cp "$here/fetch/target/release/zirah-mac-fetch" "$app/Contents/Helpers/"

# The app: Apple silicon and Intel, joined
echo "· the app (Swift)"
for arch in arm64 x86_64; do
    xcrun swiftc -O -target "$arch-apple-macos14" -module-name Zirah -o "$work/Zirah-$arch" "$here"/Zirah/*.swift
done
lipo -create -output "$app/Contents/MacOS/Zirah" "$work/Zirah-arm64" "$work/Zirah-x86_64"
sed -e "s/@VERSION@/$version/" -e "s/@BUILD@/$build/" "$here/Zirah/Info.plist" > "$app/Contents/Info.plist"
printf 'APPL????' > "$app/Contents/PkgInfo"
cp "$root/usb-maker/src-tauri/icons/icon.icns" "$app/Contents/Resources/Zirah.icns"

# The pages: USB Maker's look kit (themes, fonts, pictures) and the Mac's own
echo "· the pages"
ui="$app/Contents/Resources/ui"
cp -R "$root/usb-maker/ui/fonts" "$root/usb-maker/ui/look" "$ui/"
cp "$root/usb-maker/ui/style.css" "$root/usb-maker/ui/themes.js" "$root/usb-maker/ui/crest.svg" \
   "$root/usb-maker/ui/mark-metal.svg" "$root/usb-maker/ui/mark-small.svg" "$ui/"
cp "$here/ui/"*.html "$here/ui/"*.js "$ui/"

# Signed ad hoc, the helper first, with the right to run virtual machines
echo "· signing (ad hoc)"
codesign --force --sign - --options runtime --timestamp=none "$app/Contents/Helpers/zirah-mac-fetch"
codesign --force --sign - --options runtime --timestamp=none --entitlements "$here/Zirah/Zirah.entitlements" "$app"
codesign --verify --deep --strict "$app"

# The download: Zirah-for-Mac-<version>.zip, the name scripts/publish.sh and
# the website (website/build.py) look for in a release
if [ "${1:-}" = "--zip" ]; then
    zip="$out/Zirah-for-Mac-$version.zip"
    rm -f "$out"/Zirah-for-Mac-*.zip
    ditto -c -k --keepParent "$app" "$zip"
    echo "Made $zip ($(du -h "$zip" | cut -f1))"
fi
echo "Made $app ($(du -sh "$app" | cut -f1))"
