#!/bin/sh
# Norwegian for Firefox and Zirah Office (made by scripts/language-addons.py): the files of
# firefox-esr-l10n-nb-no and libreoffice-l10n-nb from the build root and their copyright files, nothing else.
set -eu
for p in firefox-esr-l10n-nb-no libreoffice-l10n-nb; do
    dpkg-query -L "$p" | while IFS= read -r f; do
        case "$f" in /usr/share/doc/*|/usr/share/lintian/*|/usr/share/bug/*) continue ;; esac
        if [ -L "$f" ] || [ -f "$f" ]; then
            mkdir -p "/out$(dirname "$f")"
            cp -a "$f" "/out$f"
        fi
    done
done
# Their licences (Debian's copyright files) go with them
sh /src/scripts/addon-copyright.sh firefox-esr-l10n-nb-no libreoffice-l10n-nb
