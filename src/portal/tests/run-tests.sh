#!/bin/bash
# Tests for xdg-desktop-portal-zirah's D-Bus and PipeWire code, without a
# screen: a private session bus, PipeWire and WirePlumber in a throwaway
# runtime folder, zirah-portal-testbackend (the real portal code with a drawn
# picture and scripted answers) and zirah-portal-testclient playing an app,
# first calling the backend directly, then through Debian's xdg-desktop-portal.
#
#   tests/run-tests.sh BUILD_DIR      (BUILD_DIR/portal holds the test programs)
#
# Needs: dbus-daemon, pipewire, wireplumber, xdg-desktop-portal. Nothing of the
# person's own is touched: HOME and the runtime folder are temporary.
set -u
BUILD=${1:?build dir}
BIN="$BUILD/portal"
HERE=$(cd "$(dirname "$0")/.." && pwd)

if [ -z "${PORTAL_TESTS_INNER:-}" ]; then
    TMP=$(mktemp -d /tmp/zirah-portal-tests.XXXXXX)
    chmod 700 "$TMP"
    mkdir -p "$TMP/home/.config" "$TMP/home/.local/state" "$TMP/run"
    chmod 700 "$TMP/run"
    export PORTAL_TESTS_INNER=1 TMP
    export HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home/.config" XDG_STATE_HOME="$TMP/home/.local/state"
    export XDG_RUNTIME_DIR="$TMP/run" XDG_CURRENT_DESKTOP=Zirah
    unset WAYLAND_DISPLAY DISPLAY PIPEWIRE_REMOTE
    dbus-run-session -- "$0" "$@"
    status=$?
    # The document portal (started by xdg-desktop-portal) may still be leaving its mount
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
check() {   # check NAME CONDITION-EXIT-STATUS DETAIL
    if [ "$2" = 0 ]; then pass=$((pass + 1)); echo "ok   $1"; else fail=$((fail + 1)); echo "FAIL $1: $3"; fi
}
json() { python3 -c "import json,sys; d=json.loads(sys.argv[1]); print(eval(sys.argv[2], {}, {'d': d}))" "$1" "$2"; }

pipewire >"$TMP/pipewire.log" 2>&1 &
PW=$!
for _ in $(seq 50); do [ -S "$XDG_RUNTIME_DIR/pipewire-0" ] && break; sleep 0.1; done
wireplumber >"$TMP/wireplumber.log" 2>&1 &
WP=$!
sleep 1

BACKEND_PID=
start_backend() {
    stop_backend
    "$BIN/zirah-portal-testbackend" "$@" >"$TMP/backend.out" 2>"$TMP/backend.err" &
    BACKEND_PID=$!
    for _ in $(seq 50); do grep -q '^ready' "$TMP/backend.out" 2>/dev/null && return 0; sleep 0.1; done
    echo "backend didn't start:"; cat "$TMP/backend.err"; return 1
}
stop_backend() {
    [ -n "$BACKEND_PID" ] && kill "$BACKEND_PID" 2>/dev/null && wait "$BACKEND_PID" 2>/dev/null
    BACKEND_PID=
}
client() { "$BIN/zirah-portal-testclient" "$@" 2>>"$TMP/client.err"; }
last_ask() { grep '^ask ' "$TMP/backend.out" | tail -1 | cut -c5-; }
asks() { grep -c '^ask ' "$TMP/backend.out"; }

echo "== the backend, called directly"
start_backend --fake-screenshot-app
out=$(client cast --direct --seconds 3)
check "window share streams frames" $? "$out"
[ "$(json "$out" 'd["size"]')" = "[640, 480]" ]; check "window share is the window's size" $? "$out"
[ "$(json "$out" 'd["stream"]["source_type"]')" = "2" ]; check "window stream says it's a window" $? "$out"
ask=$(last_ask)
[ "$(json "$ask" 'd["windows"]')" = "['window:7']" ]; check "protected windows are never offered" $? "$ask"
[ "$(json "$ask" 'd["app"]["name"]')" = "Meetly" ]; check "the app is named from its id" $? "$ask"
[ -n "$(json "$ask" 'd["app"]["exe"]')" ]; check "the asking program is found from the request path" $? "$ask"
fps=$(json "$out" 'round(d["frames"] / d["seconds"])')
echo "     ($fps frames a second, format $(json "$out" 'd["format"]'), centre pixel $(json "$out" 'd["centre"]'))"

out=$(client cast --direct --seconds 2 --types 1)
check "screen share streams frames" $? "$out"
[ "$(json "$out" 'd["size"]')" = "[1280, 720]" ] && [ "$(json "$out" 'd["stream"]["position"]')" = "[0, 0]" ]
check "screen share has the screen's size and place" $? "$out"

out=$(client cast --direct --seconds 6 --stop-after 2)
check "Stop() ends the share and the session says Closed" $? "$out"

stop_backend
start_backend --answer deny
out=$(client cast --direct --expect-denied)
check "Don't allow answers 1 (cancelled)" $? "$out"

start_backend --gone-after 30 --pick window
out=$(client cast --direct --seconds 6 --min-frames 10 --expect-closed)
check "the session closes when the window does" $? "$out"

