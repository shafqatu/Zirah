#!/usr/bin/env bash
# Zirah's update folder for any static web host (docs/design.md, "Release
# builds, keys and publishing"). Nothing is uploaded: this makes the folder,
# signs and checks it, and says how to upload it.
#
#   scripts/publish.sh add TARGET VERSION [CHANNEL]
#       Adds a release build's update set (out/<target>-release/updates/VERSION/:
#       /usr, its verity files, the start file, zirah_VERSION.json and the
#       version's add-ons) to out/publish/<arch>/<CHANNEL>/ (stable by default,
#       or beta), signs the channel's SHA256SUMS with the release keys from the
#       mounted key image (GnuPG: SHA256SUMS.gpg, ML-DSA-65: SHA256SUMS.mldsa),
#       checks every signature and checksum in it, and writes out/publish/MANIFEST.txt.
#       TARGET: arm64 or x86-64 (meaning <arch>-sealed), or a whole target
#       such as x86-64-sealed-hardware.
#       An add-on that came out byte for byte the same as the version
#       before's is carried over (its .json names the earlier files; nothing
#       uploaded again), add-ons under 20 MB come as .xz only, and only the
#       two newest versions stay, plus scripts/release.conf's SteppingStone
#       (the others are withdrawn).
#   scripts/publish.sh withdraw ARCH VERSION [CHANNEL]
#       Takes VERSION (and its add-ons) out of that channel again (not the
#       SteppingStone, and not add-on files a later version still uses).
#   scripts/publish.sh image TARGET VERSION
#       Adds a release build's stick image (out/<target>-release/zirah_VERSION.raw,
#       what USB Maker writes) to out/publish/images/vVERSION/: the assets of
#       the GitHub release vVERSION, marked latest (USB Maker reads
#       releases/latest/download/SHA256SUMS). zirah_VERSION_<arch>.raw.zst, in
#       1 GiB parts (.001, .002, …) when over 2,000,000,000 bytes, and
#       zirah_VERSION_<arch>.json naming the raw image, the .zst and each part
#       (scripts/image-pack.py). One SHA256SUMS for both architectures, signed
#       with the release keys updates use; ML-DSA-65 with the context string
#       zirah-images, so it never passes as an update list. TARGET as for
#       add; a PC's image is x86-64-sealed-hardware. The USB Maker builds
#       waiting in out/publish/usb-maker/ go into the same release. Its name
#       ("Zirah 0.9 Beta") comes from scripts/release.conf at build time;
#       a beta or rc is added to the beta channel only.
#   scripts/publish.sh usb-maker FOLDER
#       Puts Zirah USB Maker's builds from FOLDER (and folders in it, as
#       gh run download leaves them) into out/publish/usb-maker/ for the next
#       image release: Zirah-USB-Maker-<version>-<system>.<dmg|app.zip|exe|AppImage|deb>,
#       one version, and Zirah for Mac's Zirah-for-Mac-<version>.zip if
#       FOLDER has one (.github/workflows/mac.yml). Run image again to add
#       them to a release already made.
#   scripts/publish.sh check
#       Checks everything in out/publish/ again (no keys needed).
#   scripts/publish.sh serve [PORT]
#       Serves out/publish/ on http://127.0.0.1:PORT/ (8431) for testing, with
#       byte ranges as GitHub answers them (scripts/range-server.py); a QEMU
#       machine reaches it as http://10.0.2.2:PORT/.
#   scripts/publish.sh how [github]
#       How to upload out/publish/ to a static host; "github": the exact gh
#       commands that put each channel onto its GitHub release (when the
#       images were built with ZIRAH_UPDATE_URL=https://github.com/OWNER/REPO/releases/download/{arch}-{channel}).
#       Prints only; runs nothing.
#
# --test (before the command) does the same with --release-test builds
# (out/<target>-release-test/) into out/publish-test/, signed with the key
# image they were built with (a TEST RELEASE one, usually).
#
# The layout is what systemd-sysupdate and zirah-updated read: the image's
# BaseURL is ZIRAH_UPDATE_URL/<arch>/ (scripts/build.sh), the channel comes
# after it, and each channel folder holds the files, SHA256SUMS and its two
# signatures. With ZIRAH_UPDATE_URL's {arch}-{channel} form (GitHub
# releases, which are flat), each out/publish/<arch>/<channel>/ folder is
# the release <arch>-<channel>'s assets as they are. A channel takes versions of one target only, all built for the
# same address. Files signed with the development keys are refused, and so
# is anything that doesn't check out.
set -euo pipefail

FX_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$FX_ROOT"
VM=ferrix-build

