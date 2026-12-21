#!/bin/bash
# Opens each app off screen and asks it for the things Help's "Show me" rings
# (src/common/helpmark.h): marks.sh BUILD_FOLDER [FILTER], where Zirah was
# compiled. "NO" isn't always wrong: no printer, no sound and an empty list
# have nothing to ring. Read those lines, and try them on a real machine.
build=$1 filter=${2:-.} here=$(cd "$(dirname "$0")" && pwd)
export HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d) QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
export XDG_CONFIG_HOME=$HOME/.config XDG_DATA_HOME=$HOME/.local/share
mkdir -p "$HOME/.config/zirah" "$HOME/Documents" "$HOME/Pictures" "$HOME/Music"
echo '{"theme":"Frosted","reduceMotion":true}' > "$HOME/.config/zirah/shell.json"
trap 'rm -rf "$HOME" "$XDG_RUNTIME_DIR"' EXIT
while IFS=$'\t' read -r app args marks; do
    [ "$args" = - ] && args=
    echo "$app $args" | grep -q -- "$filter" || continue
    desktop=$(find "$here/../.." -name "$app.desktop" | head -1)
    name=$(sed -n 's/^Exec=\([^ ]*\).*/\1/p' "$desktop" | head -1); name=${name##*/}
    bin=$(find "$build" -type f -name "$name" -perm -u+x | head -1)
    echo "== $app $args"
    [ -n "$bin" ] || { echo "   (no $name in $build)"; continue; }
    # shellcheck disable=SC2086
    ZIRAH_MARKS=$marks timeout 12 dbus-run-session -- "$bin" $args 2>&1 < /dev/null | sed -n 's/^MARK /   /p'
done < "${MARKS:-/dev/stdin}"
