#!/bin/bash
# Unit tests for Zirah's firmware pass (zirah-pass-tpm, firmware-pass-tpm.c)
# on a software TPM (swtpm) and a LUKS2 disk image, before any real start:
#
#   - the policy digest: as stored in the pass, as the formulas give it, as
#     the chip reaches it in a real policy session, and as an independent
#     implementation of the same formulas (Python) computes it
#   - the pass opens its key slot (no PIN, and at Strict with the PIN)
#   - refused: PCR 11 not a signed value, PCR 12 not zero, the counter moved
#     on, a copy of the header written back after the pass ended (also with
#     the counter deleted and defined again, and with the token hidden from
#     the end), Strict without the PIN or with a wrong one, another chip
#   - too many wrong PINs: the chip's lockout, then even the right PIN refused
#   - making a pass: refused while one exists, undone when it can't finish
#
# Needs root (cryptsetup on an image, a key file under /run), swtpm, tpm2-tools,
# cryptsetup, openssl, python3 and libtss2-tcti-swtpm. In Zirah's build VM:
#   sudo SWTPM_ROOT=/var/tmp/mha-ref/swroot bash firmware-pass-test.sh /path/to/zirah-pass-tpm
set -u
TOOL=${1:?usage: firmware-pass-test.sh ZIRAH-PASS-TPM}
# A copy built with the test hook that imitates IMA extending PCR 10 mid-session
# (ZIRAH_PASS_TEST_RACE in firmware-pass-tpm.c; never in Zirah's own builds)
HERE=$(cd "$(dirname "$0")" && pwd)
SWTPM_ROOT=${SWTPM_ROOT:-}
PORT=${PORT:-23210}
W=$(mktemp -d /var/tmp/fp-test.XXXXXX)
KEYDIR=/run/fp-test-$$
KEY=$KEYDIR/key
NV=0x0100fe21
export TPM2TOOLS_TCTI="swtpm:host=127.0.0.1,port=$PORT"

passed=0 failed=0
ok() { echo "PASS  $*"; passed=$((passed + 1)); }
bad() { echo "FAIL  $*"; failed=$((failed + 1)); }
check() { local name=$1; shift; if "$@"; then ok "$name"; else bad "$name"; fi; }

swtpm_run() {
    if [ -n "$SWTPM_ROOT" ]; then
        LD_LIBRARY_PATH="$SWTPM_ROOT/usr/lib/$(gcc -dumpmachine 2>/dev/null || echo aarch64-linux-gnu):$SWTPM_ROOT/usr/lib/$(gcc -dumpmachine 2>/dev/null || echo aarch64-linux-gnu)/swtpm" \
            "$SWTPM_ROOT/usr/bin/swtpm" "$@"
    else
        swtpm "$@"
    fi
}
tpm_start() {
    mkdir -p "$W/tpm"
    swtpm_run socket --tpm2 --tpmstate dir="$W/tpm" --server type=tcp,port=$PORT,bindaddr=127.0.0.1 \
        --ctrl type=tcp,port=$((PORT + 1)),bindaddr=127.0.0.1 --flags not-need-init,startup-clear \
        --daemon --pid file="$W/tpm.pid"
    for _ in $(seq 50); do tpm2_getcap properties-fixed >/dev/null 2>&1 && return 0; sleep 0.1; done
    echo "swtpm didn't start" >&2
    exit 2
}
tpm_stop() {
    [ -f "$W/tpm.pid" ] && kill "$(cat "$W/tpm.pid")" 2>/dev/null
    for _ in $(seq 50); do [ -f "$W/tpm.pid" ] && kill -0 "$(cat "$W/tpm.pid")" 2>/dev/null || break; sleep 0.1; done
    rm -f "$W/tpm.pid"
}
cleanup() { tpm_stop; rm -rf "$W" "$KEYDIR"; }
trap cleanup EXIT

