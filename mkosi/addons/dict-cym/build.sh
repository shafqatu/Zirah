#!/bin/sh
# Zirah Dictionary's Welsh add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
install -m 0644 /usr/share/dictd/freedict-eng-cym.index /usr/share/dictd/freedict-eng-cym.dict.dz "$D/"
install -m 0644 /usr/share/dictd/freedict-cym-eng.index /usr/share/dictd/freedict-cym-eng.dict.dz "$D/"
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh dict-freedict-eng-cym dict-freedict-cym-eng