# ---------------------------------------------------------------------------
# In the build VM: sign a channel folder, and check one
if [ "${1:-}" = --in-vm ]; then
    shift
    export LC_ALL=C
    sub=$1; DIR=$2; PUB=$3; DEVDIR=$4; ARCH=$5; KEYS=${6:-}
    T=$(mktemp -d -p /dev/shm zirah-publish-check.XXXXXX)
    trap 'rm -rf "$T"' EXIT
    files() { (cd "$DIR" && find . -maxdepth 1 -type f \( -name 'zirah_*.xz' -o -name 'zirah_*.json' -o -name 'addon-*.xz' -o -name 'addon-*.json' \
                                                       -o -name 'zirah_*.raw' -o -name 'zirah_*.efi' -o -name 'addon-*.raw' -o -name '*.pieces' \
                                                       -o -name 'zirah-sizes.json' \) -printf '%f\n' | sort); }
    if [ "$sub" = sign ]; then
        case "$KEYS" in /run/zirah-release-??????) ;; *) echo "No release keys loaded" >&2; exit 1 ;; esac
        # What each version costs to download from each earlier one (smaller
        # updates: scripts/pieces.py), then the list of everything
        python3 -I "$(dirname "$0")/pieces.py" sizes "$DIR" > /dev/null
        (cd "$DIR" && files | xargs -r sha256sum > SHA256SUMS)
        h=$(mktemp -d "$KEYS/gnupg.XXXXXX")
        gpg --homedir "$h" --batch --quiet --import "$KEYS/updates-signing.asc"
        gpg --homedir "$h" --batch --yes --detach-sign --output "$DIR/SHA256SUMS.gpg" "$DIR/SHA256SUMS"
        gpgconf --homedir "$h" --kill all 2> /dev/null || true
        rm -rf "$h"
        openssl pkeyutl -sign -inkey "$KEYS/mldsa.key" -rawin -in "$DIR/SHA256SUMS" -out "$DIR/SHA256SUMS.mldsa" \
            -pkeyopt context-string:zirah-updates
        echo "Signed SHA256SUMS ($(grep -c . "$DIR/SHA256SUMS") files): GnuPG and ML-DSA-65"
        exit 0
    fi
    # --- stick images (an images/v<version>/ folder: one GitHub release)
    imgfiles() { (cd "$DIR" && find . -maxdepth 1 -type f \( -name 'zirah_*.raw.zst' -o -name 'zirah_*.raw.zst.[0-9][0-9][0-9]' -o -name 'zirah_*.json' \
                                                          -o -regex '\./Zirah-USB-Maker-[0-9][0-9.]*-\(macos-universal\|windows-x64\|windows-arm64\|linux-x86_64\|linux-aarch64\)\(-setup\)?\.\(dmg\|app\.zip\|exe\|AppImage\|deb\)' \
                                                          -o -regex '\./Zirah-for-Mac-[0-9][0-9.]*\.zip' \) -printf '%f\n' | sort); }
    if [ "$sub" = image-sign ]; then
        case "$KEYS" in /run/zirah-release-??????) ;; *) echo "No release keys loaded" >&2; exit 1 ;; esac
        (cd "$DIR" && imgfiles | xargs -r sha256sum > SHA256SUMS)
        h=$(mktemp -d "$KEYS/gnupg.XXXXXX")
        gpg --homedir "$h" --batch --quiet --import "$KEYS/updates-signing.asc"
        gpg --homedir "$h" --batch --yes --detach-sign --output "$DIR/SHA256SUMS.gpg" "$DIR/SHA256SUMS"
        gpgconf --homedir "$h" --kill all 2> /dev/null || true
        rm -rf "$h"
        openssl pkeyutl -sign -inkey "$KEYS/mldsa.key" -rawin -in "$DIR/SHA256SUMS" -out "$DIR/SHA256SUMS.mldsa" \
            -pkeyopt context-string:zirah-images
        echo "Signed SHA256SUMS ($(grep -c . "$DIR/SHA256SUMS") files): GnuPG and ML-DSA-65 (zirah-images)"
        exit 0
    fi
    if [ "$sub" = image-check ]; then
        fail=0
        bad() { echo "  REFUSED: $*" >&2; fail=1; }
        gpgfpr=$(sed -n 's/^GPG_FPR=//p' "$PUB/FINGERPRINTS")
        DEVRING="$DEVDIR/mkosi.extra/usr/lib/systemd/import-pubring.gpg"
        DEVML="$DEVDIR/mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem"
        cd "$DIR"
        [ -f SHA256SUMS ] && [ -f SHA256SUMS.gpg ] && [ -f SHA256SUMS.mldsa ] || { echo "  REFUSED: $DIR lacks SHA256SUMS or a signature" >&2; exit 1; }
        diff <(imgfiles) <(awk '{ sub(/^\*/, "", $2); print $2 }' SHA256SUMS | sort) > /dev/null || bad "SHA256SUMS doesn't list exactly the files in the folder"
        extra=$(ls | grep -v -x -e 'SHA256SUMS' -e 'SHA256SUMS.gpg' -e 'SHA256SUMS.mldsa' | grep -v -x -F -f <(imgfiles) || true)
        [ -z "$extra" ] || bad "files that don't belong in the release: $(printf '%s ' $extra)"
        sha256sum --quiet -c SHA256SUMS || bad "a file doesn't match its SHA-256"
        python3 -I "$(dirname "$0")/image-pack.py" check "$DIR" || bad "the images and their descriptions don't check out"
        h=$(mktemp -d "$T/gnupg.XXXXXX")
        st=$(gpg --homedir "$h" --batch --no-default-keyring --keyring "$PUB/import-pubring.gpg" --trust-model always \
                 --status-fd 1 --verify SHA256SUMS.gpg SHA256SUMS 2> /dev/null || true)
        printf '%s\n' "$st" | grep -q "^\[GNUPG:\] VALIDSIG $gpgfpr " && echo "  SHA256SUMS.gpg: good, release key $gpgfpr" || bad "SHA256SUMS.gpg isn't signed with the release key"
        if [ -f "$DEVRING" ] && gpg --homedir "$h" --batch --no-default-keyring --keyring "$DEVRING" --trust-model always --verify SHA256SUMS.gpg SHA256SUMS > /dev/null 2>&1; then
            bad "SHA256SUMS.gpg is signed with the DEVELOPMENT key"
        fi
        gpgconf --homedir "$h" --kill all 2> /dev/null || true
        if openssl pkeyutl -verify -pubin -inkey "$PUB/zirah-mldsa.pem" -rawin -in SHA256SUMS -sigfile SHA256SUMS.mldsa -pkeyopt context-string:zirah-images > /dev/null 2>&1; then
            echo "  SHA256SUMS.mldsa: good, release ML-DSA-65 key (zirah-images)"
        else bad "SHA256SUMS.mldsa isn't an image list signed with the release ML-DSA key"; fi
        if [ -f "$DEVML" ] && openssl pkeyutl -verify -pubin -inkey "$DEVML" -rawin -in SHA256SUMS -sigfile SHA256SUMS.mldsa -pkeyopt context-string:zirah-images > /dev/null 2>&1; then
            bad "SHA256SUMS.mldsa is signed with the DEVELOPMENT ML-DSA key"
        fi
        [ $fail = 0 ] || { echo "REFUSED: $DIR doesn't check out" >&2; exit 1; }
        echo "  Everything in images/$(basename "$DIR") checks out."
        exit 0
    fi
    # --- check
    fail=0
    bad() { echo "  REFUSED: $*" >&2; fail=1; }
    CRT="$PUB/zirah-secureboot.crt"
    crtfpr=$(openssl x509 -in "$CRT" -noout -fingerprint -sha256 | sed 's/.*=//; s/://g' | tr 'A-F' 'a-f')
    gpgfpr=$(sed -n 's/^GPG_FPR=//p' "$PUB/FINGERPRINTS")
    DEVCRT="$DEVDIR/mkosi.crt"
    DEVRING="$DEVDIR/mkosi.extra/usr/lib/systemd/import-pubring.gpg"
    DEVML="$DEVDIR/mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem"
    cd "$DIR"
    [ -f SHA256SUMS ] && [ -f SHA256SUMS.gpg ] && [ -f SHA256SUMS.mldsa ] || { echo "  REFUSED: $DIR lacks SHA256SUMS or a signature" >&2; exit 1; }
    # The list names exactly the files there, and each one's sum matches
    diff <(files) <(awk '{ sub(/^\*/, "", $2); print $2 }' SHA256SUMS | sort) > /dev/null || bad "SHA256SUMS doesn't list exactly the files in the folder"
    sha256sum --quiet -c SHA256SUMS || bad "a file doesn't match its SHA-256"
    # Smaller updates: each plain image is its .xz uncompressed, each piece
    # list is its plain image's, and every plain image has one
    python3 -I "$(dirname "$0")/pieces.py" check "$DIR" || bad "the plain images and their piece lists don't check out"
    # Both signatures, with the release keys (and not with the development ones)
    h=$(mktemp -d "$T/gnupg.XXXXXX")
    st=$(gpg --homedir "$h" --batch --no-default-keyring --keyring "$PUB/import-pubring.gpg" --trust-model always \
             --status-fd 1 --verify SHA256SUMS.gpg SHA256SUMS 2> /dev/null || true)
    printf '%s\n' "$st" | grep -q "^\[GNUPG:\] VALIDSIG $gpgfpr " && echo "  SHA256SUMS.gpg: good, release key $gpgfpr" || bad "SHA256SUMS.gpg isn't signed with the release update key"
    if [ -f "$DEVRING" ] && gpg --homedir "$h" --batch --no-default-keyring --keyring "$DEVRING" --trust-model always --verify SHA256SUMS.gpg SHA256SUMS > /dev/null 2>&1; then
        bad "SHA256SUMS.gpg is signed with the DEVELOPMENT update key"
    fi
    gpgconf --homedir "$h" --kill all 2> /dev/null || true
    if openssl pkeyutl -verify -pubin -inkey "$PUB/zirah-mldsa.pem" -rawin -in SHA256SUMS -sigfile SHA256SUMS.mldsa -pkeyopt context-string:zirah-updates > /dev/null 2>&1; then
        echo "  SHA256SUMS.mldsa: good, release ML-DSA-65 key"
    else bad "SHA256SUMS.mldsa isn't signed with the release ML-DSA key"; fi
    if [ -f "$DEVML" ] && openssl pkeyutl -verify -pubin -inkey "$DEVML" -rawin -in SHA256SUMS -sigfile SHA256SUMS.mldsa -pkeyopt context-string:zirah-updates > /dev/null 2>&1; then
        bad "SHA256SUMS.mldsa is signed with the DEVELOPMENT ML-DSA key"
    fi
    # PKCS#7 root hash signature in a verity-sig JSON, with the release certificate
    sigcheck() {   # JSONFILE WHAT  -> the root hash in SIGRH (not a subshell: bad() must count)
        local j rh fp
        j=$(tr -d '\0' < "$1")
        rh=$(printf '%s' "$j" | sed -n 's/.*"rootHash" *: *"\([0-9a-f]*\)".*/\1/p')
        fp=$(printf '%s' "$j" | sed -n 's/.*"certificateFingerprint" *: *"\([0-9a-f]*\)".*/\1/p')
        printf '%s' "$rh" > "$T/rh"
        printf '%s' "$j" | sed -n 's/.*"signature" *: *"\([A-Za-z0-9+\/=]*\)".*/\1/p' | base64 -d > "$T/rs" 2> /dev/null || true
        [ "$fp" = "$crtfpr" ] || { bad "$2: signed by certificate $fp, not the release one"; [ -f "$DEVCRT" ] && openssl smime -verify -binary -inform DER -in "$T/rs" -content "$T/rh" -nointern -certfile "$DEVCRT" -CAfile "$DEVCRT" -purpose any -out /dev/null > /dev/null 2>&1 && bad "$2 is signed with the DEVELOPMENT key"; }
        openssl smime -verify -binary -inform DER -in "$T/rs" -content "$T/rh" -nointern -certfile "$CRT" -CAfile "$CRT" -purpose any -out /dev/null > /dev/null 2>&1 \
            || bad "$2: its root hash signature doesn't verify with the release certificate"
        SIGRH=$rh
    }
    uuidfmt() { printf '%s' "$1" | tr 'a-f' 'A-F' | sed -E 's/(.{8})(.{4})(.{4})(.{4})(.{12})/\1-\2-\3-\4-\5/'; }
    for efi in $(ls zirah_*.efi.xz 2> /dev/null); do
        v=${efi#zirah_}; v=${v%.efi.xz}
        echo "  Zirah $v:"
        [ -f "zirah_$v.json" ] && python3 -I -c 'import json,sys; json.load(open(sys.argv[1]))' "zirah_$v.json" || bad "$v: no zirah_$v.json"
        want=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("ukiSha256",""))' "zirah_$v.json" 2> /dev/null || true)
        xz -dc "$efi" > "$T/uki"
        [ "$(sha256sum "$T/uki" | cut -d' ' -f1)" = "$want" ] && echo "    start file matches its ukiSha256" || bad "$v: the start file isn't the one zirah_$v.json describes"
        sbverify --cert "$CRT" "$T/uki" > /dev/null 2>&1 && echo "    start file signed with the release Secure Boot key" || bad "$v: the start file isn't signed with the release key"
        [ -f "$DEVCRT" ] && sbverify --cert "$DEVCRT" "$T/uki" > /dev/null 2>&1 && bad "$v: the start file is signed with the DEVELOPMENT key"
        python3 -I - "$T/uki" "$T" <<'PY'
