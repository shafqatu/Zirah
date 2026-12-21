#!/bin/sh
# Zirah Dictionary's Latin add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
install -m 0644 /usr/share/dictd/freedict-eng-lat.index /usr/share/dictd/freedict-eng-lat.dict.dz "$D/"
install -m 0644 /usr/share/dictd/freedict-lat-eng.index /usr/share/dictd/freedict-lat-eng.dict.dz "$D/"
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh dict-freedict-eng-lat dict-freedict-lat-eng
