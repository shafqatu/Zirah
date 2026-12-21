#!/bin/sh
# Zirah Dictionary's Dutch add-on (made by scripts/dictionary-addons.py):
# FreeDict's dictionaries from the packages in the build root and their
# copyright files, nothing else.
set -eu
D=/out/usr/share/zirah/dictionary/freedict
mkdir -p "$D"
install -m 0644 /usr/share/dictd/freedict-eng-nld.index /usr/share/dictd/freedict-eng-nld.dict.dz "$D/"
install -m 0644 /usr/share/dictd/freedict-nld-eng.index /usr/share/dictd/freedict-nld-eng.dict.dz "$D/"
# FreeDict's licences (Debian's copyright files) go with the dictionaries
sh /src/scripts/addon-copyright.sh dict-freedict-eng-nld dict-freedict-nld-eng