import pefile, sys
pe = pefile.PE(sys.argv[1])
for s in pe.sections:
    n = s.Name.rstrip(b"\0").decode()
    if n in (".pcrpkey", ".cmdline"):
        open(sys.argv[2] + "/u" + n, "wb").write(s.get_data()[:s.Misc_VirtualSize])
PY
        cmp -s <(tr -d '\0' < "$T/u.pcrpkey") "$PUB/tpm2-pcr-public-key.pem" && echo "    its PCR key is the release one" || bad "$v: the start file's PCR key isn't the release one"
        usrhash=$(tr -d '\0' < "$T/u.cmdline" | tr ' ' '\n' | sed -n 's/^usrhash=//p')
        set -- zirah_"$v".usr-"$ARCH"-verity-sig.*.raw.xz
        if [ -f "$1" ]; then
            xz -dc "$1" > "$T/sig.json"
            sigcheck "$T/sig.json" "$v's /usr"; rh=$SIGRH
            [ "$rh" = "$usrhash" ] && echo "    /usr's verity signature: release key, over the start file's usrhash" || bad "$v: /usr's signed root hash isn't the start file's usrhash"
            # (mkosi names them by the partition UUID, the root hash's halves, without dashes)
            # (/usr plain, with its piece list; up to the stepping stone also as .raw.xz)
            ls | grep -qix -e "zirah_$v.usr-$ARCH.${rh:0:32}.raw" -e "zirah_$v.usr-$ARCH.$(uuidfmt "${rh:0:32}").raw" \
                && ls | grep -qix -e "zirah_$v.usr-$ARCH.${rh:0:32}.raw.pieces" -e "zirah_$v.usr-$ARCH.$(uuidfmt "${rh:0:32}").raw.pieces" \
                && ls | grep -qix -e "zirah_$v.usr-$ARCH-verity.${rh:32:32}.raw.xz" -e "zirah_$v.usr-$ARCH-verity.$(uuidfmt "${rh:32:32}").raw.xz" \
                && echo "    /usr and its hashes carry that root hash" || bad "$v: the /usr files aren't the ones the root hash names"
        else bad "$v: no /usr verity signature file for $ARCH"; fi
        rm -f "$T/uki"
    done
    for ax in $(ls addon-*.raw.xz 2> /dev/null); do
        base=${ax%.raw.xz}
        echo "  ${base#addon-}:"
        # Its own description, or (an add-on carried over unchanged, whose first
        # version has been withdrawn) a later version's naming these files ("image")
        if [ -f "$base.json" ]; then
            python3 -I -c 'import json,sys; json.load(open(sys.argv[1]))' "$base.json" || bad "$base: $base.json isn't JSON"
        else
            by=$(python3 -I - "$base" <<'PY'
import glob, json, sys
base = sys.argv[1]; name, ver = base[len("addon-"):].rsplit("_", 1)
for f in sorted(glob.glob("addon-" + name + "_*.json")):
    j = json.load(open(f))
    if j.get("name") == name and j.get("image") == ver:
        print(f)
PY
            )
            [ -n "$by" ] && echo "    carried over: $(echo $by | tr ' ' '\n' | sed 's/\.json$//' | paste -sd' ' -) use these files" || bad "$base: no $base.json, and no version names its files"
        fi
        xz -dc "$ax" > "$T/addon.raw"
        python3 -I - "$T/addon.raw" "$T/addon-sig.json" <<'PY' || bad "$base: no signature partition"
