#!/bin/sh
# Spanish for Firefox, Zirah Office and spelling (made by scripts/language-addons.py): the files of
# firefox-esr-l10n-es-es and libreoffice-l10n-es and hunspell-es from the build root and their copyright files, nothing else.
set -eu
for p in firefox-esr-l10n-es-es libreoffice-l10n-es; do
    dpkg-query -L "$p" | while IFS= read -r f; do
        case "$f" in /usr/share/doc/*|/usr/share/lintian/*|/usr/share/bug/*) continue ;; esac
        if [ -L "$f" ] || [ -f "$f" ]; then
            mkdir -p "/out$(dirname "$f")"
            cp -a "$f" "/out$f"
        fi
    done
done
# The spelling list: hunspell-es's lists in /usr/share/hunspell, nothing else
dpkg-query -L hunspell-es | while IFS= read -r f; do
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
sh /src/scripts/addon-copyright.sh firefox-esr-l10n-es-es libreoffice-l10n-es hunspell-es
