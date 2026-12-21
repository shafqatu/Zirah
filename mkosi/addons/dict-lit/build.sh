#!/bin/sh
# Zirah Dictionary's Lithuanian add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
install -m 0644 /usr/share/dictd/freedict-eng-lit.index /usr/share/dictd/freedict-eng-lit.dict.dz "$D/"
install -m 0644 /usr/share/dictd/freedict-lit-eng.index /usr/share/dictd/freedict-lit-eng.dict.dz "$D/"
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh dict-freedict-eng-lit dict-freedict-lit-eng