import json, subprocess, sys
SIG = {"6db69de6-29f4-4758-a7a5-962190f00ce3", "41092b05-9fc8-4523-994f-2def0408b176",
       "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a", "e7bb33fb-06cf-4e81-8273-e543b413e2e2"}
t = json.loads(subprocess.run(["sfdisk", "-J", sys.argv[1]], capture_output=True, check=True).stdout)["partitiontable"]
p = [p for p in t["partitions"] if p["type"].lower() in SIG]
if len(p) != 1:
    sys.exit(1)
with open(sys.argv[1], "rb") as f:
    f.seek(p[0]["start"] * t.get("sectorsize", 512))
    open(sys.argv[2], "wb").write(f.read(p[0]["size"] * t.get("sectorsize", 512)))
PY
        sigcheck "$T/addon-sig.json" "$base"; rh=$SIGRH
        ml=$(tr -d '\0' < "$T/addon-sig.json" | sed -n 's/.*"zirahMlDsa65" *: *"\([A-Za-z0-9+\/=]*\)".*/\1/p')
        if [ -z "$ml" ]; then bad "$base has no ML-DSA signature"
        else
            printf '%s' "$ml" | base64 -d > "$T/ml" 2> /dev/null || true
            printf '%s' "$rh" > "$T/rh"
            if openssl pkeyutl -verify -pubin -inkey "$PUB/zirah-mldsa.pem" -rawin -in "$T/rh" -sigfile "$T/ml" -pkeyopt context-string:zirah-addon > /dev/null 2>&1; then
                echo "    signed: release Secure Boot key (PKCS#7) and release ML-DSA-65 key"
            else bad "$base: its ML-DSA signature isn't the release key's"; fi
        fi
        rm -f "$T/addon.raw"
    done
    [ $fail = 0 ] || { echo "REFUSED: $DIR doesn't check out" >&2; exit 1; }
    echo "  Everything in $(basename "$(dirname "$DIR")")/$(basename "$DIR") checks out."
    exit 0
fi

# ---------------------------------------------------------------------------
# On the Mac
# shellcheck source=release-lib.sh
. "$ROOT/scripts/release-lib.sh"
MODE=release
[ "${1:-}" = --test ] && { MODE=test; shift; }
CMD="${1:-}"
if [ "$MODE" = test ]; then PUBROOT="$ROOT/out/publish-test"; SUFFIX=-release-test; else PUBROOT="$ROOT/out/publish"; SUFFIX=-release; fi
DEVDIR="$ROOT/mkosi/mkosi.profiles/sealed"

# Check one channel folder in the VM (public keys only)
check_dir() {   # DIR ARCH PUBDIR
    limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm check "$1" "$3" "$DEVDIR" "$2"
}

manifest() {
    local f="$PUBROOT/MANIFEST.txt" line ch d v
    {
        echo "Zirah update folder ($([ "$MODE" = test ] && echo "TEST RELEASE, never upload" || echo release)), made by scripts/publish.sh on $(date -u '+%Y-%m-%d %H:%M UTC')."
        echo "Upload this whole folder as it is (scripts/publish.sh how)."
        for line in "$PUBROOT"/*/.line; do
            [ -f "$line" ] || continue
            d=$(dirname "$line")
            echo
            echo "$(basename "$d"): $(sed -n 's/^TARGET=//p' "$line"), served at $(fx_channel_url "$(sed -n 's/^BASEURL=//p' "$line")" '<channel>')"
            echo "  keys: Secure Boot $(sed -n 's/^SECUREBOOT_SHA256=//p' "$line")"
            echo "        chip PCR $(sed -n 's/^PCR_SHA256=//p' "$line")"
            echo "        updates GnuPG $(sed -n 's/^GPG_FPR=//p' "$line")"
            echo "        ML-DSA-65 $(sed -n 's/^MLDSA_SHA256=//p' "$line")"
            for ch in "$d"/*/; do
                ch=${ch%/}
                [ -f "$ch/SHA256SUMS" ] || continue
                echo "  channel $(basename "$ch"): SHA256SUMS $(shasum -a 256 "$ch/SHA256SUMS" | cut -d' ' -f1)"
                for v in $(cd "$ch" && ls zirah_*.efi.xz 2> /dev/null | sed 's/^zirah_//; s/\.efi\.xz$//' | sort -V); do
                    echo "    Zirah $v: $(du -ch "$ch"/zirah_"$v".* | tail -n 1 | cut -f1), $(python3 -I -c 'import json,sys,time; j=json.load(open(sys.argv[1])); print(("security fix, " if j.get("security") else "") + "built " + time.strftime("%Y-%m-%d %H:%M", time.gmtime(j.get("built", 0))))' "$ch/zirah_$v.json")"
                    for a in "$ch"/addon-*_"$v".json; do
                        [ -f "$a" ] || continue
                        n=$(basename "$a" .json); n=${n#addon-}; n=${n%_"$v"}
                        img=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("image") or sys.argv[2])' "$a" "$v")
                        if [ "$img" = "$v" ]; then
                            echo "      add-on $n: $(du -h "$ch/addon-${n}_$v.raw.xz" | cut -f1)"
                        else
                            echo "      add-on $n: the same as $img's"
                        fi
                    done
                done
            done
        done
        for d in "$PUBROOT"/images/v*/; do
            d=${d%/}
            [ -f "$d/SHA256SUMS" ] || continue
            echo
            echo "stick images $(basename "$d") (GitHub release $(basename "$d"), latest, of $(fx_fpr "$d/.line" REPO)): SHA256SUMS $(shasum -a 256 "$d/SHA256SUMS" | cut -d' ' -f1)"
            for j in "$d"/zirah_*.json; do
                python3 -I -c 'import json,sys; j=json.load(open(sys.argv[1])); print("  %s: %.2f GB, as %.2f GB%s" % (j["arch"], j["raw"]["size"]/1e9, j["zst"]["size"]/1e9, " in %d parts" % len(j["parts"]) if j["parts"] else ""))' "$j"
            done
        done
    } > "$f"
    echo "Wrote ${f#"$ROOT"/}"
}

