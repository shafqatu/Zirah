#!/bin/bash
# The real backend and its card on a real Wayland layer shell, without a GPU:
# headless sway (pixman renderer) stands in for Wayfire, so there is no
# capture plugin (shares end with "unavailable") and no window list, but the
# card must map over the screen, take the keyboard and answer. Pictures of
# the screen (grim) are left in OUT_DIR for a look.
#
#   tests/run-wayland-check.sh BUILD_DIR OUT_DIR
#
# Needs: sway, grim, wtype, qt6-wayland, layer-shell-qt, xdg-desktop-portal,
# pipewire, dbus-daemon. HOME and the runtime folder are temporary.
set -u
BUILD=${1:?build dir}
OUT=${2:?folder for the pictures}
HERE=$(cd "$(dirname "$0")/.." && pwd)

if [ -z "${PORTAL_WL_INNER:-}" ]; then
    TMP=$(mktemp -d /tmp/zirah-portal-wl.XXXXXX)
    mkdir -p "$TMP/home/.config/zirah" "$TMP/run" "$TMP/portals" "$OUT"
    chmod 700 "$TMP" "$TMP/run"
    printf '{"theme":"%s","dark":%s}' "${THEME:-Frosted}" "${DARK:-false}" > "$TMP/home/.config/zirah/shell.json"
    cp "$HERE/data/zirah.portal" "$HERE/data/zirah-portals.conf" "$TMP/portals/"
    export PORTAL_WL_INNER=1 TMP OUT
    export HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home/.config" XDG_RUNTIME_DIR="$TMP/run" XDG_CURRENT_DESKTOP=Zirah
    unset WAYLAND_DISPLAY DISPLAY WAYFIRE_SOCKET
    dbus-run-session -- "$0" "$@"
    status=$?
    sleep 1
    fusermount3 -u "$TMP/run/doc" 2>/dev/null
    rm -rf "$TMP"
    exit $status
fi

pass=0
fail=0
# Waits for a bus name without starting anything (introspecting it would
# D-Bus-activate a second, unconfigured xdg-desktop-portal)
wait_name() {
    for _ in $(seq 100); do
        gdbus call --session -d org.freedesktop.DBus -o /org/freedesktop/DBus -m org.freedesktop.DBus.NameHasOwner "$1" 2>/dev/null | grep -q true && return 0
        sleep 0.1
    done
    return 1
}
check() { if [ "$2" = 0 ]; then pass=$((pass + 1)); echo "ok   $1"; else fail=$((fail + 1)); echo "FAIL $1: $3"; fi; }

printf 'output HEADLESS-1 resolution 1440x900\nseat seat0 keyboard_grouping none\n' > "$TMP/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 sway -c "$TMP/sway.conf" >"$TMP/sway.log" 2>&1 &
for _ in $(seq 50); do [ -S "$XDG_RUNTIME_DIR/wayland-1" ] && break; sleep 0.1; done
export WAYLAND_DISPLAY=wayland-1
pipewire >"$TMP/pipewire.log" 2>&1 &
# xdg-desktop-portal offers ScreenCast only if PipeWire answers when it starts
for _ in $(seq 100); do [ -S "$XDG_RUNTIME_DIR/pipewire-0" ] && break; sleep 0.1; done
sleep 0.5

# Headless sway has no keyboard: one that stays (wtype sleeping) keeps the seat's
# focus steady, else each short-lived wtype keyboard coming and going moves it
wtype -s 600000 &
KEEP=$!
# The backend first: xdg-desktop-portal reads its properties (cursor modes) when it starts
QT_QPA_PLATFORM=wayland "$BUILD/portal/xdg-desktop-portal-zirah" >"$TMP/backend.log" 2>&1 &
BACKEND=$!
wait_name org.freedesktop.impl.portal.desktop.zirah
XDG_DESKTOP_PORTAL_DIR="$TMP/portals" /usr/libexec/xdg-desktop-portal --replace >"$TMP/xdp.log" 2>&1 &
wait_name org.freedesktop.portal.Desktop
# It owns its name a moment before every portal is on it
for _ in $(seq 100); do
    gdbus introspect --session -d org.freedesktop.portal.Desktop -o /org/freedesktop/portal/desktop 2>/dev/null | grep -q org.freedesktop.portal.ScreenCast && break
    sleep 0.1
done

client() { "$BUILD/portal/zirah-portal-testclient" "$@" 2>>"$TMP/client.err"; }
# ask NAME KEY CLIENT-ARGS…: starts the app's request, photographs the card, presses KEY
ask() {
    local name=$1 key=$2
    shift 2
    client "$@" >"$TMP/$name.out" &
    local c=$!
    sleep 2.5
    grim "$OUT/$name.png"
    wtype -k "$key"
    wait $c
    cat "$TMP/$name.out"
}

out=$(ask cast Return cast --types 3 --seconds 1)
# No capture plugin under sway: the card answers, then the share can't start (2)
echo "$out" | grep -q '"start":2'; check "screen share card: Enter answers it" $? "$out"
out=$(ask screenshot Escape screenshot --expect-denied)
echo "$out" | grep -q '"response":1'; check "screenshot card: Esc says no" $? "$out"
out=$(ask camera Return access)
echo "$out" | grep -q '"response":0'; check "camera question: Enter allows" $? "$out"

kill $BACKEND $KEEP 2>/dev/null
wait $BACKEND 2>/dev/null
echo "== $pass passed, $fail failed (pictures in $OUT)"
[ $fail = 0 ] || { echo "--- backend"; tail -20 "$TMP/backend.log"; echo "--- xdg-desktop-portal"; grep -v RealtimeKit "$TMP/xdp.log" | tail -10; }
pkill -P $$ 2>/dev/null
[ $fail = 0 ]
