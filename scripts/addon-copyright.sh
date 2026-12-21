#!/bin/sh
# Puts each named Debian package's copyright file into an add-on (/out), for
# an add-on's build.sh that copies files out of packages in its build root
# (language and dictionary add-ons): the licence travels with the files.
# Run inside the build root (scripts/build-addon.sh), where the repository is
# /src: sh /src/scripts/addon-copyright.sh PACKAGE...
# A package whose doc folder is a link to another package of the same source
# (firefox-esr-l10n-* -> firefox-esr) gets that package's copyright file.
# A package with none stops the build.
set -eu
for p in "$@"; do
    dest="/out/usr/share/doc/$p/copyright"
    [ -e "$dest" ] && continue
    if [ -f "/usr/share/doc/$p/copyright" ]; then
        install -D -m 0644 "/usr/share/doc/$p/copyright" "$dest"
        continue
    fi
    src=$(dpkg-query -W -f '${source:Package}' "$p")
    found=""
    for q in $(dpkg-query -W -f '${Package} ${source:Package}\n' | awk -v s="$src" '$2 == s { print $1 }'); do
        if [ -f "/usr/share/doc/$q/copyright" ]; then
            install -D -m 0644 "/usr/share/doc/$q/copyright" "$dest"
            found=1
            break
        fi
    done
    [ -n "$found" ] || { echo "No copyright file for $p (source package $src)" >&2; exit 1; }
done
