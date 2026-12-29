#!/usr/bin/env bash
# Render the branding SVGs in branding/ to the PNGs the image uses.
# Runs inside the build VM, which has rsvg-convert and the Sora font.
# Usage: scripts/branding.sh   (commit the PNGs it writes)
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
THEME="$ROOT/mkosi/mkosi.branding/usr/share/plymouth/themes/zirah"
SHARE="$ROOT/mkosi/mkosi.extra/usr/share/zirah"

limactl shell "$VM" -- bash -euo pipefail -c "
  cd '$ROOT/branding'
  rsvg-convert -o '$THEME/splash.png' splash.svg
  # The crest's field shining, in 14 steps (zirah.script fades between them)
  python3 -I shine.py '$THEME'
  # The door in the dark: the boot file's picture (ukify Splash=, scripts/
  # build.sh) and the pieces the start-up screen starts from (boot-splash.py)
  mkdir -p '$ROOT/mkosi/mkosi.sandbox/etc/zirah'
  # The progress bar: its trough and one of its 24 blocks
  rsvg-convert -o '$THEME/bar-trough.png' bar-trough.svg
  rsvg-convert -o '$THEME/bar-block.png' bar-block.svg
  rsvg-convert -o '$THEME/background.png' startup-bg.svg
  # The soft shadow under the crest (Night steel): the start-up screen's
  # 240-px crest, and the login screen's, which scales it to its crest
  rsvg-convert -w 298 -h 298 -o '$THEME/crest-shadow.png' crest-shadow.svg
  rsvg-convert -o '$SHARE/crest-shadow.png' crest-shadow.svg
  python3 -I boot-splash.py '$THEME' '$ROOT/mkosi/mkosi.sandbox/etc/zirah/boot-splash.bmp'
  rsvg-convert -o '$THEME/entry.png' entry.svg
  rsvg-convert -o '$THEME/bullet.png' bullet.svg
  rsvg-convert -o '$THEME/prompt.png' pin-prompt.svg
  # Unlocking the disk: the recovery key's eight groups, and the first start's picture
  for f in key-box key-box-now key-box-done key-dot key-dot-empty disk-ready disk-ready-nochip; do
    rsvg-convert -o '$THEME/'\$f.png \$f.svg
  done
  # The update messages (a new version's tries, going back, switching over)
  python3 startup-text.py '$THEME'
  rsvg-convert -o '$SHARE/login.png' login-bg.svg
  rsvg-convert -o '$SHARE/lock.png' lock.svg
"
ls -l "$THEME"/*.png "$SHARE"/*.png
