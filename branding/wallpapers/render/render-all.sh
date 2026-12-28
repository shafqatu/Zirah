#!/bin/bash
# Renders every Zirah 3D wallpaper and its classic variants.
#
#   render-all.sh BUILD_DIR OUT_DIR [PREVIEW_DIR] [scene ...]
#
# BUILD_DIR holds wallrender and styler (see README.md). Modern themes are
# rendered at 3840x2400 and written as JPEG (quality 92); classic themes are
# rendered at 1920x1200 and turned into paletted unix-/gray-/mono- PNGs by
# styler. The pictures of the groups (Modern, Classic, Technology: for every
# theme) are rendered at 3840x2400 as JPEG, and styler makes all three classic
# looks of each from that JPEG. "art" makes the classic looks of the groups'
# paintings and photographs (../art/art.txt), from the same crop the image
# build shows (needs cwebp). The image build converts everything to WebP. With
# scene names (or "art"), only those are made.
#
# Since 0.9.11 only Bloom of the groups' renders is in the image. The others
# (dusk aurora paper-hills tide prism circuit wafer contours signal) are on the
# More pictures shelf, website/wallpapers, made once from the renders 0.9.10
# had; rendering one into OUT_DIR would put it in the image again.
set -euo pipefail
build=$1; out=$2; prev=${3:-}; shift $(( $# >= 3 ? 3 : $# ))
mkdir -p "$out" ${prev:+"$prev"}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

modern="frosted-veil frosted-pebbles frosted-cascade glass-orbs glass-ribbon glass-liquid gel-droplets gel-swirl gel-ripple"
classic="unix-dunes unix-slabs unix-rings gray-spheres gray-tiles gray-swirl mono-knot mono-pebbles mono-ripple"
groups="bloom"
want="${*:-$modern $classic $groups art}"
art=$(dirname "$0")/../art

in_list() { case " $2 " in *" $1 "*) return 0 ;; esac; return 1; }
# styler's extra options for a picture: the light of Dusk and Bloom is a glow
# round a small bright spot and Aurora's a wide band, so only their brightest
# specks may turn white (README.md)
styler_opts() { case $1 in dusk | bloom) echo --white 0.999 ;; aurora) echo --white 0.9995 ;; esac; }

for s in $want; do
    start=$(date +%s)
    if in_list "$s" "$modern"; then
        "$build/wallrender" "$s" -w 3840 -h 2400 -o "$out/$s.jpg" ${prev:+--preview "$prev/$s.png"}
    elif in_list "$s" "$groups"; then
        "$build/wallrender" "$s" -w 3840 -h 2400 -o "$out/$s.jpg" ${prev:+--preview "$prev/$s.png"}
        "$build/styler" "$out/$s.jpg" "$out" "$s" $(styler_opts "$s") ${prev:+--preview "$prev"}
    elif [ "$s" = art ]; then
        grep -v '^#' "$art/art.txt" | while read -r file id x y w h rest; do
            [ -n "$file" ] || continue
            cwebp -quiet -q 88 -m 6 -crop "$x" "$y" "$w" "$h" -resize 3840 2400 "$art/$file" -o "$tmp/$id.webp"
            "$build/styler" "$tmp/$id.webp" "$out" "$id" ${prev:+--preview "$prev"}
        done
    else
        # the classic theme comes from the scene name; the picture name is the rest
        theme=${s%%-*}; name=${s#*-}
        "$build/wallrender" "$s" -w 1920 -h 1200 -o "$tmp/$s.png"
        "$build/styler" "$tmp/$s.png" "$out" "$name" --only "$theme" ${prev:+--preview "$prev"}
    fi
    echo "$s: $(( $(date +%s) - start ))s"
done