# The gh commands for each published channel whose address is a GitHub
# release (BASEURL in <arch>/.line); printed, never run
how_github() {
    local line d ch url repo tag dir found=no
    for line in "$PUBROOT"/*/.line; do
        [ -f "$line" ] || continue
        d=$(dirname "$line")
        for ch in "$d"/*/; do
            ch=${ch%/}
            [ -f "$ch/SHA256SUMS" ] || continue
            url=$(fx_channel_url "$(sed -n 's/^BASEURL=//p' "$line")" "$(basename "$ch")")
            if [[ ! "$url" =~ ^https://github\.com/([^/]+/[^/]+)/releases/download/([^/]+)/$ ]]; then
                echo "# $(basename "$d")/$(basename "$ch"): $url isn't a GitHub release address (scripts/publish.sh how)"
                continue
            fi
            repo=${BASH_REMATCH[1]}; tag=${BASH_REMATCH[2]}; dir=${ch#"$ROOT"/}
            found=yes
            cat <<EOF
# ---- $(basename "$d") $(basename "$ch") -> $url
# Once (gh auth login first): the release. Its tag is made on the repository's
# default branch, so the repository needs one commit. Not a draft (a draft's
# files can't be downloaded) and not "latest".
gh release create $tag --repo $repo --title "Zirah $(basename "$d") $(basename "$ch")" --notes "Zirah updates for $(basename "$d"), channel $(basename "$ch"). Installed computers download from here." --latest=false

# Each time after scripts/publish.sh add/withdraw, from the folder:
cd $dir
# What the release has, with each file's SHA-256 as GitHub keeps it
have=\$(gh api "repos/$repo/releases?per_page=100" --jq '.[] | select(.tag_name == "$tag") | .assets[] | "\\(.name) \\(.digest // "-")"')
# 1. Each file SHA256SUMS names that isn't there as it is now: versioned files once,
#    zirah-sizes.json (no version in its name) whenever it changes
while read -r sum f; do printf '%s\n' "\$have" | grep -qxF "\$f sha256:\$sum" || gh release upload $tag "\$f" --repo $repo --clobber < /dev/null; done < SHA256SUMS
# 2. The two signatures, then SHA256SUMS last (--clobber replaces them; a check in that
#    minute fails and the next one takes the new list)
gh release upload $tag SHA256SUMS.gpg SHA256SUMS.mldsa --repo $repo --clobber
gh release upload $tag SHA256SUMS --repo $repo --clobber
# 3. Files the new list no longer names (a withdrawn version), after it
for f in \$(printf '%s\n' "\$have" | cut -d' ' -f1); do case "\$f" in SHA256SUMS*) continue ;; esac; [ -e "\$f" ] || gh release delete-asset $tag "\$f" --repo $repo --yes; done
# 4. Check: GitHub serves the new list (it answers with a redirect to its file servers)
curl -fsSL ${url}SHA256SUMS | diff - SHA256SUMS && echo "$tag serves this SHA256SUMS"
cd - > /dev/null

EOF
        done
    done
    for d in "$PUBROOT"/images/v*/; do
        d=${d%/}
        [ -f "$d/SHA256SUMS" ] || continue
        repo=$(fx_fpr "$d/.line" REPO); tag=$(basename "$d"); dir=${d#"$ROOT"/}; commit=$(fx_fpr "$d/.line" COMMIT)
        name=$(fx_fpr "$d/.line" NAME); stage=$(fx_fpr "$d/.line" STAGE); [ -n "$name" ] || name="Zirah ${tag#v}"
        # A beta says so first. Not GitHub's "pre-release": that can never be
        # the latest release, and USB Maker reads releases/latest.
        case "$stage" in
            beta) first="This is a beta of Zirah: things may still change or break, so keep a copy of anything important. " ;;
            rc) first="This is a release candidate of Zirah: nearly finished, but keep a copy of anything important. " ;;
            *) first="" ;;
        esac
        if [ -z "$repo" ]; then
            echo "# images/$tag: its updates aren't on GitHub, so there's no GitHub release to put it in"
            continue
        fi
        found=yes
        # The release's text: docs/release-notes/<tag>.md when it's written
        # (it says it's a beta itself), else a short one
        if [ -f "$ROOT/docs/release-notes/$tag.md" ]; then
            notes="--notes-file '$ROOT/docs/release-notes/$tag.md'"
        else
            notes="--notes \"${first}Get Zirah USB Maker for your computer (Windows, macOS or Linux) from the files below: it writes Zirah to a USB stick and checks every signature. The images themselves: zirah_${tag#v}_x86-64 for PCs, zirah_${tag#v}_arm64 for ARM computers. The source code is at the bottom.\""
        fi
        cat <<EOF
# ---- stick images $tag -> https://github.com/$repo/releases/tag/$tag (USB Maker reads the latest release)
# Once: the release, as a draft first (a draft's files can't be downloaded,
# so nobody sees it half uploaded), then published and marked latest. Its tag
# is the commit the images were built from: GitHub adds that source to it.
gh api repos/$repo/commits/${commit:-COMMIT} --silent || echo "Push commit ${commit:-?} to $repo first (git push)"
gh release create $tag --repo $repo --draft --target ${commit:-COMMIT} --title "$name" $notes


# Each time after scripts/publish.sh image, from the folder (the second
# architecture of a version goes into the same release):
cd $dir
# What the release has, with each file's SHA-256 as GitHub keeps it (drafts included)
have=\$(gh api "repos/$repo/releases?per_page=100" --jq '.[] | select(.tag_name == "$tag") | .assets[] | "\\(.name) \\(.digest // "-")"')
# 1. Each image file and description that isn't there as it is now (one made again included)
while read -r sum f; do printf '%s\n' "\$have" | grep -qxF "\$f sha256:\$sum" || gh release upload $tag "\$f" --repo $repo --clobber < /dev/null; done < SHA256SUMS
# 2. The two signatures, then SHA256SUMS last
gh release upload $tag SHA256SUMS.gpg SHA256SUMS.mldsa --repo $repo --clobber
gh release upload $tag SHA256SUMS --repo $repo --clobber
# 3. Files the new list no longer names (an image made again, or no longer split)
for f in \$(printf '%s\n' "\$have" | cut -d' ' -f1); do case "\$f" in SHA256SUMS*) continue ;; esac; [ -e "\$f" ] || gh release delete-asset $tag "\$f" --repo $repo --yes; done
# 4. Published, and the latest release (the update channels' releases never are)
gh release edit $tag --repo $repo --draft=false --latest
# 5. Check: the latest release serves this SHA256SUMS
curl -fsSL https://github.com/$repo/releases/latest/download/SHA256SUMS | diff - SHA256SUMS && echo "$tag is the latest and serves this SHA256SUMS"
cd - > /dev/null

EOF
    done
    if [ $found = no ]; then
        cat <<'EOF'
Nothing published for a GitHub release yet. Build with
  ZIRAH_UPDATE_URL=https://github.com/OWNER/REPO/releases/download/{arch}-{channel}
then scripts/publish.sh add …; this prints the gh commands for each channel
(release <arch>-<channel> of OWNER/REPO).
EOF
    fi
}