# A start: the chip powered on afresh (PCRs zero), then PCR 11 as a Zirah
# start file leaves it on entering the initrd (here: one extend of our own)
UKI=$(printf 'a Zirah UKI' | sha256sum | cut -d' ' -f1)
# (shut down in order first: a chip that loses power without TPM2_Shutdown
# counts that as a failed authorisation, towards its lockout)
boot() { tpm2_shutdown -c 2>/dev/null; tpm_stop; tpm_start; tpm2_pcrextend 11:sha256="$UKI"; }

# Zirah's initrd PCR key signs PCR 11's policy digest for that start
# (systemd-measure's .pcrsig): PolicyPCR(PCR 11) from a zero digest
sign_pcr11() {
    tpm2_pcrread -Q sha256:11 -o "$W/pcr11.bin"
    python3 - "$W" <<'EOF'
import hashlib, sys
w = sys.argv[1]
v = open(w + '/pcr11.bin', 'rb').read()
assert len(v) == 32
H = lambda b: hashlib.sha256(b).digest()
open(w + '/pol.bin', 'wb').write(H(b'\0' * 32 + bytes.fromhex('0000017f') + bytes.fromhex('00000001000b03000800') + H(v)))
EOF
    openssl dgst -sha256 -sign "$W/pcr.key" -out "$W/sig.bin" "$W/pol.bin"
    python3 - "$W" > "$W/sig.json" <<'EOF'
import base64, json, sys
w = sys.argv[1]
print(json.dumps({'sha256': [{'pcrs': [11], 'pkfp': '00', 'pol': open(w + '/pol.bin', 'rb').read().hex(),
                              'sig': base64.b64encode(open(w + '/sig.bin', 'rb').read()).decode()}]}))
EOF
}

