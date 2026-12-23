#!/bin/sh
# check-in-guest.sh: the doors in Linux boxes' walls, checked on a Zirah test
# machine (QEMU), as the person, in their session (Zirah Terminal, or ssh with
# the session's DBUS_SESSION_BUS_ADDRESS and XDG_RUNTIME_DIR).
#
# Before: make-debs.sh's two .debs installed with zirah-apps-box install (so
# the box "debian-apps" has Quillmate and tally); the sign-in page
# (signin-server.py) running on the Mac; for the walls between boxes a second
# box OTHER= (a Lockers box with Quillmate and tally in it too, its sign-in kept).
#   sh check-in-guest.sh [MADEUP]      MADEUP: madeup.c built for this machine
#                                       (the .deb's /usr/bin/tally, copied out)
# SIGNIN_SERVER=http://10.0.2.2:PORT when the sign-in page isn't on 8765.
# Prints PASS/FAIL lines; exits 1 if anything failed.
set -u
box=${BOX:-debian-apps}
other=${OTHER:-}
madeup=${1:-./madeup}
uid=$(id -u)
pass=0
fail=0
ok() { pass=$((pass + 1)); echo "PASS $*"; }
bad() { fail=$((fail + 1)); echo "FAIL $*"; }
# (zirah-box run passes none of this shell's variables into the box: env does)
signin=${SIGNIN_SERVER:-http://10.0.2.2:8765}
inbox() { b=$1; shift; zirah-box run "$b" env SIGNIN_SERVER="$signin" "$@"; }
doors() { busctl --user call org.zirah.BoxDoors /org/zirah/BoxDoors org.zirah.BoxDoors "$@"; }
# (busctl shows a string's quotes as \": the JSON as it is)
state() { doors State | sed 's/^s "//; s/"$//; s/\\"/"/g'; }

echo "== the box's doors"
words=$(/usr/libexec/zirah/zirah-box-doors ready "$box")
case $words in
*"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$uid/zirah-doors/bus"*BROWSER=/usr/local/bin/xdg-open*) ok "ready: $words" ;;
*) bad "ready: '$words'" ;;
esac
inbox "$box" sh -c 'readlink /run/user/$(id -u)/bus; ls -l /usr/local/bin/xdg-open' || bad "the doors aren't in the box"
# The doors folder is read-only in the box, even to its root, and can't be made writable
inbox "$box" sh -c "touch /run/user/$uid/zirah-doors/planted" 2>/dev/null && bad "the box wrote into its doors folder" || ok "the doors folder is read-only in the box"
podman exec --user root "$box" sh -c "mount -o remount,rw,bind /run/user/$uid/zirah-doors && touch /run/user/$uid/zirah-doors/planted" 2>/dev/null \
    && bad "the box's root made its doors folder writable" || ok "the box's root can't make it writable"

echo "== 1. web links out: what is refused"
for u in 'file:///etc/passwd' 'file:///home' 'http://localhost:631/' 'http://localhost./' 'http://a.localhost/' 'http://127.1/' \
    'http://127.0.0.1:9/' 'http://[::1]/' 'http://[::ffff:127.0.0.1]/' 'http://0x7f000001/' 'http://2130706433/' 'http://0177.0.0.1/' \
    'http://0.0.0.0:8080/' 'javascript:alert(1)' 'data:text/html,hi' 'ftp://example.org/' 'zirah-settings://network' \
    'mailto:a@example.org' 'smb://server/share' "$(printf 'http://example.org/\nfile:///etc')" 'http://exa mple.org/'; do
    if inbox "$box" quillmate --raw-open "$u" >/dev/null 2>&1; then bad "opened $u"; else ok "refused $(printf %s "$u" | tr '\n' ' ')"; fi
done
long=$(head -c 40000 /dev/zero | tr '\0' a)
if inbox "$box" quillmate --raw-open "https://example.org/?$long" >/dev/null 2>&1; then bad "opened a 40 KB link"; else ok "refused a 40 KB link"; fi
# Not through the in-box xdg-open either: anything but http(s) stays inside the box
if inbox "$box" xdg-open file:///etc/hostname >/dev/null 2>&1; then bad "xdg-open file:// worked (it must stay in the box)"; else ok "xdg-open file:// stayed in the box"; fi

echo "== 1. web links out: one that opens (the browser shows the made-up page)"
if inbox "$box" quillmate --raw-open "$signin/done"; then ok "opened $signin/done"; else bad "a web link didn't open"; fi
sleep 2
doors Doors s "$box" | grep -q '10.0.2.2' && ok "the box page lists the host" || bad "Doors doesn't list 10.0.2.2"

