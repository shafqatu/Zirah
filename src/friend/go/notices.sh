#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The licences of what's linked into one of the Go programs here, in one file:
# Go puts its libraries into the program itself, and their licences (MIT, BSD,
# ISC…) ask that their words go along with it. Every Debian package a part
# comes from has them in its copyright file.
#   notices.sh GO PACKAGE OUTPUT      (the environment as for "go build")
# Copies with security fixes (../fixes) stand in the first folder of GOPATH:
# they count as the files of Debian's package they were made from.
# Which package a file is from is read in dpkg's own file lists: while an image
# is built, dpkg-query doesn't know the packages that are only there to compile.
set -eu
go=$1 package=$2 out=$3
lists=/var/lib/dpkg/info
files=$(mktemp)
trap 'rm -f "$files" "$files.known"' EXIT
own=$(readlink -f "${GOPATH%%:*}")/src debian=/usr/share/gocode/src

# The packages of the files named in $1, one per line
owners() { grep -lxF -f "$1" "$lists"/*.list | sed 's|.*/||; s/\.list$//; s/:.*//' | sort -u; }

"$go" list -deps -f '{{if not .Standard}}{{$d := .Dir}}{{range .GoFiles}}{{$d}} {{.}}
{{end}}{{range .SFiles}}{{$d}} {{.}}
{{end}}{{end}}' "$package" > "$files.known"
if grep -E "^$debian/github.com/pion/(dtls/v2[^ ]*|stun) " "$files.known" >&2; then
    echo "notices.sh: these are Debian's own, without the fixes in ../fixes" >&2
    exit 1
fi
while read -r dir name; do
    case "$dir" in '' | */zirah.local/*) continue ;; esac
    dir=$(readlink -f "$dir")
    case "$dir" in "$own"/*) dir=$debian/${dir#"$own"/} ;; esac
    echo "$dir/$name"
done < "$files.known" | sort -u > "$files"
[ -s "$files" ]
# Every one of them has to be some package's, or a licence would be missing
grep -hxF -f "$files" "$lists"/*.list | sort -u > "$files.known"
if ! cmp -s "$files" "$files.known"; then
    echo "notices.sh: no Debian package has these files:" >&2
    comm -23 "$files" "$files.known" >&2
    exit 1
fi
debs=$(owners "$files")
readlink -f "$(command -v "$go")" > "$files"
go_deb=$(owners "$files")
[ -n "$debs" ] && [ -n "$go_deb" ]
{
    echo "$(basename "$package") is Zirah's own (GPL-3.0-or-later). Linked into it, from Debian's packages"
    echo "(pion's dtls and stun with pion's own security fixes: src/friend/fixes in Zirah's source):"
    for p in $go_deb $debs; do
        printf '\n\n======== %s ========\n\n' "$p"
        cat "/usr/share/doc/$p/copyright"
    done
} > "$out.new"
mv "$out.new" "$out"
