#!/bin/bash
# Renders every Zirah 3D wallpaper and its classic variants.
#
#   render-all.sh BUILD_DIR OUT_DIR [PREVIEW_DIR] [scene ...]
#
# BUILD_DIR holds wallrender and styler (see README.md). Modern themes are
# rendered at 3840x2400 and written as JPEG (quality 92); classic themes are
# rendered at 1920x1200 and turned into paletted unix-/gray-/mono- PNGs by
# styler. The image build converts both to WebP. With scene names, only
# those are rendered.
set -euo pipefail
build=$1; out=$2; prev=${3:-}; shift $(( $# >= 3 ? 3 : $# ))
mkdir -p "$out" ${prev:+"$prev"}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

modern="frosted-veil frosted-pebbles frosted-cascade glass-orbs glass-ribbon glass-liquid gel-droplets gel-swirl gel-ripple"
classic="unix-dunes unix-slabs unix-rings gray-spheres gray-tiles gray-swirl mono-knot mono-pebbles mono-ripple"
want="${*:-$modern $classic}"

for s in $want; do
    start=$(date +%s)
    case " $modern " in
    *" $s "*)
        "$build/wallrender" "$s" -w 3840 -h 2400 -o "$out/$s.jpg" ${prev:+--preview "$prev/$s.png"}
        ;;
    *)
        # the classic theme comes from the scene name; the picture name is the rest
        theme=${s%%-*}; name=${s#*-}
        "$build/wallrender" "$s" -w 1920 -h 1200 -o "$tmp/$s.png"
        "$build/styler" "$tmp/$s.png" "$out" "$name" --only "$theme" ${prev:+--preview "$prev"}
        ;;
    esac
    echo "$s: $(( $(date +%s) - start ))s"
done
