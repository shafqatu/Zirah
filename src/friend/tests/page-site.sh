#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The website with the help page, to look at on this computer only:
#
#   page-site.sh FOLDER [MEETING]    MEETING: a mailbox server of our own, ws://127.0.0.1:4000/v1
#
# In this copy the meeting point is MEETING and there's no finder, so that a test
# can't reach anything on the internet. The other side can be page/host.py (the real line).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: page-site.sh FOLDER [MEETING]}
meeting=${2:-ws://127.0.0.1:4000/v1}
[[ $meeting =~ ^ws://(127\.0\.0\.1|localhost)(:[0-9]+)?/v1$ ]] || { echo "page-site.sh: only this computer's own: $meeting" >&2; exit 2; }
python3 "$here/../../../website/build.py" --offline --help-page --out "$out"
public=$(sed -n 's/^export const MEETING = "\(.*\)";$/\1/p' "$out/help/where.js")
perl -pi -e "s{^export const MEETING = .*}{export const MEETING = \"$meeting\";}; s{^export const FINDER = .*}{export const FINDER = \"\";}" "$out/help/where.js"
perl -pi -e "s{\Q$public\E}{$meeting}g" "$out/help.html"
if grep -rn -F -e "magic-wormhole.io:" -e cloudflare -e "$public" "$out/help.html" "$out/help/where.js"; then
    echo "page-site.sh: the copy still names a public server" >&2
    exit 1
fi
echo "Serve it with: python3 -m http.server -b 127.0.0.1 -d $out 8093"
