#!/bin/sh
# Russian for spelling (made by scripts/language-addons.py): the files of
# hunspell-ru from the build root and their copyright files, nothing else.
set -eu
# The spelling list: hunspell-ru's lists in /usr/share/hunspell, nothing else
dpkg-query -L hunspell-ru | while IFS= read -r f; do
    case "$f" in
        /usr/share/hunspell/*) ;;
        *) continue ;;
    esac
    if [ -L "$f" ] || [ -f "$f" ]; then
        mkdir -p "/out$(dirname "$f")"
        cp -a "$f" "/out$f"
    fi
done
# Their licences (Debian's copyright files) go with them
sh /src/scripts/addon-copyright.sh hunspell-ru
