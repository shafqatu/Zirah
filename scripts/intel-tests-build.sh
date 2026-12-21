#!/bin/bash
# The inside half of scripts/intel-tests.sh: mkosi runs it as its build script, in the
# root an Intel image's programs are compiled in. Results go to the compile folder's
# test-results. Nothing here goes in an image.
set -uo pipefail
B="$BUILDDIR/zirah"; H="$BUILDDIR/zirah-hooks"; R="$BUILDDIR/test-results"
rm -rf "$R"; mkdir -p "$R"
# The version the programs there were compiled with, or everything would compile again
V=$(sed -n 's/^ZIRAH_VERSION:[A-Z]*=//p' "$B/CMakeCache.txt" 2> /dev/null); V=${V:-0.0.0}
say() { echo "[$(date +%T)] $*"; }
conf() { cmake -G Ninja -S "$SRCDIR/zirah" -B "$1" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr \
    -DZIRAH_VERSION=$V -DZIRAH_BRANDING_DIR="$SRCDIR/branding" "${@:2}" > "$R/configure-$(basename "$1").log" 2>&1 || { tail -30 "$R/configure-$(basename "$1").log"; exit 1; }; }
J=$(awk '/MemAvailable/ { j = int($2 / 1700000); print (j < 1 ? 1 : j) }' /proc/meminfo); [ "$J" -gt "$(nproc)" ] && J=$(nproc)
say "configure, then $J compiles at a time"
conf "$B"
mapfile -t all < <(cd "$B" && ninja -t targets all | sed -n 's/^zirah-\([a-z0-9-]*\)-tests: .*/\1/p' | sort -u)
[ -n "${ONLY_TESTS:-}" ] && read -ra all <<< "${ONLY_TESTS//,/ }"
plain=(); hooked=no
for n in "${all[@]}"; do [ "$n" = passwords ] && hooked=yes || plain+=("zirah-$n-tests"); done
# Programs to put over the sealed ones in a test machine
(cd "$B" && ninja --quiet -j "$J" zirah-windows-wall zirah-once-wall zirah-windows zirah-keyring 2>&1 | grep -E 'error|FAILED' | head)
mkdir -p "$R/bin"; for x in zirah-windows-wall zirah-once-wall zirah-windows zirah-keyring; do f=$(find "$B" -name $x -type f -perm -u+x | head -1); [ -n "$f" ] && strip -o "$R/bin/$x" "$f"; done; chmod -R a+rX "$R"
say "programs built"
[ "${PROGRAMS_ONLY:-}" = 1 ] && exit 0
say "building ${#all[@]}: ${all[*]}"
[ ${#plain[@]} = 0 ] || (cd "$B" && ninja --quiet -k 0 -j "$J" "${plain[@]}" 2>&1 | grep -E 'error|FAILED|warning: ' | head -60)
say "built the plain ones"
if [ $hooked = yes ]; then
  conf "$H" -DZIRAH_KEYRING_TEST_HOOKS=ON "-DZIRAH_ONLY=keyring;passwords"
  (cd "$H" && ninja --quiet -k 0 -j "$J" zirah-keyring zirah-passwords zirah-passwords-tests 2>&1 | grep -E 'error|FAILED' | head -20)
  say "built Passwords' ones"
fi
run() {
  local n=$1 d=$B bin h s=$SECONDS args=() rc
  [ "$n" = passwords ] && d=$H
  bin=$(find "$d" -path "$d/qtpriv" -prune -o -name "zirah-$n-tests" -type f -perm -u+x -print -quit)
  [ -n "$bin" ] || { echo "$n NOT BUILT" > "$R/$n.said"; return; }
  h=$(mktemp -d /home/tester.XXXXXX); chmod 755 "$h"; : > "$R/$n.log"
  case "$n" in
    cast) args=(units) ;;
    mail) sh "$SRCDIR/zirah/mail/tests/make-samples.sh" "$h/samples" > "$R/$n.log" 2>&1 && args=("$h/samples") ;;
  esac
  chown -R 1000:1000 "$h"; chmod 700 "$h"
  (cd "$h" && HOME="$h" XDG_RUNTIME_DIR="$h" QT_QPA_PLATFORM=offscreen USER=tester LOGNAME=tester \
     timeout 5400 setpriv --reuid=1000 --regid=1000 --clear-groups dbus-run-session -- "$bin" "${args[@]}") >> "$R/$n.log" 2>&1 < /dev/null
  rc=$?
  if [ $rc = 0 ]; then echo "$n passed ($((SECONDS - s)) s)"; else echo "$n FAILED rc=$rc ($((SECONDS - s)) s)"; fi > "$R/$n.said"
  say "$(cat "$R/$n.said")"; rm -rf "$h"
}
# A room like a real machine's: a home folder in /home, a name, this machine's own network, Zirah's settings
mkdir -p /home/tester/.config; chown -R 1000:1000 /home/tester; [ -e /etc/hostname ] || echo zirah > /etc/hostname
grep -q '^tester:' /etc/passwd || echo 'tester:x:1000:1000::/home/tester:/bin/sh' >> /etc/passwd
python3 -I - <<'P' || say "no local network"
import fcntl, socket, struct
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
f = struct.unpack('16sH', fcntl.ioctl(s, 0x8913, struct.pack('16sH14s', b'lo', 0, b''))[:18])[1]
fcntl.ioctl(s, 0x8914, struct.pack('16sH14s', b'lo', f | 1, b''))
P
cp -r "$SRCDIR/zirah/.beside/." "$SRCDIR/"
for n in travel-kills travel passwords "${all[@]}"; do
  case " ${all[*]} " in *" $n "*) ;; *) continue ;; esac
  [ -e "$R/$n.started" ] && continue; : > "$R/$n.started"
  while [ "$(jobs -rp | wc -l)" -ge "${T:-4}" ]; do wait -n; done
  run "$n" &
done
wait
if [ -n "${PACK:-}" ]; then
  P=$R/pack; mkdir -p $P/lib
  for d in travel keyring; do (cd "$BUILDDIR" && find zirah/$d \( -path '*autogen*' -o -path '*qtpriv*' \) -prune -o -type f -perm -u+x -size +4k -print) | while read -r f; do
    [ "$(head -c4 "$BUILDDIR/$f" | tail -c3)" = ELF ] || continue; mkdir -p "$P/work/build/$(dirname "$f")"; strip -o "$P/work/build/$f" "$BUILDDIR/$f"; done; done
  mkdir -p $P/work/src/zirah; cp -r "$SRCDIR/zirah/keyring" "$SRCDIR/zirah/travel" $P/work/src/zirah/
  cp -L /usr/lib/x86_64-linux-gnu/libQt6Test.so.6 $P/lib/; tar -C $P -czf $R/pack.tgz .; rm -rf $P; say "packed"
fi
say "done: $(cat "$R"/*.said | grep -c ' passed') passed, $(cat "$R"/*.said | grep -vc ' passed') not"
cat "$R"/*.said | grep -v ' passed'
chmod -R a+rX "$R"
exit 0
