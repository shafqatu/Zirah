#!/usr/bin/env bash
# Checks a release build before anything of it leaves the build VM
# (scripts/build.sh … --release / --release-test runs it, as root, in the VM;
# docs/design.md, "Release builds, keys and publishing"). Fails the build when
# anything isn't as a release must be:
#   - the start file (UKI) is signed with the release Secure Boot key and not
#     the development one; its PCR key is the release one, its command line
#     pins this /usr (usrhash=), its SBAT line carries the project address;
#   - /usr's verity signature is the release key's, over that same root hash;
#   - /usr holds the release public keys only (MOK certificate, verity.d,
#     the chip's PCR key, the update keyring, the ML-DSA key), the update
#     address in updates.conf and every transfer file, no dev account, no
#     serial auto-login, no "development" in os-release or /etc/issue, and
#     says it's a release (build-kind); its name and stage in os-release and
#     its update channel are scripts/release.conf's;
#   - every language Zirah is translated into can be chosen;
#   - the ESP has the release MOK certificate;
#   - no copy of any release private key anywhere in /usr, the ESP, the
#     initrd or the update files.
# Usage: release-check.sh OUTPUTDIR VERSION ARCH PUBDIR KEYDIR URL PROJECT KIND DEVDIR [STAGE CHANNEL NAME]
#   PUBDIR: keys/release (or keys/release-test); KEYDIR: the tmpfs with the
#   private keys (only read for the leak check); DEVDIR: the sealed profile
#   folder with the development certificate.
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "release-check.sh runs as root (in the build VM)" >&2; exit 1; }
OUT=$1 V=$2 ARCH=$3 PUB=$4 KEYS=$5 URL=$6 PROJECT=$7 KIND=$8 DEVDIR=$9
STAGE=${10-} CHANNEL=${11-} NAME=${12-}
export LC_ALL=C
fail=0
bad() { echo "  RELEASE CHECK FAILED: $*" >&2; fail=1; }
ok() { echo "  ok: $*"; }

T=$(mktemp -d /run/zirah-release-check.XXXXXX)
LOOP=""
cleanup() {
    for m in "$T/usr" "$T/esp"; do mountpoint -q "$m" 2> /dev/null && umount "$m"; done
    [ -n "$LOOP" ] && losetup -d "$LOOP" 2> /dev/null
    rm -rf "$T"
}
trap cleanup EXIT