echo "== 2a. a return port (tally login)"
log=$(mktemp)
inbox "$box" tally login >"$log" 2>&1 &
tally=$!
sleep 4
state=$(sed -n 's/.*state=\([0-9a-f]*\).*/\1/p' "$log" | head -n 1)
[ -n "$state" ] || bad "tally gave no state: $(cat "$log")"
ss -ltn | grep -q '127.0.0.1:53682' && ok "the return port is open on 127.0.0.1:53682" || bad "no return port"
ss -ltn | grep -E '(0\.0\.0\.0|\*|\[::\]):53682' && bad "the return port listens beyond this computer"
state | grep -q '"port":53682' && ok "the top bar's light knows it" || bad "State has no port"
# From another box, through its network: never
if [ -n "$other" ]; then
    for ip in 10.0.2.2 169.254.1.2 127.0.0.1; do
        if inbox "$other" quillmate --get "$ip" 53682 /callback 2>/dev/null | grep -q 'HTTP/'; then bad "box $other reached the port at $ip"; else ok "box $other can't reach it at $ip"; fi
    done
fi
# The wrong state is turned away by tally itself; then the right one, from this computer's own program
"$madeup" --get 127.0.0.1 53682 "/callback?code=madeup-test-code&state=wrong" | grep -q '400' && ok "a wrong state was turned away" || bad "wrong state"
# The gate: nothing of the browser's goes in, only a visit to a page, and what comes back can't run
gate=$("$madeup" --req 127.0.0.1 53682 'GET /callback?code=x&state=wrong HTTP/1.1\r\nHost: localhost:53682\r\nCookie: other-page=secret-cookie\r\nAuthorization: Basic eDp5\r\nSec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: document\r\n\r\n')
seen=$(inbox "$box" tally last)
case $seen in *secret-cookie*|*Authorization*) bad "the browser's cookie or password got into the box: $seen" ;; *"Host: localhost:53682"*) ok "only the visit itself got in (no cookie, no password)" ;; *) bad "tally saw: $seen" ;; esac
printf '%s' "$gate" | grep -q "Content-Security-Policy: sandbox" && ok "the page came back sandboxed" || bad "no sandbox on the page: $gate"
printf '%s' "$gate" | grep -qi '^Set-Cookie' && bad "a cookie came back from the box"
"$madeup" --req 127.0.0.1 53682 'GET /callback HTTP/1.1\r\nSec-Fetch-Mode: no-cors\r\nSec-Fetch-Dest: script\r\n\r\n' | grep -q '^HTTP/1.1 403' && ok "a page's script can't load it" || bad "a script load got through"
"$madeup" --req 127.0.0.1 53682 'POST /callback HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc' | grep -q '^HTTP/1.1 405' && ok "nothing can be sent to it (POST)" || bad "a POST got through"
# Visits the app turned away (the wrong state above) leave the door open: only the real sign-in ends it
sleep 22
ss -ltn | grep -q '127.0.0.1:53682' && ok "visits the app turned away didn't close the door" || bad "a turned-away visit closed the door early"
"$madeup" --get 127.0.0.1 53682 "/callback?code=madeup-test-code&state=$state" | grep -q '200' && ok "the sign-in came back into the box" || bad "the sign-in didn't come back"
wait "$tally" && ok "tally signed in: $(tail -n 1 "$log")" || bad "tally: $(tail -n 3 "$log")"
sleep 17
ss -ltn | grep -q ':53682' && bad "the port stayed open after the sign-in" || ok "the port closed after the sign-in"
inbox "$box" tally secret | grep -q 'madeup-test-code' && ok "tally kept it in its box's keyring" || bad "tally's secret isn't there"

if [ -n "$other" ]; then
    echo "== 2a. two boxes asking for one port: neither gets it"
    inbox "$box" env TALLY_PORT=53685 tally login >/dev/null 2>&1 &
    sleep 4
    inbox "$other" env TALLY_PORT=53685 tally login >/dev/null 2>&1 &
    sleep 4
    ss -ltn | grep -q ':53685' && bad "port 53685 stayed open with two boxes asking for it" || ok "two boxes asked for 53685: it closed for both"
    zirah-box run "$box" pkill -f 'tally login' 2>/dev/null; zirah-box run "$other" pkill -f 'tally login' 2>/dev/null
fi

echo "== 2a. a return port that nobody uses closes by 5 minutes (Close it now: at once)"
inbox "$box" env TALLY_PORT=53683 tally login >/dev/null 2>&1 &
sleep 4
id=$(state | sed -n 's/.*"id":"\([^"]*\)".*"port":53683.*/\1/p')
[ -n "$id" ] && doors ClosePort s "$id" >/dev/null
sleep 2
ss -ltn | grep -q ':53683' && bad "Close it now left it open" || ok "Close it now closed it"
inbox "$box" env TALLY_PORT=53684 tally login >/dev/null 2>&1 &
sleep 30
ss -ltn | grep -q ':53684' || bad "a port closed early (before the box stopped listening)"
echo "   (waiting 5 minutes for the limit)"
sleep 275
ss -ltn | grep -q ':53684' && bad "a port stayed open past 5 minutes" || ok "the port closed at 5 minutes"

