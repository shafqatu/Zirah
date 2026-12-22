#!/bin/sh
# French for Firefox, Zirah Office and spelling (made by scripts/language-addons.py): the files of
# firefox-esr-l10n-fr and libreoffice-l10n-fr and hunspell-fr-classical from the build root and their copyright files, nothing else.
set -eu
for p in firefox-esr-l10n-fr libreoffice-l10n-fr; do
    dpkg-query -L "$p" | while IFS= read -r f; do
        case "$f" in /usr/share/doc/*|/usr/share/lintian/*|/usr/share/bug/*) continue ;; esac
        if [ -L "$f" ] || [ -f "$f" ]; then
            mkdir -p "/out$(dirname "$f")"
            cp -a "$f" "/out$f"
        fi
    done
done
# The spelling list: hunspell-fr-classical's lists in /usr/share/hunspell, nothing else
dpkg-query -L hunspell-fr-classical | while IFS= read -r f; do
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
sh /src/scripts/addon-copyright.sh firefox-esr-l10n-fr libreoffice-l10n-fr hunspell-fr-classical
