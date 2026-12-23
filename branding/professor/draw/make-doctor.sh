#!/usr/bin/env bash
# Draws Zirah Doctor's doctor again (the professor's own model, prof.cpp, with
# DOCTOR=1) into branding/professor/doctor: twelve still poses for its pages
# (400 pixels) and the app's icon (his upper body at 512, 256 and 64; his head
# at 256, 64, 48 and 32 for the small sizes), in ink and in pen for Mono.
# About 15 minutes on an M4. Needs clang or gcc, zlib and WebP's tools
# (cwebp; "brew install webp"); sips (macOS) or ImageMagick to shrink.
#
#   branding/professor/draw/make-doctor.sh
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(dirname "$here")/doctor
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
c++ -O3 -ffast-math -std=c++17 "$here/prof.cpp" -lz -pthread -o "$work/prof"
shrink() {   # shrink SRC SIZE DEST
    if command -v sips > /dev/null; then sips -s format png -Z "$2" "$1" --out "$3" > /dev/null
    else magick "$1" -resize "$2x$2" "$3"; fi
}

# The poses: each held at the moment of its move that reads best still
poses="hello:.45 reads:.30 talking:.22 thinking:.35 idea:.5 happy:.5 waiting:.3 books:.25 surprised:.45 watch:.35 draws:.42 calm:0"
DOCTOR=1 CAMY=-.40 HALF=.20 "$work/prof" "$work/poses" ink,pen 6 400 2 none $poses
i=0
for p in $poses; do
    move=${p%%:*}
    for style in ink pen; do
        cwebp -quiet -q 82 -alpha_q 90 -m 6 -crop $((i % 6 * 400)) $((i / 6 * 400)) 400 400 \
            "$work/poses-$style.png" -o "$out/$move-$style.webp"
    done
    i=$((i + 1))
done

# The icon: his upper body, drawn large and shrunk; the small sizes with a
# thicker outline so it still reads; his head for 48 and 32 (pick P6)
DOCTOR=1 CAMY=-.42 HALF=.19 "$work/prof" "$work/bust1024" ink,pen 1 1024 2 none calm:0
DOCTOR=1 CAMY=-.42 HALF=.19 INKW=1.9 "$work/prof" "$work/bust256" ink,pen 1 256 3 none calm:0
DOCTOR=1 HEAD=1 "$work/prof" "$work/head256" ink,pen 1 256 3 none calm:0
for style in ink pen; do
    shrink "$work/bust1024-$style.png" 512 "$work/b512.png"
    cwebp -quiet -q 90 -alpha_q 95 -m 6 "$work/b512.png" -o "$out/icon-bust-$style-512.webp"
    cwebp -quiet -lossless "$work/bust256-$style.png" -o "$out/icon-bust-$style-256.webp"
    cwebp -quiet -lossless "$work/head256-$style.png" -o "$out/icon-head-$style-256.webp"
    shrink "$work/bust256-$style.png" 64 "$work/b64.png"
    cwebp -quiet -lossless "$work/b64.png" -o "$out/icon-bust-$style-64.webp"
    for z in 64 48 32; do
        shrink "$work/head256-$style.png" $z "$work/h.png"
        cwebp -quiet -lossless "$work/h.png" -o "$out/icon-head-$style-$z.webp"
    done
    for z in 48 32; do
        shrink "$work/bust256-$style.png" $z "$work/b.png"
        cwebp -quiet -lossless "$work/b.png" -o "$out/icon-bust-$style-$z.webp"
    done
done
echo "drawn into $out"
