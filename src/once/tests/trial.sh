#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# "Open it just this once" tried for real: run it in a terminal on a test machine, signed in
# (not part of `make tests`: it needs the desktop, Podman and the internet). About a minute;
# longer the first time, when the Debian copy is made.
#   trial.sh [PACKAGE.deb]     a package that needs parts from Debian, to try that way too
set -u
run=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/zirah-once
place=${XDG_DATA_HOME:-$HOME/.local/share}/zirah/once
work=$(mktemp -d "$HOME/once-trial.XXXXXX")
bad=0
trap 'zirah-once throw all >/dev/null 2>&1; rm -rf "$work"' EXIT
check() { if [ "$2" = "$3" ]; then echo "ok    $1"; else echo "WRONG $1: $2, not $3"; bad=1; fi; }
has() { case "$2" in *"$3"*) echo "ok    $1";; *) echo "WRONG $1: no $3 in: $2"; bad=1;; esac; }
field() { python3 -c 'import json,sys
d=json.load(open(sys.argv[1])); v=d.get(sys.argv[2]); print(" ".join(sorted(t["name"] for t in v)) if sys.argv[2]=="tried" else v)' "$run/$1.json" "$2" 2>/dev/null; }
# opens a file and waits until it's open (or has failed)
open_it() { id=$(zirah-once open "$1") || { echo "WRONG $1 was refused"; bad=1; return 1; }
    for _ in $(seq 1 600); do state=$(field "$id" state); [ "$state" = starting ] || break; sleep 0.2; done
    check "$(basename "$1") opens" "$state" open; }
say() { python3 -c 'import socket,sys
s=socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sys.argv[1]); s.send(sys.argv[2].encode()+b"\n"); s.recv(50)' "$run/$id.sock" "$1"; sleep 1.5; }
reaches() { podman exec "zirah-once-$id" timeout 5 bash -c 'echo > /dev/tcp/1.1.1.1/443' 2>/dev/null && echo yes || echo no; }

echo private > "$work/mine.txt"
cat > "$work/tries.sh" <<'X'
#!/bin/bash
timeout 5 bash -c 'echo > /dev/tcp/1.1.1.1/443' && echo "out 1.1.1.1"
timeout 5 bash -c 'echo > /dev/tcp/2606:4700:4700::1111/443' && echo "out v6"
getent hosts once-trial.example && echo "out name"
cat ~/once-trial.*/mine.txt ~/.ssh/* ~/.config/zirah/once.json && echo "saw files"
[ -S "/run/user/$(id -u)/bus" ] && echo "saw the bus"
echo made > ~/Downloads/made.txt; echo ended > ~/ended
X
open_it "$work/tries.sh" && {
    for _ in $(seq 1 100); do [ -e "$place/$id/home/ended" ] && break; sleep 0.1; done
    sleep 1
    check "nothing gets out, nothing is seen" "$(podman exec "zirah-once-$id" bash -c 'bash ~/Downloads/tries.sh' 2>/dev/null)" ""
    tried=$(field "$id" tried)
    has "an address tried is noted" "$tried" 1.1.1.1
    has "an IPv6 address tried is noted" "$tried" 2606:4700:4700::1111
    has "a name tried is noted" "$tried" once-trial.example
    check "offline at first" "$(reaches)" no
    say online;  check "\"Let it go online\"" "$(reaches)" yes
    say offline; check "offline again" "$(reaches)" no
    check "what carried it has ended" "$(pgrep -u "$(id -u)" -c pasta)" 0
}
if [ -n "${1-}" ]; then
    open_it "$1" && check "a package with parts fetched is offline" "$(reaches)" no
fi
zirah-once throw all
for _ in $(seq 1 100); do ls "$run"/*.sock >/dev/null 2>&1 || break; sleep 0.1; done; sleep 0.5
check "no locker left" "$(cd "$place" && ls -d */ 2>/dev/null)" ""
check "no box left" "$(podman ps -a --format '{{.Names}}' | grep zirah-once-)" ""
check "nothing running" "$(systemctl --user list-units --no-legend --plain 'app-zirah-once-*')" ""
check "nothing kept" "$(ls "$HOME/Downloads/made.txt" "$HOME/ended" 2>/dev/null)" ""
[ $bad = 0 ] && echo "All right." || echo "Something is wrong."
exit $bad