UKI="$OUT/zirah_$V.efi"
IMG="$OUT/zirah_$V.raw"
shopt -s nullglob
usrf=("$OUT/zirah_$V.usr-$ARCH".*.raw)
verf=("$OUT/zirah_$V.usr-$ARCH-verity".*.raw)
sigf=("$OUT/zirah_$V.usr-$ARCH-verity-sig".*.raw)
shopt -u nullglob
[ -f "$UKI" ] && [ -f "$IMG" ] && [ ${#usrf[@]} = 1 ] && [ ${#verf[@]} = 1 ] && [ ${#sigf[@]} = 1 ] \
    || { echo "release-check: the build's files for $V aren't all in $OUT" >&2; exit 1; }
echo "Release check of Zirah $V ($ARCH, $KIND):"

CRT="$PUB/zirah-secureboot.crt"
DEVCRT="$DEVDIR/mkosi.crt"
crtfpr=$(openssl x509 -in "$CRT" -noout -fingerprint -sha256 | sed 's/.*=//; s/://g' | tr 'A-F' 'a-f')

# --- The start file
if sbverify --cert "$CRT" "$UKI" > /dev/null 2>&1; then ok "UKI signed with the release Secure Boot key"; else bad "the UKI isn't signed with the release key"; fi
if [ -f "$DEVCRT" ] && sbverify --cert "$DEVCRT" "$UKI" > /dev/null 2>&1; then bad "the UKI verifies with the DEVELOPMENT key"; fi
python3 -I - "$UKI" "$T" <<'PY'
import pefile, sys
pe = pefile.PE(sys.argv[1])
for s in pe.sections:
    name = s.Name.rstrip(b"\0").decode()
    if name in (".pcrpkey", ".pcrsig", ".cmdline", ".sbat", ".osrel", ".initrd"):
        open(sys.argv[2] + "/sec" + name, "wb").write(s.get_data()[:s.Misc_VirtualSize])
PY
roothash=$(tr -d '\0' < "$T/sec.cmdline" | tr ' ' '\n' | sed -n 's/^usrhash=//p')
[ -n "$roothash" ] && ok "UKI pins /usr: usrhash=${roothash:0:16}…" || bad "the UKI has no usrhash="
if [ -f "$T/sec.pcrpkey" ] && cmp -s <(tr -d '\0' < "$T/sec.pcrpkey") "$PUB/tpm2-pcr-public-key.pem"; then ok "UKI's PCR key is the release one"; else bad "the UKI's .pcrpkey isn't the release PCR key"; fi
if [ -s "$T/sec.pcrsig" ] && tr -d '\0' < "$T/sec.pcrsig" | grep -q '"sha256"'; then ok "UKI has a signed PCR 11 policy (.pcrsig)"; else bad "the UKI has no .pcrsig"; fi
if tr -d '\0' < "$T/sec.sbat" | grep -q "^zirah,.*,$V,$PROJECT\$"; then ok "SBAT line: $(tr -d '\0' < "$T/sec.sbat" | grep '^zirah,')"; else bad "no Zirah SBAT line with $PROJECT ($(tr -d '\0' < "$T/sec.sbat" | grep '^zirah,' || true))"; fi
if tr -d '\0' < "$T/sec.osrel" | grep -qi 'development\|(test'; then bad "the UKI's os-release says development: $(tr -d '\0' < "$T/sec.osrel" | grep PRETTY)"; else ok "UKI os-release: $(tr -d '\0' < "$T/sec.osrel" | sed -n 's/^PRETTY_NAME=//p')"; fi

# --- /usr's verity signature
json=$(tr -d '\0' < "${sigf[0]}")
sigroot=$(printf '%s' "$json" | sed -n 's/.*"rootHash" *: *"\([0-9a-f]*\)".*/\1/p')
sigfpr=$(printf '%s' "$json" | sed -n 's/.*"certificateFingerprint" *: *"\([0-9a-f]*\)".*/\1/p')
printf '%s' "$sigroot" > "$T/roothash"
printf '%s' "$json" | sed -n 's/.*"signature" *: *"\([A-Za-z0-9+\/=]*\)".*/\1/p' | base64 -d > "$T/rootsig" 2> /dev/null || true
[ "$sigroot" = "$roothash" ] && ok "verity signature is over the UKI's root hash" || bad "verity signature's root hash ($sigroot) isn't the UKI's ($roothash)"
[ "$sigfpr" = "$crtfpr" ] && ok "verity signature's certificate is the release one" || bad "verity signature names certificate $sigfpr, not the release one"
if openssl smime -verify -binary -inform DER -in "$T/rootsig" -content "$T/roothash" -nointern -certfile "$CRT" -CAfile "$CRT" -purpose any -out /dev/null > /dev/null 2>&1; then
    ok "verity signature verifies with the release certificate"
else bad "the verity signature doesn't verify with the release certificate"; fi

# --- What /usr holds
mkdir -p "$T/usr" "$T/esp"
mount -o ro,loop -t erofs "${usrf[0]}" "$T/usr"
U="$T/usr"
same() { cmp -s "$1" "$2" && ok "$3" || bad "$3: $1 isn't $2"; }
same "$U/share/zirah/secureboot/zirah-mok.der" "$PUB/zirah-mok.der" "MOK certificate is the release one"
same "$U/lib/verity.d/zirah.crt" "$CRT" "verity.d certificate is the release one"
same "$U/lib/systemd/tpm2-pcr-public-key.pem" "$PUB/tpm2-pcr-public-key.pem" "chip PCR public key is the release one"
same "$U/lib/systemd/import-pubring.gpg" "$PUB/import-pubring.gpg" "update keyring is the release one"
same "$U/lib/zirah/mldsa.d/zirah.pem" "$PUB/zirah-mldsa.pem" "ML-DSA key is the release one"
n=$(find "$U/lib/verity.d" "$U/lib/zirah/mldsa.d" -type f | wc -l)
[ "$n" = 2 ] && ok "no other verity.d or mldsa.d key" || bad "other keys in verity.d/mldsa.d: $(find "$U/lib/verity.d" "$U/lib/zirah/mldsa.d" -type f | tr '\n' ' ')"
[ "$(cat "$U/lib/zirah/build-kind" 2> /dev/null)" = "$KIND" ] && ok "build-kind: $KIND" || bad "build-kind is '$(cat "$U/lib/zirah/build-kind" 2> /dev/null)', not $KIND"
grep -qxF "BaseURL=$URL" "$U/lib/zirah/updates.conf" && ok "updates.conf: BaseURL=$URL" || bad "updates.conf: $(grep BaseURL "$U/lib/zirah/updates.conf")"
# The channel's address as the image works it out: BaseURL/CHANNEL/, or
# BaseURL with {channel} filled in (a GitHub release per arch and channel)
ch=$(sed -n 's/^Channel=//p' "$U/lib/zirah/updates.conf")
case "$URL" in *'{channel}'*) chanurl=$(printf '%s' "$URL" | sed "s|{channel}|$ch|g"); chanurl="${chanurl%/}/" ;; *) chanurl="${URL%/}/$ch/" ;; esac
for t in "$U"/lib/sysupdate.d/*.transfer "$U"/lib/sysupdate.addon-*.d/*.transfer; do
    p=$(sed -n 's/^Path=//p' "$t" | head -n 1)
    [ "$p" = "$chanurl" ] || bad "$(basename "$(dirname "$t")")/$(basename "$t"): Path=$p, not $chanurl"
done
grep -rl '@URL@' "$U"/lib/sysupdate.d "$U"/lib/sysupdate.addon-*.d > /dev/null 2>&1 && bad "a transfer file still says @URL@" || ok "every transfer file points at $chanurl"
F="$U/share/factory"
grep -q '^dev:' "$F/etc/passwd" && bad "the dev account is in /etc/passwd" || ok "no dev account"
[ ! -e "$F/home/dev" ] && [ ! -e "$U/lib/tmpfiles.d/zirah-dev-home.conf" ] && ok "no dev home folder" || bad "the dev home folder is there"
[ ! -e "$F/etc/systemd/system/serial-getty@.service.d/autologin.conf" ] && ok "no serial auto-login" || bad "the serial auto-login is there"
# A text login on a serial port only where there is one: PCs have console=ttyS0
# for the QEMU tests, and without the check agetty failed every 10 s all day on
# a PC without a serial port (0.9.10, the Acer)
[ -x "$U/libexec/zirah/zirah-serial-port" ] \
    && grep -qx 'ExecCondition=/usr/libexec/zirah/zirah-serial-port %I' "$U/lib/systemd/system/serial-getty@.service.d/zirah-port-check.conf" 2> /dev/null \
    && ok "serial login only where there is a serial port" || bad "serial-getty@ has no port check (zirah-port-check.conf, zirah-serial-port)"
# A file in the initrd, links followed (Zirah's initrd and the drivers' part
# are zstd cpio archives in the UKI's .initrd, after any microcode): exit 0
# when PATH, or what its links lead to, is a file in one of them
in_initrd() {
    python3 -I - "$T/sec.initrd" "$1" <<'PY'
import subprocess, sys
d = open(sys.argv[1], "rb").read()
files, links = set(), {}
i = d.find(b"\x28\xb5\x2f\xfd")
while i >= 0:
    out = subprocess.run(["zstd", "-dcq"], input=d[i:], capture_output=True).stdout
    p = out.find(b"070701")
    while 0 <= p and p + 110 <= len(out):
        try:
            f = [int(out[p + 6 + 8 * k:p + 14 + 8 * k], 16) for k in range(13)]
        except ValueError:
            p = out.find(b"070701", p + 6)
            continue
        mode, size, namesize = f[1], f[6], f[11]
        name = out[p + 110:p + 110 + namesize - 1].decode(errors="replace")
        while name.startswith(("./", "/")):
            name = name[1:] if name[0] == "/" else name[2:]
        q = (p + 110 + namesize + 3) & ~3
        if mode & 0o170000 == 0o120000:
            links[name] = out[q:q + size].decode(errors="replace")
        elif mode & 0o170000 == 0o100000:
            files.add(name)
        p = out.find(b"070701", (q + size + 3) & ~3)
    i = d.find(b"\x28\xb5\x2f\xfd", i + 4)
path = sys.argv[2].lstrip("/")
for _ in range(16):
    if path in files:
        sys.exit(0)
    if path not in links:
        sys.exit(1)
    t = links[path]
    path = t.lstrip("/") if t.startswith("/") else path.rpartition("/")[0] + "/" + t
sys.exit(1)
PY
}
# The initrd's udev quiet about the drivers the initrd doesn't carry
if in_initrd usr/lib/systemd/system/systemd-udevd.service.d/zirah-quiet-modules.conf
then ok "the initrd's udev is quiet about drivers the initrd doesn't carry"; else bad "the initrd has no systemd-udevd.service.d/zirah-quiet-modules.conf"; fi
# Linux's Wi-Fi rules readable in the initrd: mkosi puts cfg80211 there, which
# reads regulatory.db once, as it loads. That's Debian's link into
# /etc/alternatives, which only these links fill there; without them it
# failed (-2) and Wi-Fi kept the world's rules all day (0.9.11, the Acer)
if in_initrd usr/lib/firmware/regulatory.db && in_initrd usr/lib/firmware/regulatory.db.p7s
then ok "the initrd can read Linux's Wi-Fi rules (regulatory.db)"; else bad "the initrd has no etc/alternatives/regulatory.db links"; fi
# Intel's VMD in the initrd (x86-64): Zirah installed on an SSD behind it
# finds its own disk at the start only with vmd there (0.9.12)
if [ "$ARCH" = x86-64 ]; then
    kv=$(basename "$(find "$U/lib/modules" -mindepth 1 -maxdepth 1 -type d | head -n 1)")
    vmd=$(cd "$U/lib/modules/$kv" 2> /dev/null && find kernel/drivers/pci/controller -name 'vmd.ko*' | head -n 1)
    if [ -z "$vmd" ]; then bad "Linux $kv has no vmd driver"
    elif in_initrd "usr/lib/modules/$kv/$vmd"; then ok "the initrd has Intel VMD's driver ($vmd)"
    else bad "the initrd has no $vmd (KernelModulesInitrdInclude=/vmd\\.ko)"; fi
fi
grep -qi 'development\|(test' "$U/lib/os-release" && bad "os-release: $(grep PRETTY "$U/lib/os-release")" || ok "os-release: $(sed -n 's/^PRETTY_NAME=//p' "$U/lib/os-release")"
grep -qx "VERSION_ID=$V" "$U/lib/os-release" && ok "VERSION_ID=$V" || bad "VERSION_ID isn't $V"
if [ -n "$NAME" ]; then
    grep -qx "PRETTY_NAME=\"$NAME\"" "$U/lib/os-release" && ok "called $NAME" || bad "PRETTY_NAME isn't \"$NAME\" (scripts/release.conf)"
    st=$(sed -n 's/^ZIRAH_STAGE=//p' "$U/lib/os-release")
    [ "$st" = "$STAGE" ] && ok "stage: ${STAGE:-finished}" || bad "ZIRAH_STAGE is '$st', not '$STAGE'"
    grep -qxE 'ZIRAH_BUILT=20[0-9]{2}-[0-9]{2}-[0-9]{2}' "$U/lib/os-release" && ok "$(grep '^ZIRAH_BUILT=' "$U/lib/os-release")" || bad "os-release has no ZIRAH_BUILT (About's date)"
    [ "$ch" = "$CHANNEL" ] && ok "new computers follow $CHANNEL" || bad "updates.conf: Channel=$ch, not $CHANNEL"
    tr -d '\0' < "$T/sec.osrel" | grep -qx "PRETTY_NAME=\"$NAME\"" && ok "the UKI says $NAME" || bad "the UKI's os-release doesn't say $NAME"
fi
grep -qi 'development' "$F/etc/issue" && bad "/etc/issue: $(head -n 1 "$F/etc/issue")" || ok "/etc/issue: $(head -n 1 "$F/etc/issue")"
for stub in "$U"/lib/systemd/boot/efi/linux*.efi.stub; do
    grep -a -q "zirah,1,Zirah,zirah-uki,$V,$PROJECT" "$stub" && ok "stub's SBAT line has $PROJECT" || bad "$(basename "$stub")'s SBAT line"
done

# Every language Zirah speaks can be chosen: Welcome and Control Panel offer
# what the two SUPPORTED lists name as "xx_YY.UTF-8 UTF-8", and a sealed /usr
# can't have a language made later. On 19 Dec 2026 Hindi, Vietnamese, Filipino
# and Swahili were translated but couldn't be picked: glibc lists them
# without ".UTF-8".
made=$(localedef --list-archive "$U/lib/locale/locale-archive" 2> /dev/null || true)
offered=$(cat "$U/share/i18n/SUPPORTED" "$U/share/zirah/SUPPORTED" 2> /dev/null | sed -n 's/^\([a-z]\{2,3\}_[A-Z][A-Z]\)\.UTF-8 UTF-8$/\1/p' | sort -u)
missing="" n=0
for qm in "$U"/share/zirah/translations/zirah_*.qm; do
    l=$(basename "$qm" .qm); l=${l#zirah_}; n=$((n + 1)); good=""
    for c in $(grep -E "^$l(_|\$)" <<< "$offered" || true); do
        if grep -qx "$c.utf8" <<< "$made"; then good=1; break; fi
    done
    [ -n "$good" ] || missing="$missing $l"
done
if [ "$n" -lt 2 ]; then bad "no translations in /usr/share/zirah/translations"
elif [ -n "$missing" ]; then bad "translated, but can't be chosen:$missing (mkosi/mkosi.extra/usr/share/zirah/SUPPORTED)"
else ok "all $n languages Zirah speaks can be chosen"; fi

# --- Zirah's own programs hardened, and nothing more exposed than in the last
# release (scripts/release-audit, Rust, the standard library only): every
# program and library in usr/share/zirah/own-files.txt PIE, full RELRO, no
# text relocations, no writable and executable segment, no executable stack;
# the setuid/setgid programs, AppArmor modes and services' systemd-analyze
# scores compared with the last release's lists in scripts/release-baseline/
# ARCH (a new line, or a score more than 0.1 worse, fails). Built offline
# (cargo does nothing when it's up to date) as the VM user sudo came from, so
# their own builds can go on using the same folders (the checkout can't tell:
# root sees its files as root's through virtiofs).
HERE=$(cd "$(dirname "$0")" && pwd)
AUDIT=/var/tmp/zirah-release-audit-target/release/release-audit
if (cd / && runuser -u "${SUDO_USER:-root}" -- env CARGO_HOME=/var/tmp/zirah-cargo-home \
    cargo build --release --offline --quiet --manifest-path "$HERE/release-audit/Cargo.toml" \
    --target-dir /var/tmp/zirah-release-audit-target); then
    "$AUDIT" check "$U" --baseline "$HERE/release-baseline/$ARCH" || fail=1
else
    bad "scripts/release-audit doesn't build"
fi

# --- The ESP
LOOP=$(losetup -r -P --show -f "$IMG")
udevadm settle 2> /dev/null || true
mount -o ro -t vfat "${LOOP}p1" "$T/esp"
same "$T/esp/zirah-mok.der" "$PUB/zirah-mok.der" "the stick's ESP has the release MOK certificate"
same "$T/esp/EFI/Linux/zirah_$V.efi" "$UKI" "the ESP's start file is this UKI"

# --- No copy of a private key: a line from the middle of each one, and its
# DER bytes, looked for in /usr, the ESP, the initrd and the update files
: > "$T/pat"
for k in secureboot.key pcr-initrd.key mldsa.key updates-signing.asc; do
    [ -f "$KEYS/$k" ] || { bad "no $k in $KEYS to look for"; continue; }
    # The middle one of its full lines. Not an early line: an RSA key's first
    # lines are its modulus, which is public and which every signature that
    # carries the certificate has too (line 3 of the Secure Boot key showed up
    # in the /usr signature's base64 in 0.9.6, where it lined up by chance)
    awk 'length($0) == 64 && !/^-/ { l[++n] = $0 } END { if (n) print l[int((n + 1) / 2)] }' "$KEYS/$k" >> "$T/pat"
done
sed -i '/^$/d' "$T/pat"
[ "$(wc -l < "$T/pat")" -ge 4 ] || bad "couldn't take lines from the private keys"
if zstd -dc < "$T/sec.initrd" > "$T/initrd.cpio" 2> /dev/null || xz -dc < "$T/sec.initrd" > "$T/initrd.cpio" 2> /dev/null; then :; else cp "$T/sec.initrd" "$T/initrd.cpio"; fi
hits=$(grep -r -l -a -F -f "$T/pat" "$U" "$T/esp" "$T/initrd.cpio" "${verf[0]}" "${sigf[0]}" "$UKI" 2> /dev/null | head -n 5 || true)
[ -z "$hits" ] && ok "no private key text in /usr, the ESP, the initrd or the start file" || bad "private key text found in: $hits"
n=0
for k in secureboot.key pcr-initrd.key mldsa.key; do
    openssl pkey -in "$KEYS/$k" -outform DER 2> /dev/null | head -c 600 | tail -c 48 > "$T/der.$n"
    n=$((n + 1))
done
python3 -I - "$T" "$U" "$T/esp" "$T/initrd.cpio" "$UKI" <<'PY' || { bad "a private key's bytes are in the image"; keys_found=1; }
import glob, os, sys
needles = [open(f, "rb").read() for f in sorted(glob.glob(sys.argv[1] + "/der.*"))]
needles = [n for n in needles if len(n) >= 32]
if len(needles) < 3:
    sys.exit("  couldn't read the keys' bytes")
longest = max(len(n) for n in needles)
for top in sys.argv[2:]:
    paths = [top] if os.path.isfile(top) else (os.path.join(d, f) for d, _, fs in os.walk(top) for f in fs)
    for p in paths:
        if os.path.islink(p) or not os.path.isfile(p):
            continue
        try:
            with open(p, "rb") as f:
                prev = b""
                while True:
                    chunk = f.read(1 << 22)
                    if not chunk:
                        break
                    buf = prev + chunk
                    if any(n in buf for n in needles):
                        print("  found in " + p)
                        sys.exit(1)
                    prev = chunk[-longest:]
        except OSError:
            pass
PY
[ "${keys_found:-0}" = 0 ] && ok "no private key bytes either"

if [ $fail != 0 ]; then
    echo "Release check of $V FAILED: nothing is copied out." >&2
    exit 1
fi
echo "Release check of $V passed."