echo "== 2b. a link of the app's own kind (quillmate://)"
inbox "$box" quillmate >/dev/null 2>&1
qstate=$(inbox "$box" sh -c 'cat ~/.local/state/quillmate/state')
grep -q 'x-scheme-handler/quillmate;' ~/.local/share/applications/org.zirah.BoxLinks.desktop && ok "Apps in your Linux boxes takes quillmate://" || bad "no host handler for quillmate://"
grep -l 'x-scheme-handler/quillmate' ~/.local/share/applications/zirah-box-*.desktop 2>/dev/null && bad "a box app's own entry still claims quillmate://"
# (browsers find handlers through GIO, which reads mimeapps.list, not the entry's MimeType)
grep -q '^x-scheme-handler/quillmate=org.zirah.BoxLinks.desktop;' "${XDG_CONFIG_HOME:-$HOME/.config}/mimeapps.list" 2>/dev/null &&
    ok "the browser can find it (mimeapps.list)" || bad "mimeapps.list doesn't name the router for quillmate://"
/usr/libexec/zirah/zirah-box-doors link "quillmate://auth/done?code=madeup-quill-code&state=$qstate" && ok "the link went to the box" || bad "the link didn't go"
sleep 4
inbox "$box" quillmate secret | grep -q 'madeup-quill-code' && ok "Quillmate signed in and kept it" || bad "Quillmate's secret isn't there"
if [ -n "$other" ]; then
    # Two boxes have Quillmate: a link whose state neither sent is never guessed; the person is asked
    /usr/libexec/zirah/zirah-box-doors link "quillmate://auth/done?code=madeup-stray-code&state=not-sent-by-anyone" >/dev/null 2>&1
    card=$(state | sed -n 's/.*"id":"\(c[0-9]*\)".*"kind":"which".*/\1/p')
    [ -n "$card" ] && ok "a link that two boxes could take asked which box" || bad "a stray link went to a box without asking"
    [ -n "$card" ] && doors Answer ss "$card" "" >/dev/null
    sleep 2
    for b in "$box" "$other"; do
        inbox "$b" quillmate secret 2>/dev/null | grep -q 'madeup-stray-code' && bad "the stray link reached $b"
    done
    # The other box's Quillmate signs in too: its own state takes the link to it, not to this box
    inbox "$other" quillmate >/dev/null 2>&1
    ostate=$(inbox "$other" sh -c 'cat ~/.local/state/quillmate/state')
    /usr/libexec/zirah/zirah-box-doors link "quillmate://auth/done?code=madeup-other-code&state=$ostate" >/dev/null 2>&1
    sleep 4
    inbox "$other" quillmate secret | grep -q 'madeup-other-code' && ok "the other box's state took its link to $other" || bad "$other didn't get its own sign-in"
    inbox "$box" quillmate secret | grep -q 'madeup-other-code' && bad "$other's sign-in reached $box"
fi
for u in 'http://example.org/' 'file:///etc/passwd' 'zirah-settings://x' 'nosuchapp://x'; do
    /usr/libexec/zirah/zirah-box-doors link "$u" >/dev/null 2>&1 && bad "link took $u" || ok "link refused $u"
done

echo "== 3. the keyring's walls"
inbox "$box" quillmate peek && ok "the box sees only its own keyring" || bad "the box saw more"
if [ -n "$other" ]; then
    theirs=$(inbox "$other" quillmate secret | sed -n 's/^quillmate: \(\/[^ ]*\) = .*/\1/p' | head -n 1)
    if [ -n "$theirs" ]; then
        inbox "$box" env PEEK="$theirs" quillmate peek | grep -q 'WRONG' && bad "the box read $other's item" || ok "the box can't read $other's item $theirs"
    fi
fi
folder=$(ls -d "/run/user/$uid/zirah-box-doors/$box".* | head -n 1)
busctl --address="unix:path=$folder/bus" call org.freedesktop.secrets /org/freedesktop/secrets org.freedesktop.Secret.Service \
    SearchItems 'a{ss}' 0 >/dev/null 2>&1 && bad "a host program read the box's keyring on its bus" || ok "a host program on the box's bus is refused"
busctl --user get-property org.freedesktop.secrets /org/freedesktop/secrets org.freedesktop.Secret.Service Collections | grep -q 'box_' &&
    bad "the host keyring shows a box's collection" || ok "the host keyring doesn't show box collections"

echo "== 4. no recommended packages"
inbox "$box" cat /etc/apt/apt.conf.d/90zirah-no-recommends | grep -q 'Install-Recommends "false"' && ok "apt leaves recommends out" || bad "no apt setting"
inbox "$box" dpkg -s fonts-dejavu-extra >/dev/null 2>&1 && bad "a recommended package came in" || ok "Quillmate's recommends stayed out"
cat ~/.local/state/zirah/lockers-left-out.json 2>/dev/null && echo

echo "== $pass passed, $fail failed"
rm -f "$log"
[ "$fail" -eq 0 ]