how() {
    cat <<EOF
How to upload ${PUBROOT#"$ROOT"/}/ (nothing here uploads it). The images look for
ZIRAH_UPDATE_URL/<arch>/<channel>/, so ZIRAH_UPDATE_URL must be the address of this
folder's top on the host. Any static host works (plain files over https;
SHA256SUMS changes on every publish, so it must not be cached for long):

- A VPS or any web server (nginx, Caddy, Apache), in two passes so a computer
  never sees a SHA256SUMS that names a file not there yet:
    rsync -av --exclude 'SHA256SUMS*' ${PUBROOT#"$ROOT"/}/ user@host:/var/www/zirah-updates/
    rsync -av --delete-after ${PUBROOT#"$ROOT"/}/ user@host:/var/www/zirah-updates/
- Object storage (S3, Cloudflare R2, Backblaze B2) with its own CLI, e.g.:
    aws s3 sync ${PUBROOT#"$ROOT"/}/ s3://BUCKET/ --delete --cache-control max-age=300
  then upload each channel's SHA256SUMS, SHA256SUMS.gpg and SHA256SUMS.mldsa once more,
  last, so they never name a file that isn't there yet.
- GitHub releases: one release per architecture and channel, its assets the
  channel folder's files (build with
  ZIRAH_UPDATE_URL=https://github.com/OWNER/REPO/releases/download/{arch}-{channel});
  the exact commands: scripts/publish.sh how github. Assets up to 2 GB each;
  /usr is about 1.3 GB compressed and 1.5 GB plain (the plain one is what
  computers take byte ranges of: smaller updates).
- Stick images (scripts/publish.sh image): only as a GitHub release, v<version>
  in the same repository, the one marked latest; the gh commands are in
  scripts/publish.sh how github too.

After uploading, check it from anywhere:
    curl -fsSI ZIRAH_UPDATE_URL/<arch>/stable/SHA256SUMS
EOF
}

case "$CMD" in
add|withdraw)
    T="${2:-}"; V="${3:-}"; CH="${4:-stable}"
    [ -n "$T" ] && [ -n "$V" ] || { sed -n '2,58p' "$0" >&2; exit 1; }
    [[ "$V" =~ ^[0-9]+(\.[0-9]+)*$ ]] || fx_die "Version: digits and dots, like 1.0.0"
    case "$CH" in stable|beta) ;; *) fx_die "Channel: stable or beta" ;; esac
    if [ "$CMD" = add ]; then
        case "$T" in arm64|x86-64) T="$T-sealed" ;; esac
        S="$ROOT/out/$T$SUFFIX/updates/$V"
        INFO="$S/.release-info"
        [ -f "$INFO" ] || fx_die "No release build $V: out/$T$SUFFIX/updates/$V/.release-info (scripts/build.sh … $V --release$([ "$MODE" = test ] && echo -test))"
        kind=$(sed -n 's/^KIND=//p' "$INFO")
        [ "$kind" = "${SUFFIX#-}" ] || fx_die "out/$T$SUFFIX/updates/$V was built as $kind"
        ARCH=$(sed -n 's/^ARCH=//p' "$INFO")
        KEYKIND=$(sed -n 's/^KEYS=//p' "$INFO")
        [ "$MODE" = test ] || [ "$KEYKIND" = release ] || fx_die "$V was signed with $KEYKIND keys; a real channel takes release keys only"
        # A beta or release candidate (scripts/release.conf) goes to beta only:
        # computers that follow stable never get one
        STAGE=$(fx_fpr "$INFO" STAGE)
        [ -z "$STAGE" ] || [ "$CH" = beta ] || fx_die "$V is $(fx_fpr "$INFO" NAME), a $STAGE: it goes to the beta channel only (scripts/publish.sh add $T $V beta)"
    else
        ARCH="$T"
        case "$ARCH" in arm64|x86-64) ;; *) fx_die "withdraw ARCH VERSION [CHANNEL]: ARCH is arm64 or x86-64" ;; esac
        [ -f "$PUBROOT/$ARCH/.line" ] || fx_die "Nothing published for $ARCH in ${PUBROOT#"$ROOT"/}"
        KEYKIND=$(sed -n 's/^KEYS=//p' "$PUBROOT/$ARCH/.line")
        INFO="$PUBROOT/$ARCH/.line"
    fi
    KEYDIR=$(fx_keydir "$KEYKIND") || fx_die "Open the key image these were signed with: scripts/release-keys.sh$([ "$KEYKIND" = test ] && echo " --test") mount"
    PUBDIR=$(fx_pubdir "$KEYKIND")
    fx_check_keys "$KEYDIR" "$PUBDIR"
    for k in SECUREBOOT_SHA256 PCR_SHA256 GPG_FPR MLDSA_SHA256; do
        [ "$(fx_fpr "$INFO" "$k")" = "$(fx_fpr "$KEYDIR/FINGERPRINTS" "$k")" ] || fx_die "$V was built with other keys than the open key image's ($k)"
    done
    LINE="$PUBROOT/$ARCH/.line"
    if [ "$CMD" = add ] && [ -f "$LINE" ]; then
        # One target per architecture, one address, one set of keys
        for k in TARGET BASEURL KEYS SECUREBOOT_SHA256 PCR_SHA256 GPG_FPR MLDSA_SHA256; do
            [ "$(fx_fpr "$LINE" "$k")" = "$(fx_fpr "$INFO" "$k")" ] || fx_die "${PUBROOT#"$ROOT"/}/$ARCH holds $(fx_fpr "$LINE" TARGET) builds for $(fx_fpr "$LINE" BASEURL); $V differs in $k"
        done
    fi
    C="$PUBROOT/$ARCH/$CH"
    NEW="$PUBROOT/$ARCH/.$CH.new"
    rm -rf "$NEW"; mkdir -p "$NEW"
    # The channel as it is (APFS clones: no space), less this version (but
    # not add-on files a later version's .json still names), plus this
    # version's files when adding
    if [ -d "$C" ]; then
        for f in "$C"/zirah_* "$C"/addon-*; do
            [ -f "$f" ] || continue
            cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"
        done
        python3 -I "$ROOT/scripts/pieces.py" withdraw "$NEW" "$V" > /dev/null
    fi
    # The stepping stone (scripts/release.conf): the last version 0.9.2 and
    # older can find; never taken out, and nothing is carried over into it
    STONE=$(sed -n 's/^SteppingStone=[[:space:]]*//p' "$ROOT/scripts/release.conf" 2> /dev/null | tail -n 1 | tr -d '[:space:]')
    if [ "$CMD" = add ]; then
        n=0
        for f in "$S"/zirah_"$V".* "$S"/addon-*_"$V".*; do
            [ -f "$f" ] || continue
            cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"
            n=$((n + 1))
        done
        [ "$n" -ge 5 ] || { rm -rf "$NEW"; fx_die "out/$T$SUFFIX/updates/$V is incomplete ($n files)"; }
        # Smaller uploads (docs/design.md): an add-on that came out the same
        # as the version before's is carried over (its .json names those
        # files); small ones come as .xz only. Then only the two newest
        # versions stay (and the stepping stone).
        # An add-on whose inputs were the same as the last release's wasn't
        # built (scripts/build-addon.sh): its .json names that release's
        # files. If only the other channel has them, they come from there
        # (signed as they are; check_dir checks them like any add-on's).
        python3 -I "$ROOT/scripts/addon-inputs.py" missing "$NEW" "$V" | while read -r an ai; do
            for oc in beta stable; do
                [ "$oc" != "$CH" ] && [ -f "$PUBROOT/$ARCH/$oc/addon-${an}_$ai.raw.xz" ] || continue
                for f in "$PUBROOT/$ARCH/$oc/addon-${an}_$ai".raw*; do
                    cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"
                done
                echo "  $an: $V's names the files of $ai, taken from $oc"
                break
            done
        done
        python3 -I "$ROOT/scripts/pieces.py" carry "$NEW" "$V" "$STONE" 20000000
        python3 -I "$ROOT/scripts/pieces.py" keep "$NEW" 2 "$STONE"
    elif [ -n "$STONE" ] && [ "$V" = "$STONE" ]; then
        rm -rf "$NEW"
        fx_die "$V is the stepping stone (scripts/release.conf): computers on 0.9.2 and older update through it, so it stays"
    fi
    # The inputs lists (scripts/build-addon.sh) of add-ons whose .json left
    # with a withdrawn version go too; the others stay beside their .json,
    # never published (SHA256SUMS doesn't name them)
    python3 -I "$ROOT/scripts/addon-inputs.py" tidy "$NEW"
    # Sign with the release keys (in the VM's memory for this, then gone),
    # then check everything in it
    VMKEYS=$(fx_vm_load "$KEYDIR")
    trap 'fx_vm_unload "$VMKEYS"; rm -rf "$NEW"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    limactl shell "$VM" -- sudo bash "$ROOT/scripts/publish.sh" --in-vm sign "$NEW" "$PUBDIR" "$DEVDIR" "$ARCH" "$VMKEYS"
    fx_vm_unload "$VMKEYS"; VMKEYS=""
    echo "Checking ${NEW#"$ROOT"/}:"
    check_dir "$NEW" "$ARCH" "$PUBDIR" || fx_die "Not published: the folder didn't check out (above)."
    # In place: the new folder for the old
    if [ -d "$C" ]; then mv "$C" "$C.old"; fi
    mv "$NEW" "$C"
    rm -rf "$C.old"
    trap - EXIT
    if [ "$CMD" = add ]; then
        grep -E '^(TARGET|ARCH|BASEURL|KEYS|SECUREBOOT_SHA256|PCR_SHA256|GPG_FPR|MLDSA_SHA256)=' "$INFO" > "$LINE"
    fi
    echo "$ARCH/$CH now offers: $(cd "$C" && ls zirah_*.efi.xz 2> /dev/null | sed 's/^zirah_//; s/\.efi\.xz$//' | sort -V | paste -sd' ' -)"
    manifest
    echo
    how
    ;;
