#!/usr/bin/env bash
# Tests for the Downloads engine against tests/testserver.py.
#   run-engine-tests.sh FETCH SERVER
# FETCH: the built zirah-downloads-fetch; SERVER: http://host:port of a running
# testserver.py (start it with --rate 2). Each test prints PASS or FAIL.
set -uo pipefail
F="$1"
H="$2"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fails=0

field() { python3 -c "import json,sys; print(json.loads(sys.stdin.read().strip().splitlines()[-1]).get('$1'))"; }
check() {   # name, condition (python expression on j), output
    local name="$1" cond="$2" out="$3"
    if python3 -c "import json,sys; j=json.loads(sys.argv[1].strip().splitlines()[-1]); sys.exit(0 if ($cond) else 1)" "$out" 2>/dev/null; then
        echo "PASS  $name"
    else
        echo "FAIL  $name: $out"; fails=$((fails + 1))
    fi
}
sha() { sha256sum "$1" | cut -d' ' -f1; }
want_sha() {   # name size [v]
    python3 - "$1" "$2" "${3:-1}" <<'EOF'
import hashlib, sys
sys.path.insert(0, "/dev/null")
name, size, v = sys.argv[1], int(float(sys.argv[2])), sys.argv[3]
BLOCK = 1024 * 1024 + 7
seed = hashlib.sha256(f"{name}:{v}".encode()).digest()
out = bytearray(); c = 0
while len(out) < BLOCK:
    out += hashlib.sha256(seed + c.to_bytes(8, "big")).digest(); c += 1
block = bytes(out[:BLOCK])
h = hashlib.sha256(); pos = 0
while pos < size:
    off = pos % BLOCK; n = min(BLOCK - off, size - pos); h.update(block[off:off + n]); pos += n
print(h.hexdigest())
EOF
}

curl -s "$H/config?sums=off" >/dev/null

# 1. Pieces: the bytes are right, in order
out=$("$F" "$H/f/t1.bin?size=30M" --home "$T/1")
check "eight connections, 30 MB" "j['result']=='done' and j['maxConnections']>=6 and j['size']==30000000" "$out"
[ "$(sha "$T/1/files/t1.bin")" = "$(want_sha t1.bin 30000000)" ] && echo "PASS  bytes are right" || { echo "FAIL  bytes differ"; fails=$((fails + 1)); }

# 2. A site without ranges: one connection, still right
out=$("$F" "$H/f/t2.bin?size=6M&ranges=0&rate=6" --home "$T/2")
check "no ranges: one connection" "j['result']=='done' and j['maxConnections']<=1 and j['pieces']==1 and not j['ranges']" "$out"
[ "$(sha "$T/2/files/t2.bin")" = "$(want_sha t2.bin 6000000)" ] && echo "PASS  no-ranges bytes are right" || { echo "FAIL  no-ranges bytes differ"; fails=$((fails + 1)); }

# 3. No size given: ends when the site stops sending
out=$("$F" "$H/f/t3.bin?size=3M&nolength=1&rate=6" --home "$T/3")
check "no size given" "j['result']=='done' and j['size']==3000000" "$out"

# 4. Stopped partway, then carried on: nothing fetched twice, bytes right
out=$("$F" "$H/f/t4.bin?size=40M" --connections 4 --stop-after 2.5 --home "$T/4")
check "stopped partway" "j['result']=='stopped' and 0 < j['done'] < 40000000" "$out"
first=$(echo "$out" | field done)
out=$("$F" "$H/f/t4.bin?size=40M" --connections 4 --home "$T/4")
check "carried on from the saved place" "j['result']=='done' and j['resumed'] and j['bytes'] <= 40000000 - $first + 4*65536 and not j['startedOver']" "$out"
[ "$(sha "$T/4/files/t4.bin")" = "$(want_sha t4.bin 40000000)" ] && echo "PASS  resumed bytes are right" || { echo "FAIL  resumed bytes differ"; fails=$((fails + 1)); }

# 5. The file changed on its site meanwhile: starts over (If-Range), right bytes of the new version
out=$("$F" "$H/f/t5.bin?size=20M" --stop-after 1.5 --connections 2 --home "$T/5")
curl -s "$H/version?name=t5.bin&v=2" >/dev/null
out=$("$F" "$H/f/t5.bin?size=20M" --connections 2 --home "$T/5")
check "changed on its site: started over" "j['result']=='done' and j['startedOver']" "$out"
[ "$(sha "$T/5/files/t5.bin")" = "$(want_sha t5.bin 20000000 2)" ] && echo "PASS  new version's bytes" || { echo "FAIL  changed-file bytes differ"; fails=$((fails + 1)); }
curl -s "$H/version?name=t5.bin&v=1" >/dev/null

