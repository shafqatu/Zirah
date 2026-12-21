#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# "Check for viruses" tried for real, with its walls: run it in a terminal on a test machine,
# signed in, with the add-on and the list there (not part of `make tests`). About 20 seconds.
# The "viruses" are the test file every checker knows by agreement (make-samples.py).
#   trial.sh            as root it also looks at the engine's walls from outside
set -u
here=$(cd "$(dirname "$0")" && pwd)
sock=/run/zirah-virus-engine.sock
work=$(mktemp -d /var/tmp/virus-trial.XXXXXX)
bad=0
trap 'rm -rf "$work"' EXIT
check() { if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "WRONG $1: $2, not $3"; bad=1; fi; }
python3 "$here/make-samples.py" "$work/s"
cd "$work/s" || exit 1

# ---- what it says about each file ----
python3 "$here/engine-trial.py" --socket $sock "test virus.com" fine.zip inside.zip "twice inside.zip" notes.txt \
    "locked (secret).zip" "locked (secret).zip:secret" "locked (secret).zip:wrong" film.mkv "broken off.zip" > "$work/said" 2>&1 || { cat "$work/said"; exit 1; }
word() { awk -v n="$2" '$0 ~ n { print $2 }' "$work/said" | sed -n "${3:-1}p"; }
check "the test virus is known" "$(word x 'test virus.com')" known
check "a fine archive" "$(word x ' fine.zip')" clean
check "in an archive" "$(word x ' inside.zip')" known
check "in an archive in an archive" "$(word x 'twice inside.zip')" known
check "a note" "$(word x 'notes.txt')" clean
check "over 2 GB" "$(word x 'film.mkv')" big
check "locked, then with its password, then with a wrong one" "$(grep 'locked (secret)' "$work/said" | awk '{print $2}' | sort | xargs)" "known locked password"
grep -E "hello|ready" "$work/said" | sed 's/^/      /'

# ---- two at a time for each person ----
python3 - "$sock" <<'P'
import socket, sys
held = []
for i in range(3):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET); s.settimeout(20)
    try:
        s.connect(sys.argv[1]); held.append(s); m = s.recv(100)
    except OSError as e:
        m = str(e).encode()
    print(("ok    " if bool(m.startswith(b"hello")) == (i < 2) else "WRONG ") + f"check {i + 1} at once: {m.decode()[:40] or 'turned away'}")
P

# ---- its walls, from outside ----
if [ "$(id -u)" = 0 ]; then
    python3 -c 'import socket,time
s=socket.socket(socket.AF_UNIX,socket.SOCK_SEQPACKET); s.connect("'$sock'"); s.recv(100); time.sleep(9)' &
    for _ in $(seq 30); do p=$(pgrep -x zirah-virus-en | head -1); [ -n "$p" ] && break; sleep 0.2; done
    sleep 1
    check "a user of its own" "$(stat -c %u /proc/$p | awk '{ print ($1 >= 61184 && $1 <= 65519) ? "yes" : "no" }')" yes
    check "no rights" "$(awk '/^Cap(Eff|Prm|Bnd|Amb)/ { print $2 }' /proc/$p/status | sort -u)" 0000000000000000
    check "no new rights, calls filtered" "$(awk '/^NoNewPrivs|^Seccomp:/ { print $2 }' /proc/$p/status | xargs)" "1 2"
    check "AppArmor" "$(cat /proc/$p/attr/current | tr -d '\0')" "zirah.virus-engine (enforce)"
    check "no network" "$(nsenter -t $p -n ls /sys/class/net 2>/dev/null | wc -l; [ "$(readlink /proc/$p/ns/net)" != "$(readlink /proc/1/ns/net)" ] && echo own)" "$(printf '%s\nown' "$(nsenter -t $p -n ls /sys/class/net 2>/dev/null | wc -l)")"
    check "  only the one that goes nowhere" "$(tail -n +3 /proc/$p/net/dev | awk '{ print $1 }' | xargs)" "lo:"
    check "none of anyone's files" "$(ls -A /proc/$p/root/home /proc/$p/root/root /proc/$p/root/media 2>/dev/null | grep -v '^/proc\|^$' | xargs)" ""
    check "/var is only the list" "$(ls /proc/$p/root/var /proc/$p/root/var/lib 2>/dev/null | grep -v '^/proc\|^$' | sort | xargs)" "zirah-viruslist lib tmp"
    check "it can't write to the list" "$(nsenter -t $p -m touch /var/lib/zirah-viruslist/x 2>&1 | grep -c 'Read-only')" 1
    wait
fi
[ $bad = 0 ] && echo "All as it should be." || { echo "Something is wrong."; exit 1; }