new_disk() {
    rm -f "$W/disk.img"
    truncate -s 40M "$W/disk.img"
    head -c 48 /dev/urandom | base64 | tr -d '\n' > "$W/mgmt.key"
    cryptsetup luksFormat -q --type luks2 --pbkdf pbkdf2 --pbkdf-force-iterations 1000 \
        --key-file "$W/mgmt.key" "$W/disk.img"
}
T() { "$TOOL" --tcti "swtpm:host=127.0.0.1,port=$PORT" --pcr-key "$W/pcr.pem" --pcr-sig "$W/sig.json" "$@"; }
make_pass() {   # make_pass [PIN] -> $slot, $count
    local out
    out=$(printf '%s\n' "${1:-}" | T make "$W/disk.img" --unlock-key-file "$W/mgmt.key" 2>&1)
    local rc=$?
    echo "  make: $out"
    slot=$(sed -n 's/^made: key slot \([0-9]*\), counter \([0-9]*\)$/\1/p' <<<"$out")
    count=$(sed -n 's/^made: key slot \([0-9]*\), counter \([0-9]*\)$/\2/p' <<<"$out")
    return $rc
}
make_pass_cred() {   # as zirah-disk-helper does it: the PIN as a credential, stdin empty
    mkdir -p "$W/creds"
    printf '%s' "$1" > "$W/creds/pass-pin"
    local out
    out=$(CREDENTIALS_DIRECTORY="$W/creds" T make "$W/disk.img" --unlock-key-file "$W/mgmt.key" </dev/null 2>&1)
    local rc=$?
    rm -rf "$W/creds"
    echo "  make: $out"
    slot=$(sed -n 's/^made: key slot \([0-9]*\), counter \([0-9]*\)$/\1/p' <<<"$out")
    count=$(sed -n 's/^made: key slot \([0-9]*\), counter \([0-9]*\)$/\2/p' <<<"$out")
    return $rc
}
unlock() {   # unlock [PIN lines...]; rc in $urc; the key file is checked and removed
    rm -rf "$KEYDIR"
    local pins=""
    [ $# -gt 0 ] && pins=$(printf '%s\n' "$@")
    out=$(printf '%s' "$pins" | T --pin-stdin unlock "$W/disk.img" "$KEY" 2>"$W/err")
    urc=$?
    echo "  unlock: rc=$urc out=$out $(tr '\n' ' ' < "$W/err")"
}
key_opens() { cryptsetup open --test-passphrase --key-slot "$slot" --key-file "$KEY" "$W/disk.img"; }
no_key() { [ ! -e "$KEY" ]; }
opened() { [ "$urc" = 0 ] && key_opens; }         # unlock gave a key, and it opens the pass's slot
refused() { [ "$urc" = "$1" ] && no_key; }        # unlock said no (with that exit code), and left no key file
pass_tokens() { cryptsetup luksDump "$W/disk.img" | grep -c 'zirah-firmware-pass'; }
counter_there() { tpm2_getcap handles-nv-index | grep -qi "${NV#0x}"; }

# The policy digest by an independent implementation of Part 3's formulas
indep() {
    local nvname
    nvname=$(tpm2_nvreadpublic "$NV" | sed -n 's/^ *name: *//p' | head -1)
    python3 - "$W" "$nvname" "$count" "$1" <<'EOF'
import hashlib, subprocess, sys
w, nvname, count, pin = sys.argv[1], bytes.fromhex(sys.argv[2]), int(sys.argv[3]), sys.argv[4] == 'yes'
H = lambda b: hashlib.sha256(b).digest()
mod = bytes.fromhex(subprocess.check_output(['openssl', 'rsa', '-pubin', '-in', w + '/pcr.pem', '-modulus', '-noout']).decode().strip().split('=')[1])
tpmt = bytes.fromhex('0001' '000b' '00060040' '0000' '0010' '0010') + (len(mod) * 8).to_bytes(2, 'big') + b'\0' * 4 + len(mod).to_bytes(2, 'big') + mod
keyname = bytes.fromhex('000b') + H(tpmt)
d = H(H(b'\0' * 32 + (0x16A).to_bytes(4, 'big') + keyname))                                              # PolicyAuthorize
d = H(d + (0x17F).to_bytes(4, 'big') + bytes.fromhex('00000001000b03001000') + H(b'\0' * 32))           # PolicyPCR 12 = 0
d = H(d + (0x149).to_bytes(4, 'big') + H(count.to_bytes(8, 'big') + b'\0\0' + b'\0\0') + nvname)        # PolicyNV ==
if pin:
    d = H(d + (0x16B).to_bytes(4, 'big'))                                                                # PolicyAuthValue
print(d.hex())
EOF
}

echo "== setup"
RACE_TOOL="$W/zirah-pass-tpm-race"
gcc -std=gnu11 -O2 -Wall -Wextra -DZIRAH_PASS_TEST_RACE=1 -o "$RACE_TOOL" "$HERE/../zirah-pass-tpm.c" "$HERE/../firmware-pass-tpm.c" || { echo "the test copy didn't build" >&2; exit 2; }
tpm_start
# The storage root key as systemd-tpm2-setup makes it (TCG's template: ECC P-256, noDA)
SRK_ATTRS='fixedtpm|fixedparent|sensitivedataorigin|userwithauth|noda|restricted|decrypt'
tpm2_createprimary -Q -C o -g sha256 -G ecc256:aes128cfb -a "$SRK_ATTRS" -c "$W/srk.ctx"
tpm2_evictcontrol -Q -C o -c "$W/srk.ctx" 0x81000001
openssl genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$W/pcr.key"
openssl pkey -in "$W/pcr.key" -pubout -out "$W/pcr.pem"
boot
sign_pcr11

echo "== a pass without a PIN"
new_disk
make_pass
check "make: a pass is made" [ $? = 0 -a -n "$slot" -a -n "$count" ]
d=$(T digest "$W/disk.img" 2>&1); rc=$?
echo "$d" | sed 's/^/  /'
check "policy digest: stored = formula = the chip's own session" [ $rc = 0 ]
stored=$(sed -n 's/^stored=//p' <<<"$d")
indep=$(indep no)
echo "  python: $indep"
check "policy digest: an independent implementation (Python) agrees" [ -n "$stored" -a "$indep" = "$stored" ]
unlock
check "unlock: the key file is written, its key slot named" [ $urc = 0 -a "$out" = "$slot" -a -f "$KEY" ]
check "unlock: the key opens the pass's key slot" key_opens
check "unlock: the key file is 0400, in a tmpfs" [ "$(stat -c %a "$KEY")" = 400 -a "$(stat -f -c %T "$KEYDIR")" = tmpfs ]
check "unlock: a key file that's there already isn't overwritten" sh -c "! printf '' | '$TOOL' --tcti swtpm:host=127.0.0.1,port=$PORT --pcr-key '$W/pcr.pem' --pcr-sig '$W/sig.json' unlock '$W/disk.img' '$KEY' >/dev/null 2>&1"
rm -rf "$KEYDIR"
"$TOOL" --tcti "swtpm:host=127.0.0.1,port=$PORT" --pcr-key "$W/pcr.pem" --pcr-sig "$W/sig.json" unlock "$W/disk.img" /var/tmp/fp-key >/dev/null 2>&1
check "unlock: no key file outside /run's tmpfs" [ ! -e /var/tmp/fp-key ]
rm -f /var/tmp/fp-key
s0=$slot c0=$count
make_pass; r=$?
slot=$s0 count=$c0
check "make: refused while a pass exists" [ $r = 1 ]

echo "== PCR 11 and PCR 12"
tpm2_pcrextend 11:sha256="$(printf 'disk opened' | sha256sum | cut -d' ' -f1)"
unlock
check "refused: PCR 11 moved on (after the disk is open: zirah-pcr-close)" refused 1
boot; tpm2_pcrextend 11:sha256="$UKI"
unlock
check "refused: PCR 11 isn't a value Zirah's key signed (another start file)" refused 1
boot
cp "$W/sig.json" "$W/sig.good"
openssl genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out "$W/other.key"
openssl dgst -sha256 -sign "$W/other.key" -out "$W/sig.bin" "$W/pol.bin"
python3 -c "import base64,json,sys; w=sys.argv[1]; print(json.dumps({'sha256':[{'pcrs':[11],'pol':open(w+'/pol.bin','rb').read().hex(),'sig':base64.b64encode(open(w+'/sig.bin','rb').read()).decode()}]}))" "$W" > "$W/sig.json"
unlock
check "refused: PCR 11's signature not made with Zirah's key" refused 1
cp "$W/sig.good" "$W/sig.json"
tpm2_pcrextend 12:sha256="$(printf 'a command line' | sha256sum | cut -d' ' -f1)"
unlock
check "refused: PCR 12 isn't zero (something added to the start)" refused 1
boot
unlock
check "a normal start still opens it" opened

echo "== the counter"
tpm2_nvincrement -Q -C "$NV" "$NV"
unlock
check "refused: the counter moved on by one" refused 1
o=$(T end "$W/disk.img"); rc=$?
echo "$o" | sed 's/^/  /'
ended_all() { [ "$rc" = 0 ] && grep -q '^counter=ended' <<<"$o" && grep -q '^wiped=yes' <<<"$o" && [ "$(pass_tokens)" = 0 ] && ! counter_there; }
check "end: counter moved on and deleted, key slot and token gone" ended_all
o=$(T end "$W/disk.img"); rc=$?
nothing_left() { [ "$rc" = 0 ] && grep -q '^present=no' <<<"$o"; }
check "end with nothing there: nothing to do" nothing_left

echo "== a copy of the header"
new_disk; boot
make_pass; c1=$count
cryptsetup luksHeaderBackup "$W/disk.img" --header-backup-file "$W/hdr.copy"
boot
T end "$W/disk.img" >/dev/null
cryptsetup luksHeaderRestore -q "$W/disk.img" --header-backup-file "$W/hdr.copy"
check "  (the copy brings the pass's token back)" [ "$(pass_tokens)" -ge 1 ]
unlock
check "refused: the header copy written back after the pass ended" refused 1
python3 -c "import hashlib,sys; open(sys.argv[1],'wb').write(hashlib.sha256(b'Zirah firmware pass counter').digest())" "$W/mark.bin"
tpm2_nvdefine -Q "$NV" -C o -s 8 -a "nt=counter|authread|authwrite|no_da" -L "$W/mark.bin"
tpm2_nvincrement -Q -C "$NV" "$NV"
v=$(tpm2_nvread -C "$NV" -s 8 "$NV" | od -An -tx1 | tr -d ' \n')
echo "  pass's value $c1, counter defined again: $((16#$v))"
check "a counter deleted and defined again (looking exactly like Zirah's) starts above the pass's value" [ "$((16#$v))" -gt "$c1" ]
unlock
check "refused: the header copy with the counter defined again" refused 1
tpm2_nvundefine -Q -C o "$NV"

echo "== the token hidden from the end"
new_disk; boot
make_pass; c2=$count
check "  (a new pass's counter is above every earlier one)" [ "$c2" -gt "$c1" ]
cryptsetup luksHeaderBackup "$W/disk.img" --header-backup-file "$W/hdr.copy2"
id=$(cryptsetup luksDump "$W/disk.img" | sed -n 's/^ *\([0-9]*\): zirah-firmware-pass$/\1/p' | head -1)
cryptsetup token remove --token-id "$id" "$W/disk.img"
boot
o=$(T end "$W/disk.img"); echo "$o" | sed 's/^/  /'
check "end: the counter ends even without the token" grep -q '^counter=ended' <<<"$o"
cryptsetup luksHeaderRestore -q "$W/disk.img" --header-backup-file "$W/hdr.copy2"
unlock
check "refused: the copy taken before the token was hidden" refused 1

echo "== Strict (a PIN)"
new_disk; boot
tpm2_dictionarylockout -Q -s -n 5 -t 600 -l 600
tpm2_dictionarylockout -Q -c
make_pass_cred 123456
check "make: a pass with the PIN (given as a credential)" [ $? = 0 ]
d=$(T digest "$W/disk.img" 2>&1)
check "policy digest at Strict: stored = formula = the chip's own session" [ $? = 0 ]
check "policy digest at Strict: the independent implementation agrees" [ "$(indep yes)" = "$(sed -n 's/^stored=//p' <<<"$d")" ]
unlock
check "refused: no PIN" refused 3
unlock 654321
check "refused: a wrong PIN" refused 3
unlock 111111 123456
check "a wrong PIN, then the right one (asked again)" opened
tpm2_dictionarylockout -Q -c
unlock 000001 000002 000003
check "three wrong PINs: refused" refused 3
unlock 000004 000005 000006
check "more wrong PINs: the chip locks out" refused 4
unlock 123456
check "locked out: the right PIN is refused too" refused 4
tpm2_dictionarylockout -Q -c
unlock 123456
check "lockout cleared: the right PIN opens it" opened

echo "== making a pass that can't finish"
new_disk; boot
echo "wrong-management-key-0123456789abcdef0123456789" > "$W/bad.key"
out=$(printf '\n' | T make "$W/disk.img" --unlock-key-file "$W/bad.key" 2>&1); rc=$?
echo "  make: $out"
check "make with the wrong management key fails" [ $rc = 2 ]
check "  and leaves no counter" sh -c "! tpm2_getcap handles-nv-index | grep -qi '${NV#0x}'"
check "  and no key slot or token" [ "$(cryptsetup luksDump "$W/disk.img" | grep -c ': luks2')" = 1 -a "$(pass_tokens)" = 0 ]

echo "== a pass from before the counter (a marker token on a slot of its own)"
new_disk; boot
printf 'an-older-pass-0123456789abcdef' > "$W/old.key"
cryptsetup luksAddKey -q --pbkdf pbkdf2 --pbkdf-force-iterations 1000 --key-file "$W/mgmt.key" "$W/disk.img" "$W/old.key"
echo '{"type":"zirah-firmware-pass","keyslots":["1"],"made":"1","boot":"x"}' > "$W/old.json"
cryptsetup token import --json-file "$W/old.json" "$W/disk.img"
unlock
check "unlock leaves an older pass alone" refused 1
o=$(T end "$W/disk.img"); rc=$?
echo "$o" | sed 's/^/  /'
old_gone() { [ "$rc" = 0 ] && grep -q '^slots=1$' <<<"$o" && [ "$(pass_tokens)" = 0 ] && [ "$(cryptsetup luksDump "$W/disk.img" | grep -c ': luks2')" = 1 ]; }
check "end removes an older pass's slot and token" old_gone

echo "== PCRs changing during the session (IMA measuring modules while the initrd runs)"
R() { "$RACE_TOOL" --tcti "swtpm:host=127.0.0.1,port=$PORT" --pcr-key "$W/pcr.pem" --pcr-sig "$W/sig.json" "$@"; }
race_unlock() {   # race_unlock N,STAGE [PIN]: unlock with PCR 10 extended mid-session the first N times
    rm -rf "$KEYDIR"
    local pins=""
    [ $# -gt 1 ] && pins=$(printf '%s\n' "$2")
    local t0=$(date +%s%N)
    out=$(printf '%s' "$pins" | ZIRAH_PASS_TEST_RACE=$1 R --pin-stdin unlock "$W/disk.img" "$KEY" 2>"$W/err")
    urc=$?
    ms=$(( ($(date +%s%N) - t0) / 1000000 ))
    tries=$(grep -c 'trying again' "$W/err")
    echo "  unlock ($1): rc=$urc retries=$tries ${ms}ms $(grep -v 'trying again' "$W/err" | tr '\n' ' ')"
}
lockouts() { tpm2_getcap properties-variable | sed -n 's/^ *TPM2_PT_LOCKOUT_COUNTER: *//p'; }
new_disk; boot
make_pass
race_unlock 5,policy
check "PCR 10 extended in 5 sessions (after PolicyPCR): opens on the 6th" opened
check "  (5 retries, no more)" [ "$tries" = 5 ]
race_unlock 3,unseal
check "PCR 10 extended before 3 unseals: opens on the 4th" opened
check "  (3 retries)" [ "$tries" = 3 ]
race_unlock 40,policy
check "PCRs changing in every session: refused after 30 tries" refused 1
check "  (29 retries, then it stops)" [ "$tries" = 29 ]
tpm2_pcrextend 11:sha256="$(printf 'another start file' | sha256sum | cut -d' ' -f1)"
race_unlock 5,policy
check "a real PCR 11 mismatch: refused at once, even while PCRs change" refused 1
check "  (no retries)" [ "$tries" = 0 ]
new_disk; boot
tpm2_dictionarylockout -Q -c
make_pass_cred 246810
before=$(lockouts)
race_unlock 4,unseal 246810
after=$(lockouts)
echo "  lockout counter: $before before, $after after"
check "Strict: PCR 10 extended before 4 unseals: opens with the PIN typed once" opened
check "  (4 retries; the PIN asked once: stdin had one line)" [ "$tries" = 4 ]
check "  (the dictionary-attack counter didn't move)" [ -n "$before" -a "$before" = "$after" ]
race_unlock 2,policy 135799
after2=$(lockouts)
echo "  lockout counter after a wrong PIN: $after2"
check "Strict: a wrong PIN with PCR changes: refused, counted once" refused 3
check "  (the counter moved by exactly one)" [ "$((after2))" = "$((after + 1))" ]

echo "== another chip"
make_pass
tpm2_evictcontrol -Q -C o -c 0x81000001
tpm2_createprimary -Q -C o -g sha256 -G rsa2048:aes128cfb -a "$SRK_ATTRS" -c "$W/srk2.ctx"
tpm2_evictcontrol -Q -C o -c "$W/srk2.ctx" 0x81000001
unlock
check "refused: another storage root key (another chip)" refused 1

echo
echo "$passed passed, $failed failed"
[ "$failed" = 0 ]
