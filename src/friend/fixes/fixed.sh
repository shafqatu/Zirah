#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copies of the Go libraries whose security fixes Debian doesn't have yet, with
# the fixes in, and of one that waited too long (the .patch files here say what). Go takes the first copy it
# finds, so OUT stands before /usr/share/gocode in GOPATH.
#   fixed.sh GOCODE OUT      (GOCODE: /usr/share/gocode)
# When Debian changes one of them the patch doesn't fit any more and this stops
# with an error: then look whether Debian's has the fixes, and drop the patch or
# make it fit. CONTRACT.md, "What it's built with".
set -eu
gocode=$1 out=$2
here=$(cd "$(dirname "$0")" && pwd)
for one in dtls:dtls/v2 stun:stun sctp:sctp; do
    name=${one%%:*} path=github.com/pion/${one#*:}
    to=$out/src/$path
    rm -rf "$to"
    mkdir -p "$to"
    cp -R "$gocode/src/$path/." "$to/"
    chmod -R u+w "$to"
    if ! patch -d "$to" -p1 --fuzz=0 --forward --no-backup-if-mismatch -s < "$here/pion-$name.patch"; then
        echo "fixed.sh: Debian's $path changed: does it have the fixes of src/friend/fixes/pion-$name.patch now?" >&2
        exit 1
    fi
    cp "$here/${name}_fixes_test.go" "$to/ferrix_fixes_test.go"
done
