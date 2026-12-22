#!/usr/bin/env bash
# Check the QML of the shell, greeter and Zirah apps with qmllint (in the build VM, which has
# Qt 6.8) before spending a build on it. The Zirah.* modules are resolved from the
# generated qmldir files of the dev build (/var/tmp/ferrix-dev) when there is one,
# which is usually newer, else from the last arm64 image build.
# Usage: scripts/lint.sh
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
QML_BUILD=/var/tmp/ferrix/arm64/mkosi.builddir/debian~trixie~arm64/zirah/qml
QML_DEV=/var/tmp/ferrix-dev/qml

limactl shell "$VM" -- bash -euo pipefail -c "
  cd '$ROOT/src'
  qml='$QML_BUILD'
  [ -d '$QML_DEV/Zirah' ] && qml='$QML_DEV'
  [ -d \"\$qml\" ] || { echo 'No build yet: run scripts/build.sh arm64 first.' >&2; exit 2; }
  dirs=''
  for d in ui shell greeter files notes terminal controlpanel taskmanager console diskusage calculator reader scan mail keyring passwords installer once viruscheck report netmonitor travel friend doctor; do
    [ -d \"\$d\" ] && dirs=\"\$dirs \$d\"
  done
  /usr/lib/qt6/bin/qmllint -I \"\$qml\" --compiler disable \
    --unqualified disable --unused-imports disable \
    \$(find \$dirs -name '*.qml')
"
