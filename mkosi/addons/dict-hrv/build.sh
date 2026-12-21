#!/bin/sh
# Zirah Dictionary's Croatian add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
install -m 0644 /usr/share/dictd/freedict-eng-hrv.index /usr/share/dictd/freedict-eng-hrv.dict.dz "$D/"
install -m 0644 /usr/share/dictd/freedict-hrv-eng.index /usr/share/dictd/freedict-hrv-eng.dict.dz "$D/"
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh dict-freedict-eng-hrv dict-freedict-hrv-eng