image)
    T="${2:-}"; V="${3:-}"
    [ -n "$T" ] && [ -n "$V" ] || { sed -n '2,58p' "$0" >&2; exit 1; }
    [[ "$V" =~ ^[0-9]+(\.[0-9]+)*$ ]] || fx_die "Version: digits and dots, like 1.0.0"
    case "$T" in arm64|x86-64) T="$T-sealed" ;; esac
    S="$ROOT/out/$T$SUFFIX"
    INFO="$S/updates/$V/.release-info"
    RAW="$S/zirah_$V.raw"
    [ -f "$INFO" ] || fx_die "No release build $V: out/$T$SUFFIX/updates/$V/.release-info (scripts/build.sh … $V --release$([ "$MODE" = test ] && echo -test))"
    [ -f "$RAW" ] || fx_die "No stick image: out/$T$SUFFIX/zirah_$V.raw"
    kind=$(sed -n 's/^KIND=//p' "$INFO")
    [ "$kind" = "${SUFFIX#-}" ] || fx_die "out/$T$SUFFIX/updates/$V was built as $kind"
    ARCH=$(sed -n 's/^ARCH=//p' "$INFO")
    KEYKIND=$(sed -n 's/^KEYS=//p' "$INFO")
    [ "$MODE" = test ] || [ "$KEYKIND" = release ] || fx_die "$V was signed with $KEYKIND keys; a real release takes release keys only"
    KEYDIR=$(fx_keydir "$KEYKIND") || fx_die "Open the key image these were signed with: scripts/release-keys.sh$([ "$KEYKIND" = test ] && echo " --test") mount"
    PUBDIR=$(fx_pubdir "$KEYKIND")
    fx_check_keys "$KEYDIR" "$PUBDIR"
    for k in SECUREBOOT_SHA256 PCR_SHA256 GPG_FPR MLDSA_SHA256; do
        [ "$(fx_fpr "$INFO" "$k")" = "$(fx_fpr "$KEYDIR/FINGERPRINTS" "$k")" ] || fx_die "$V was built with other keys than the open key image's ($k)"
    done
    # The source: the exact commit it was built from, which the release's tag
    # points at, so everyone who downloads it can get the same source (GPL)
    COMMIT=$(git -C "$ROOT" rev-parse --verify --quiet "$(fx_fpr "$INFO" COMMIT)^{commit}" || true)
    if [ "$MODE" = release ]; then
        [ "$(fx_fpr "$INFO" DIRTY)" = no ] || fx_die "$V was built with changes that weren't committed: a release must be built from a commit (its source)"
        [ -n "$COMMIT" ] || fx_die "$V was built from commit $(fx_fpr "$INFO" COMMIT), which this repository doesn't have"
    fi
    # What the release is called (scripts/release.conf at build time):
    # "Zirah 0.9 Beta"; the same for both architectures of a version
    NAME=$(fx_fpr "$INFO" NAME); STAGE=$(fx_fpr "$INFO" STAGE)
    [ -n "$NAME" ] || NAME="Zirah $V"
    # The GitHub repository the updates come from: the images go to the same one
    REPO=""
    [[ "$(fx_fpr "$INFO" BASEURL)" =~ ^https://github\.com/([^/]+/[^/]+)/releases/download/ ]] && REPO=${BASH_REMATCH[1]}
    D="$PUBROOT/images/v$V"
    NEW="$PUBROOT/images/.v$V.new"
    LINE="$D/.line"
    if [ -f "$LINE" ]; then
        # Both architectures of a version: one set of keys, one repository
        for k in KEYS GPG_FPR MLDSA_SHA256; do
            [ "$(fx_fpr "$LINE" "$k")" = "$(fx_fpr "$INFO" "$k")" ] || fx_die "images/v$V was signed with other keys ($k)"
        done
        [ "$(fx_fpr "$LINE" REPO)" = "$REPO" ] || fx_die "images/v$V goes to $(fx_fpr "$LINE" REPO), this build's updates to ${REPO:-another host}"
        [ "$(fx_fpr "$LINE" NAME)" = "$NAME" ] || fx_die "images/v$V is $(fx_fpr "$LINE" NAME), this build $NAME: one release, one name (scripts/release.conf)"
        [ "$MODE" = test ] || [ "$(fx_fpr "$LINE" COMMIT)" = "$COMMIT" ] || fx_die "images/v$V was built from commit $(fx_fpr "$LINE" COMMIT), this one from $COMMIT: one release, one source"
    fi
    rm -rf "$NEW"; mkdir -p "$NEW"
    # The other architecture's files as they are (APFS clones), then this one's
    if [ -d "$D" ]; then
        for f in "$D"/zirah_*; do
            [ -f "$f" ] || continue
            case "$(basename "$f")" in zirah_"$V"_"$ARCH".*) continue ;; esac
            cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"
        done
    fi
    # Zirah USB Maker for every computer: the builds waiting in usb-maker/
    # (scripts/publish.sh usb-maker), or else the ones the release already has
    UM="$PUBROOT/usb-maker"
    if ls "$UM"/Zirah-USB-Maker-* > /dev/null 2>&1; then src="$UM"; else src="$D"; fi
    for f in "$src"/Zirah-USB-Maker-*; do
        [ -f "$f" ] && { cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"; }
    done
    # Zirah for Mac, the same way
    if ls "$UM"/Zirah-for-Mac-*.zip > /dev/null 2>&1; then src="$UM"; else src="$D"; fi
    for f in "$src"/Zirah-for-Mac-*.zip; do
        [ -f "$f" ] && { cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"; }
    done
    built=$(date -j -u -f '%Y-%m-%dT%H:%MZ' "$(fx_fpr "$INFO" BUILT)" +%s 2> /dev/null || stat -f %m "$RAW")
    trap 'rm -rf "$NEW"' EXIT
    python3 -I "$ROOT/scripts/image-pack.py" pack "$RAW" "$NEW" "$V" "$ARCH" "$built" "$NAME" "$STAGE" || fx_die "Couldn't pack $RAW"
    VMKEYS=$(fx_vm_load "$KEYDIR")
    trap 'fx_vm_unload "$VMKEYS"; rm -rf "$NEW"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    limactl shell "$VM" -- sudo bash "$ROOT/scripts/publish.sh" --in-vm image-sign "$NEW" "$PUBDIR" "$DEVDIR" "$ARCH" "$VMKEYS"
    fx_vm_unload "$VMKEYS"; VMKEYS=""
    echo "Checking ${NEW#"$ROOT"/}:"
    limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm image-check "$NEW" "$PUBDIR" "$DEVDIR" "$ARCH" \
        || fx_die "Not published: the folder didn't check out (above)."
    if [ -d "$D" ]; then mv "$D" "$D.old"; fi
    mv "$NEW" "$D"
    rm -rf "$D.old"
    trap - EXIT
    { grep -E '^(KEYS|GPG_FPR|MLDSA_SHA256)=' "$INFO"; echo "REPO=$REPO"; echo "COMMIT=$COMMIT"; echo "NAME=$NAME"; echo "STAGE=$STAGE"; } > "$LINE"
    echo "images/v$V ($NAME) now has: $(cd "$D" && ls zirah_*.json | sed -E 's/^zirah_[0-9.]+_(.*)\.json$/\1/' | paste -sd' ' -)"
    um=$(cd "$D" && ls Zirah-USB-Maker-* 2> /dev/null | sed -E 's/^Zirah-USB-Maker-[0-9.]+-//' | paste -sd' ' -) || true
    echo "USB Maker: ${um:-none (scripts/publish.sh usb-maker FOLDER, then image again)}"
    mac=$(cd "$D" && ls Zirah-for-Mac-*.zip 2> /dev/null | paste -sd' ' -) || true   # none yet: not an error under pipefail
    echo "Zirah for Mac: ${mac:-none}"
    # Two image releases are kept (the newest two): the older ones to take
    # down once this one is up and marked latest (keeps their tags)
    # (all but the last two lines)
    older=$(cd "$PUBROOT/images" && ls -d v[0-9]* 2> /dev/null | sed 's/^v//' | sort -V | sed -e :a -e '$d;N;2,2ba' -e 'P;D' || true)
    [ -z "$older" ] || echo "Older than the two newest, to take down once this one is latest (the tags stay):"
    for o in $older; do
        echo "    gh release delete v$o --repo $REPO --yes && rm -r ${PUBROOT#"$ROOT"/}/images/v$o"
    done
    manifest
    echo
    echo "The gh commands: scripts/publish.sh$([ "$MODE" = test ] && echo " --test") how github"
    ;;
usb-maker)
    F="${2:-}"
    [ -d "$F" ] || { sed -n '2,58p' "$0" >&2; exit 1; }
    re='^Zirah-USB-Maker-([0-9][0-9.]*)-(macos-universal|windows-x64|windows-arm64|linux-x86_64|linux-aarch64)(-setup)?\.(dmg|app\.zip|exe|AppImage|deb)$'
    files=(); ver=""
    while IFS= read -r f; do
        n=$(basename "$f")
        [[ "$n" =~ $re ]] || continue
        [ -z "$ver" ] || [ "$ver" = "${BASH_REMATCH[1]}" ] || fx_die "$F holds USB Maker $ver and ${BASH_REMATCH[1]}: one version at a time"
        ver=${BASH_REMATCH[1]}
        files+=("$f")
    done < <(find "$F" -type f -name 'Zirah-USB-Maker-*' | sort)
    [ ${#files[@]} -gt 0 ] || fx_die "No Zirah-USB-Maker-<version>-<system>.<dmg|app.zip|exe|AppImage|deb> in $F"
    # Zirah for Mac's zip, if FOLDER has one (at most one version)
    macs=()
    while IFS= read -r f; do
        [[ "$(basename "$f")" =~ ^Zirah-for-Mac-[0-9][0-9.]*\.zip$ ]] && macs+=("$f")
    done < <(find "$F" -type f -name 'Zirah-for-Mac-*.zip' | sort)
    [ ${#macs[@]} -le 1 ] || fx_die "$F holds ${#macs[@]} Zirah for Mac zips: one at a time"
    [ ${#macs[@]} -eq 0 ] || files+=("${macs[@]}")
    UM="$PUBROOT/usb-maker"
    rm -rf "$UM.new"; mkdir -p "$UM.new"
    for f in "${files[@]}"; do
        [ -e "$UM.new/$(basename "$f")" ] && { rm -rf "$UM.new"; fx_die "$(basename "$f") is in $F twice"; }
        cp -c "$f" "$UM.new/" 2> /dev/null || cp "$f" "$UM.new/"
    done
    rm -rf "$UM"; mv "$UM.new" "$UM"
    echo "USB Maker $ver for the next image release (${UM#"$ROOT"/}):"
    (cd "$UM" && ls -lh | awk 'NR > 1 { print "  " $NF " (" $5 ")" }')
    for sys in macos-universal windows-x64 windows-arm64 linux-x86_64 linux-aarch64; do
        ls "$UM"/Zirah-USB-Maker-"$ver"-"$sys"* > /dev/null 2>&1 || echo "  (none for $sys)"
    done
    [ ${#macs[@]} -eq 1 ] || echo "  (no Zirah for Mac)"
    echo "Then scripts/publish.sh$([ "$MODE" = test ] && echo " --test") image TARGET VERSION (again, for a release already made)."
    ;;
check)
    [ -d "$PUBROOT" ] || fx_die "Nothing in ${PUBROOT#"$ROOT"/} yet"
    rc=0
    for d in "$PUBROOT"/images/v*/; do
        d=${d%/}
        [ -f "$d/.line" ] || continue
        echo "images/$(basename "$d"):"
        limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm image-check "$d" "$(fx_pubdir "$(fx_fpr "$d/.line" KEYS)")" "$DEVDIR" - || rc=1
    done
    for line in "$PUBROOT"/*/.line; do
        [ -f "$line" ] || continue
        d=$(dirname "$line")
        PUBDIR=$(fx_pubdir "$(sed -n 's/^KEYS=//p' "$line")")
        for ch in "$d"/*/; do
            ch=${ch%/}
            echo "$(basename "$d")/$(basename "$ch"):"
            check_dir "$ch" "$(sed -n 's/^ARCH=//p' "$line")" "$PUBDIR" || rc=1
        done
    done
    exit $rc
    ;;
serve)
    PORT="${2:-8431}"
    [[ "$PORT" =~ ^[0-9]+$ ]] || fx_die "PORT: a number"
    [ -d "$PUBROOT" ] || fx_die "Nothing in ${PUBROOT#"$ROOT"/} yet"
    echo "Serving ${PUBROOT#"$ROOT"/}/ on http://127.0.0.1:$PORT/ (QEMU: http://10.0.2.2:$PORT/); Ctrl-C stops it."
    exec python3 -I "$ROOT/scripts/range-server.py" --port "$PORT" --directory "$PUBROOT"
    ;;
how) if [ "${2:-}" = github ]; then how_github; else how; fi ;;
*) sed -n '2,58p' "$0" >&2; exit 1 ;;
esac