start_backend --resize-after 20 --pick window
out=$(client cast --direct --seconds 4)
[ "$(json "$out" 'd["size"]')" = "[800, 600]" ] && [ "$(json "$out" 'd["formats"] >= 2')" = "True" ]
check "a resized window is offered at its new size" $? "$out"

start_backend --fake-screenshot-app
out=$(client screenshot --direct)
[ "$(json "$out" 'd["image"]')" = "[1280, 720]" ]; check "screenshot (after the card) is the whole screen" $? "$out"
out=$(client screenshot --direct --interactive)
[ "$(json "$out" 'd["image"]')" = "[320, 200]" ]; check "interactive screenshot comes from Zirah Screenshot's area" $? "$out"
out=$(client pickcolor --direct)
[ "$(json "$out" 'd["color"]')" = "[0.25, 0.5, 0.75]" ]; check "PickColor hands over the picked colour" $? "$out"
out=$(client access --direct)
[ "$(json "$out" 'd["choices"]')" = "[['remember', 'true'], ['quality', 'high']]" ]
check "an Access question is answered with its choices" $? "$out"

echo "== Always allow"
start_backend --rule allow --pick screen
client cast --direct --seconds 1 --min-frames 1 --types 3 >/dev/null
before=$(asks)
out=$(client cast --direct --seconds 2 --types 3)
[ "$(asks)" = "$before" ] && [ "$(json "$out" 'd["size"]')" = "[1280, 720]" ]
check "an always-allowed program gets what it saw last, without asking" $? "asks $before → $(asks); $out"
grep -q '"allow"' "$XDG_CONFIG_HOME/zirah/screen-apps.json"; check "the choice is kept in screen-apps.json" $? "$(cat "$XDG_CONFIG_HOME/zirah/screen-apps.json")"
python3 - "$XDG_STATE_HOME/zirah/screen-apps-history.json" <<'EOF' >/dev/null
import json, sys
h = json.load(open(sys.argv[1]))["org.example.Meetly"]
assert h["what"] == "screen" and h["last"]["output"] == "TEST-1" and h["exe"]
EOF
check "what it saw is noted for Control Panel" $? "$(cat "$XDG_STATE_HOME/zirah/screen-apps-history.json")"
before=$(asks)
cp "$BIN/zirah-portal-testclient" "$TMP/impostor"
out=$("$TMP/impostor" cast --direct --seconds 1 --min-frames 1 --types 3 2>/dev/null)
[ "$(asks)" != "$before" ]; check "another program using the same app id is asked again" $? "asks $before → $(asks)"

echo "== through xdg-desktop-portal"
rm -f "$XDG_CONFIG_HOME/zirah/screen-apps.json"
mkdir -p "$TMP/portals"
cp "$HERE/data/zirah.portal" "$TMP/portals/"
# With XDG_DESKTOP_PORTAL_DIR set, xdg-desktop-portal reads its .conf from there too
cp "$HERE/data/zirah-portals.conf" "$TMP/portals/"
start_backend --frontend /usr/libexec/xdg-desktop-portal --fake-screenshot-app
out=$(client cast --direct --seconds 1 2>&1)
echo "$out" | grep -q 'Only xdg-desktop-portal'; check "only xdg-desktop-portal may call the backend" $? "$out"
XDG_DESKTOP_PORTAL_DIR="$TMP/portals" /usr/libexec/xdg-desktop-portal --replace >"$TMP/xdp.log" 2>&1 &
XDP=$!
wait_name org.freedesktop.portal.Desktop
# It owns its name a moment before every portal is on it
for _ in $(seq 100); do
    gdbus introspect --session -d org.freedesktop.portal.Desktop -o /org/freedesktop/portal/desktop 2>/dev/null | grep -q org.freedesktop.portal.ScreenCast && break
    sleep 0.1
done
out=$(client cast --seconds 3 --persist 2)
check "an app shares a window through the portal and reads it through its PipeWire fd" $? "$out"
[ "$(json "$out" 'd["restore"]')" = "True" ]; check "persist mode 2 gets a restore token" $? "$out"
out=$(client cast --seconds 6 --stop-after 2 --types 1)
check "Stop() reaches the app as Session.Closed" $? "$out"
out=$(client screenshot)
[ "$(json "$out" 'd["image"]')" = "[1280, 720]" ]; check "screenshot through the portal" $? "$out"
out=$(client screenshot --interactive)
[ "$(json "$out" 'd["image"]')" = "[320, 200]" ]; check "interactive screenshot through the portal" $? "$out"
out=$(client pickcolor)
[ "$(json "$out" 'd["color"]')" = "[0.25, 0.5, 0.75]" ]; check "PickColor through the portal" $? "$out"
before=$(asks)
out=$(client access)
check "the camera portal's question is answered" $? "$out"
echo "     (camera question asked through the card: $([ "$(asks)" != "$before" ] && last_ask | python3 -c 'import json,sys; print(json.load(sys.stdin)["title"])' || echo no))"

kill $XDP 2>/dev/null
stop_backend
kill $WP $PW 2>/dev/null
wait 2>/dev/null
echo "== $pass passed, $fail failed"
if [ $fail -gt 0 ]; then
    echo "--- backend stderr"; tail -20 "$TMP/backend.err"
    echo "--- client stderr"; tail -20 "$TMP/client.err"
    echo "--- xdg-desktop-portal"; tail -20 "$TMP/xdp.log" 2>/dev/null
fi
[ $fail = 0 ]