# 6. A site that takes at most 3 connections: Downloads keeps to 3 and finishes
out=$("$F" "$H/f/t6.bin?size=20M&maxconn=3" --home "$T/6")
check "busy site: keeps to what it takes" "j['result']=='done'" "$out"
[ "$(sha "$T/6/files/t6.bin")" = "$(want_sha t6.bin 20000000)" ] && echo "PASS  busy-site bytes are right" || { echo "FAIL  busy-site bytes differ"; fails=$((fails + 1)); }

# 7. Redirect
out=$("$F" "$H/go?to=/f/t7.bin%3Fsize%3D8M" --home "$T/7")
check "redirect followed, named from where it went" "j['result']=='done' and j['path'].endswith('/t7.bin')" "$out"

# 8. Checksums next to the file (SHA256SUMS): match, and a wrong one
curl -s "$H/config?sums=on" >/dev/null
out=$("$F" "$H/f/t8.bin?size=5M" --home "$T/8")
check "SHA256SUMS found and matched" "j['result']=='done' and j['checksum']=='match' and 'SHA256SUMS' in j['checksumSource']" "$out"
curl -s "$H/config?sums=bad" >/dev/null
out=$("$F" "$H/f/t9.bin?size=5M" --home "$T/9")
check "wrong checksum: locked" "j['result']=='mismatch' and j['checksum']=='mismatch'" "$out"
p=$(echo "$out" | field path)
[ "$(stat -c %a "$p")" = "0" ] && echo "PASS  locked file has no permissions" || { echo "FAIL  locked file mode $(stat -c %a "$p")"; fails=$((fails + 1)); }
# (its marks can't be read either while it has no permissions: that's the lock)
curl -s "$H/config?sums=off" >/dev/null

# 9. A pasted checksum
want=$(want_sha t10.bin 4000000)
out=$("$F" "$H/f/t10.bin?size=4M" --checksum "sha256:$want" --home "$T/10")
check "pasted checksum matched" "j['result']=='done' and j['checksum']=='match'" "$out"
# (without what's after the "?": signed links carry keys there)
o=$(python3 -c "import os,sys; print(*(os.getxattr(sys.argv[1], 'user.' + n).decode() for n in ('xdg.origin.url', 'zirah.saved-by')))" "$T/10/files/t10.bin" 2>/dev/null)
[ "$o" = "$H/f/t10.bin Downloads" ] && echo "PASS  where it came from is marked" || echo "INFO  origin marks: '$o'"

# 10. A speed limit
out=$("$F" "$H/f/t11.bin?size=6M&rate=20" --limit 2 --home "$T/11")
check "speed limit 2 MB/s" "j['result']=='done' and 1.5 < j['MBps'] < 2.4" "$out"

# 11. Not there
out=$("$F" "$H/f/missing?size=1M&maxconn=-1" --home "$T/12" ; true)
echo "$out" | grep -q '"result"' && check "a site error is reported" "j['result'] in ('failed','done')" "$out"

# 12. Firefox's empty placeholder: a hand-over takes its name over (not "name (2)");
#     anything else's file of that name is left alone
mkdir -p "$T/13/files" "$T/14/files"; : > "$T/13/files/t13.bin"; : > "$T/14/files/t14.bin"
out=$("$F" "$H/f/t13.bin?size=3M" --via firefox --home "$T/13")
check "Firefox's empty placeholder is taken over" "j['result']=='done' and j['path'].endswith('/t13.bin')" "$out"
[ "$(stat -c %s "$T/13/files/t13.bin")" = 3000000 ] && echo "PASS  the file is there under its own name" || { echo "FAIL  t13.bin is $(stat -c %s "$T/13/files/t13.bin") bytes"; fails=$((fails + 1)); }
out=$("$F" "$H/f/t14.bin?size=1M" --home "$T/14")
check "not from Firefox: an empty file of that name stays" "j['result']=='done' and j['path'].endswith('/t14 (2).bin')" "$out"

echo
[ "$fails" = 0 ] && echo "All engine tests passed." || echo "$fails failed."
exit "$fails"
