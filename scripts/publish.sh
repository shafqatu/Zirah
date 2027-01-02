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
#       From 0.9.12 the download is an .iso (docs/design.md, ".iso
#       downloads"): zirah_VERSION_<arch>.iso, made from the stick image in
#       the build VM (scripts/iso-pack.py: a USB stick, a DVD and a virtual
#       machine's disc at once), and the .raw.zst below is made from it for
#       USB Makers before 0.3.0. scripts/release.conf's Mirror= is named in
#       each description; an .iso of 2 GiB or more is on the mirror only
#       (GitHub takes no bigger file), and its description says where.
#       Adds a release build's stick image (out/<target>-release/zirah_VERSION.raw,
#       what USB Maker writes) to out/publish/images/vVERSION/: the assets of
#       the GitHub release vVERSION, marked latest (USB Maker reads
#       releases/latest/download/SHA256SUMS). zirah_VERSION_<arch>.raw.zst, in
#       1 GiB parts (.001, .002, …) when over 2,000,000,000 bytes, and
#       zirah_VERSION_<arch>.json naming the raw image, the .zst and each part
#       (scripts/image-pack.py). One SHA256SUMS for both architectures, signed
#       with the release keys updates use; ML-DSA-65 with the context string
#       zirah-images, so it never passes as an update list. TARGET as for
#       add; a PC's image is x86-64-sealed-hardware. Only Zirah's own files:
#       from 0.9.9 USB Maker and Zirah for Mac have releases of their own
#       (below); it says which of theirs go with this Zirah, or that one's
#       code changed since its last release. Its name ("Zirah 0.9 Beta")
#       comes from scripts/release.conf at build time; a beta or rc is added
#       to the beta channel only.
#   scripts/publish.sh usb-maker FOLDER COMMIT
#       Zirah USB Maker's own release: its builds from FOLDER (and folders in
#       it, as gh run download leaves them), Zirah-USB-Maker-<version>-<system>.<dmg|app.zip|exe|AppImage|deb>,
#       one version, built from COMMIT (the run's commit: its version must be
#       the one in usb-maker/src-tauri/tauri.conf.json there), into
#       out/publish/usb-maker/v<version>/: the assets of the GitHub release
#       usb-maker-v<version>, never "latest". Its own SHA256SUMS, signed as
#       an image release's is (ML-DSA context zirah-images too, so the
#       download page's commands check it; it names no Zirah image, so USB
#       Maker never takes it for one). Refused when its code at COMMIT is
#       the same as at its last release (a tool gets a new release only
#       when its own code changes), or that version came from another commit.
#   scripts/publish.sh mac ZIP COMMIT
#       The same for Zirah for Mac: Zirah-for-Mac-<version>.zip (or a FOLDER
#       with one), built from COMMIT (the zip's build number must be COMMIT's
#       count of commits; .github/workflows/mac.yml takes the version from a
#       mac-v<version> tag), into out/publish/mac/v<version>/: the release
#       mac-v<version>, never "latest".
#   scripts/publish.sh remote FOLDER COMMIT
#       The same for the Zirah Remote app (from 0.9.12: see and use a Zirah
#       from a Mac, a Windows PC or another Linux): its builds from FOLDER,
#       Zirah-Remote-<version>-<system>.<dmg|app.zip|exe|AppImage|deb> as
#       .github/workflows/zirah-remote.yml makes them, one version (the one in
#       remote-app/src-tauri/tauri.conf.json at COMMIT), into
#       out/publish/remote/v<version>/: the release remote-v<version>, never
#       "latest". zirah.org/remote links to its newest release.
#   scripts/publish.sh mirror VERSION
#       images/vVERSION/ onto the mirror (scripts/release.conf's Mirror=,
#       sourceforge:PROJECT): every file but SHA256SUMS first, then the two
#       signatures and SHA256SUMS, into vVERSION/, and the same three into
#       latest/ (where USB Maker looks when GitHub doesn't answer). Over
#       rsync and SSH to frs.sourceforge.net, as the account SourceForgeUser=
#       in the main checkout's out/release-local.conf (or ZIRAH_SF_USER), with
#       the opened release key image's sourceforge/upload_ed25519 (or
#       ZIRAH_SF_KEY); a broken upload goes on where it stopped, by itself
#       after a network error (up to 5 tries: ZIRAH_SF_TRIES, the first
#       pause ZIRAH_SF_PAUSE=30 seconds, then longer). Then mirror-check.
#       Updates never go there.
#   scripts/publish.sh mirror-login
#       Signs in to SourceForge the way mirror does and lists the project's
#       files: does the upload key work yet? (Needs the key image open.)
#   scripts/publish.sh mirror-remove VERSION
#       Takes an older release's folder vVERSION/ off the mirror, as its GitHub
#       page goes (two image releases are kept there too; latest/ stays). It
#       refuses either of the two newest version folders. (Key image open.)
#   scripts/publish.sh mirror-check VERSION
#       Does the mirror serve images/vVERSION's SHA256SUMS, at vVERSION/ and
#       at latest/, and every file a description sends there, at its size?
#       (Mirrors take a while to fill: it asks again for up to 30 minutes.)
#   scripts/publish.sh check
#       Checks everything in out/publish/ again (no keys needed).
#   scripts/publish.sh serve [PORT]
#       Serves out/publish/ on http://127.0.0.1:PORT/ (8431) for testing, with
#       byte ranges as GitHub answers them (scripts/range-server.py); a QEMU
#       machine reaches it as http://10.0.2.2:PORT/.
#   scripts/publish.sh how [github]
#       How to upload out/publish/ to a static host; "github": the exact gh
#       commands that put each channel onto its GitHub release (when the
#       images were built with ZIRAH_UPDATE_URL=https://github.com/OWNER/REPO/releases/download/{arch}-{channel}),
#       and each tool release (first: an image release's notes link to them).
#       Prints only; runs nothing.
#
# Only the release marked "latest" on GitHub is ever a Zirah image release
# (vVERSION): USB Maker and Zirah for Mac find Zirah through it. The update
# channels' releases and the tools' are created and published --latest=false.
# Two image releases are kept; the tools' releases are never taken down.
# ZIRAH_RELEASES_REPO (owner/repo, default shafqatu/Zirah, as USB Maker's)
# is where the tools' releases go.
#
# --test (before the command) does the same with --release-test builds
# (out/<target>-release-test/) into out/publish-test/, signed with the key
# image they were built with (a TEST RELEASE one, usually; the tools' with
# the TEST RELEASE one).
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
    # --- stick images (an images/v<version>/ folder: one GitHub release) and
    # the tools' own releases (usb-maker/v<version>/, mac/v<version>/: one each)
    UM_RE='Zirah-USB-Maker-[0-9][0-9.]*-\(macos-universal\|windows-x64\|windows-arm64\|linux-x86_64\|linux-aarch64\)\(-setup\)?\.\(dmg\|app\.zip\|exe\|AppImage\|deb\)'
    MAC_RE='Zirah-for-Mac-[0-9][0-9.]*\.zip'
    RM_RE='Zirah-Remote-[0-9][0-9.]*-\(macos-universal\|windows-x64\|windows-arm64\|linux-x86_64\|linux-aarch64\)\(-setup\)?\.\(dmg\|app\.zip\|exe\|AppImage\|deb\)'
    # The version a release folder is for (v0.9.9, or .v0.9.9.new while it's made)
    dirver() { local v; v=$(basename "$DIR"); v=${v#.}; v=${v#v}; echo "${v%.new}"; }
    # Up to 0.9.8 an image release also carried USB Maker and Zirah for Mac;
    # from 0.9.9 they have releases of their own and an image release only Zirah's files
    withtools() { [ "$(printf '%s\n' "$(dirver)" 0.9.8 | sort -V | head -n 1)" = "$(dirver)" ]; }
    imgfiles() { (cd "$DIR" && if withtools; then
                      find . -maxdepth 1 -type f \( -name 'zirah_*.raw.zst' -o -name 'zirah_*.raw.zst.[0-9][0-9][0-9]' -o -name 'zirah_*.json' \
                                                    -o -regex "\./$UM_RE" -o -regex "\./$MAC_RE" \) -printf '%f\n'
                  else
                      find . -maxdepth 1 -type f \( -name 'zirah_*.raw.zst' -o -name 'zirah_*.raw.zst.[0-9][0-9][0-9]' -o -name 'zirah_*.json' \
                                                    -o -name 'zirah_*.iso' \) -printf '%f\n'
                  fi | sort); }
    toolfiles() { (cd "$DIR" && case "$TOOL" in
                      usb-maker) find . -maxdepth 1 -type f -regex "\./$UM_RE" -printf '%f\n' ;;
                      mac) find . -maxdepth 1 -type f -regex "\./$MAC_RE" -printf '%f\n' ;;
                      remote) find . -maxdepth 1 -type f -regex "\./$RM_RE" -printf '%f\n' ;;
                  esac | sort); }
    # Sign the folder's list (LISTFN names its files) with the release keys:
    # GnuPG, and ML-DSA-65 with the context string zirah-images
    sign_list() {   # LISTFN
        case "$KEYS" in /run/zirah-release-??????) ;; *) echo "No release keys loaded" >&2; exit 1 ;; esac
        (cd "$DIR" && "$1" | xargs -r sha256sum > SHA256SUMS)
        h=$(mktemp -d "$KEYS/gnupg.XXXXXX")
        gpg --homedir "$h" --batch --quiet --import "$KEYS/updates-signing.asc"
        gpg --homedir "$h" --batch --yes --detach-sign --output "$DIR/SHA256SUMS.gpg" "$DIR/SHA256SUMS"
        gpgconf --homedir "$h" --kill all 2> /dev/null || true
        rm -rf "$h"
        openssl pkeyutl -sign -inkey "$KEYS/mldsa.key" -rawin -in "$DIR/SHA256SUMS" -out "$DIR/SHA256SUMS.mldsa" \
            -pkeyopt context-string:zirah-images
        echo "Signed SHA256SUMS ($(grep -c . "$DIR/SHA256SUMS") files): GnuPG and ML-DSA-65 (zirah-images)"
    }
    # Check it: the list names exactly the files there (and nothing else is
    # there), each one's SHA-256, both signatures with the release keys and
    # not with the development ones. In the folder afterwards; bad() counts.
    check_list() {   # LISTFN
        local gpgfpr DEVRING DEVML extra st h
        gpgfpr=$(sed -n 's/^GPG_FPR=//p' "$PUB/FINGERPRINTS")
        DEVRING="$DEVDIR/mkosi.extra/usr/lib/systemd/import-pubring.gpg"
        DEVML="$DEVDIR/mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem"
        cd "$DIR"
        [ -f SHA256SUMS ] && [ -f SHA256SUMS.gpg ] && [ -f SHA256SUMS.mldsa ] || { echo "  REFUSED: $DIR lacks SHA256SUMS or a signature" >&2; exit 1; }
        diff <("$1") <(awk '{ sub(/^\*/, "", $2); print $2 }' SHA256SUMS | sort) > /dev/null || bad "SHA256SUMS doesn't list exactly the files in the folder"
        extra=$(ls | grep -v -x -e 'SHA256SUMS' -e 'SHA256SUMS.gpg' -e 'SHA256SUMS.mldsa' | grep -v -x -F -f <("$1") || true)
        [ -z "$extra" ] || bad "files that don't belong in the release: $(printf '%s ' $extra)"
        sha256sum --quiet -c SHA256SUMS || bad "a file doesn't match its SHA-256"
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
    }
    if [ "$sub" = image-sign ]; then
        sign_list imgfiles
        exit 0
    fi
    if [ "$sub" = image-check ]; then
        fail=0
        bad() { echo "  REFUSED: $*" >&2; fail=1; }
        check_list imgfiles
        python3 -I "$(dirname "$0")/image-pack.py" check "$DIR" || bad "the images and their descriptions don't check out"
        for iso in "$DIR"/zirah_*.iso; do
            [ -f "$iso" ] || continue
            python3 -I "$(dirname "$0")/iso-pack.py" check "$iso" || bad "$(basename "$iso") isn't a whole Zirah .iso"
        done
        [ $fail = 0 ] || { echo "REFUSED: $DIR doesn't check out" >&2; exit 1; }
        echo "  Everything in images/$(basename "$DIR") checks out."
        exit 0
    fi
    if [ "$sub" = tool-sign ] || [ "$sub" = tool-check ]; then
        TOOL=$ARCH
        case "$TOOL" in usb-maker|mac|remote) ;; *) echo "No such tool: $TOOL" >&2; exit 1 ;; esac
        if [ "$sub" = tool-sign ]; then sign_list toolfiles; exit 0; fi
        fail=0
        bad() { echo "  REFUSED: $*" >&2; fail=1; }
        check_list toolfiles
        # One version, the folder's; Zirah for Mac is one zip
        if [ "$TOOL" = usb-maker ]; then
            vers=$(toolfiles | sed -E 's/^Zirah-USB-Maker-([0-9][0-9.]*)-.*$/\1/' | sort -u | paste -sd' ' -)
        elif [ "$TOOL" = remote ]; then
            vers=$(toolfiles | sed -E 's/^Zirah-Remote-([0-9][0-9.]*)-.*$/\1/' | sort -u | paste -sd' ' -)
        else
            vers=$(toolfiles | sed -E 's/^Zirah-for-Mac-([0-9][0-9.]*)\.zip$/\1/' | sort -u | paste -sd' ' -)
            [ "$(toolfiles | grep -c .)" = 1 ] || bad "Zirah for Mac's release holds one zip"
        fi
        [ -n "$vers" ] || bad "no builds in it"
        [ "$vers" = "$(dirver)" ] || bad "the builds are version ${vers:-none}, the release $(dirver)"
        [ $fail = 0 ] || { echo "REFUSED: $DIR doesn't check out" >&2; exit 1; }
        echo "  Everything in $TOOL/$(basename "$DIR") checks out."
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

# What this script does (the comment at its top)
usage() { sed -n '2,/^set -euo pipefail$/p' "$0" | sed '$d' >&2; }

# From 0.9.12 a version's download is an .iso (scripts/iso-pack.py)
with_iso() { [ "$(printf '%s\n' "$1" 0.9.12 | sort -V | head -n 1)" = 0.9.12 ]; }
# The download mirror (scripts/release.conf: Mirror=sourceforge:PROJECT, or
# nothing): its project, and the address of a version's folder there
mirror_project() {
    local m
    m=$(sed -n 's/^Mirror=[[:space:]]*//p' "$ROOT/scripts/release.conf" | tail -n 1 | tr -d '[:space:]')
    case "$m" in
        "") ;;
        sourceforge:*) [[ "${m#sourceforge:}" =~ ^[a-z0-9][a-z0-9-]*$ ]] || fx_die "scripts/release.conf: Mirror=sourceforge:PROJECT, a SourceForge project name"
                       echo "${m#sourceforge:}" ;;
        *) fx_die "scripts/release.conf: Mirror is sourceforge:PROJECT or nothing (not '$m')" ;;
    esac
}
mirror_url() { local p; p=$(mirror_project); [ -z "$p" ] || echo "https://downloads.sourceforge.net/project/$p/v$1/"; }
# Signing in to the mirror. The account: ZIRAH_SF_USER, or SourceForgeUser= in
# the main checkout's out/release-local.conf (out/ is never committed: the
# name stays out of the public repository). Its upload key: the opened
# release key image's sourceforge/upload_ed25519 (scripts/release-keys.sh
# sourceforge-key), or ZIRAH_SF_KEY. The key is read once, on stdin, into an
# ssh-agent of this run's own, stopped when the run ends: it's never copied,
# and the image's owners and permissions (Finder opens it "noowners") don't
# matter. SourceForge's host keys are pinned (scripts/sourceforge-known-hosts),
# and ssh gets a config file of its own, so no path with spaces passes
# through rsync's -e. Sets SSH (for rsync -e) and SFTP (for sftp).
LOCALCONF="$(dirname "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir 2> /dev/null || echo "$ROOT/.git")")/out/release-local.conf"
sf_user() {
    local u="${ZIRAH_SF_USER:-}"
    [ -n "$u" ] || [ ! -f "$LOCALCONF" ] || u=$(sed -n 's/^SourceForgeUser=[[:space:]]*//p' "$LOCALCONF" | tail -n 1 | tr -d '[:space:]')
    printf '%s\n' "$u"
}
sf_key() { printf '%s\n' "${ZIRAH_SF_KEY:-/Volumes/$(fx_volname release)/sourceforge/upload_ed25519}"; }
SF_DIR="" SF_AGENT=""
sf_logout() {
    [ -z "$SF_AGENT" ] || kill "$SF_AGENT" 2> /dev/null || true
    [ -z "$SF_DIR" ] || rm -rf "$SF_DIR"
    SF_AGENT="" SF_DIR=""
}
sf_login() {
    local u k
    u=$(sf_user); k=$(sf_key)
    [ -n "$u" ] || fx_die "No SourceForge user name: put SourceForgeUser=NAME in $LOCALCONF (out/ is never committed), or set ZIRAH_SF_USER"
    [[ "$u" =~ ^[a-z0-9][a-z0-9_-]*$ ]] || fx_die "SourceForge user name '$u': lower-case letters, digits, - and _"
    if [ ! -f "$k" ]; then
        [ -n "${ZIRAH_SF_KEY:-}" ] || [ -d "/Volumes/$(fx_volname release)" ] \
            || fx_die "The release key image isn't open (its sourceforge/upload_ed25519 signs in to SourceForge): scripts/release-keys.sh mount (you)"
        fx_die "No SSH key $k for SourceForge (scripts/release-keys.sh sourceforge-key makes one, by you)"
    fi
    [ -f "$k.pub" ] || fx_die "No $k.pub beside the SourceForge key"
    command -v ssh-agent > /dev/null && command -v rsync > /dev/null || fx_die "missing: ssh-agent or rsync"
    SF_DIR=$(mktemp -d "${TMPDIR:-/tmp}/zirah-sf.XXXXXX")
    trap sf_logout EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    # (only this run's own agent is ever stopped, never one of the shell's)
    unset SSH_AGENT_PID
    eval "$(ssh-agent -s -a "$SF_DIR/agent")" > /dev/null || true
    SF_AGENT=${SSH_AGENT_PID:-}
    [ -n "$SF_AGENT" ] && [ -S "$SF_DIR/agent" ] || fx_die "ssh-agent didn't start"
    ssh-add -q - < "$k" 2> /dev/null || fx_die "The SourceForge key $k didn't load (an SSH private key without a passphrase is expected)"
    cp "$k.pub" "$SF_DIR/upload.pub"
    grep -v '^#' "$ROOT/scripts/sourceforge-known-hosts" > "$SF_DIR/known_hosts"
    cat > "$SF_DIR/config" <<EOF
Host frs.sourceforge.net
    User $u
    IdentityAgent $SF_DIR/agent
    IdentityFile $SF_DIR/upload.pub
    IdentitiesOnly yes
    BatchMode yes
    StrictHostKeyChecking yes
    UserKnownHostsFile $SF_DIR/known_hosts
    GlobalKnownHostsFile /dev/null
    ConnectTimeout 30
    ServerAliveInterval 30
    ServerAliveCountMax 6
    # SourceForge's server has no post-quantum key exchange; what goes there
    # is public and signed, so only that warning is left out
    IgnoreUnknown WarnWeakCrypto
    WarnWeakCrypto no-pq-kex
EOF
    SSH="ssh -F $SF_DIR/config"
    SFTP="sftp -F $SF_DIR/config"
}
# rsync to SourceForge (after sf_login), run from the files' folder. After a
# network error it goes again by itself: three times in 0.9.13's release (1 Jan
# 2027) an upload stopped with "Can't assign requested address" and went on
# fine when started again by hand. Up to SF_TRIES tries, the pauses between
# them growing (SF_PAUSE seconds, then twice that…); with --partial each try
# goes on from where the last one stopped. Only a network error: anything else
# (the key refused, the server's key not the pinned one, a file or folder
# that isn't there, a full disk) stops at once, as it always did.
SF_TRIES=${ZIRAH_SF_TRIES:-5}
SF_PAUSE=${ZIRAH_SF_PAUSE:-30}
[[ "$SF_TRIES" =~ ^[1-9][0-9]?$ ]] || SF_TRIES=5
[[ "$SF_PAUSE" =~ ^[0-9]{1,4}$ ]] || SF_PAUSE=30
SF_NETWORK="Can't assign requested address|Cannot assign requested address|Connection reset|Connection refused|Connection timed out|Operation timed out|timed out|Network is unreachable|Network is down|No route to host|Host is down|Broken pipe|Could not resolve hostname|nodename nor servname|Temporary failure in name resolution|Name or service not known|connection unexpectedly closed|Connection closed by|kex_exchange_identification|Software caused connection abort|unexpected end of file|Timeout, server"
SF_FATAL="Permission denied|Host key verification failed|REMOTE HOST IDENTIFICATION HAS CHANGED|No such file or directory|No space left|Disk quota exceeded|Too many authentication failures|[Aa]uthentication fail"
sf_rsync() {   # RSYNC ARGUMENTS…
    local try=1 rc pause=$SF_PAUSE err="$SF_DIR/rsync.err"
    while :; do
        rc=0
        rsync -e "$SSH" "$@" < /dev/null 2> "$err" || rc=$?
        cat "$err" >&2
        [ "$rc" -ne 0 ] || return 0
        if [ "$try" -ge "$SF_TRIES" ] || ! grep -Eq "$SF_NETWORK" "$err" || grep -Eq "$SF_FATAL" "$err"; then
            return "$rc"
        fi
        echo "  rsync stopped on a network error (code $rc, try $try of $SF_TRIES): again in $pause s, from where it stopped" >&2
        sleep "$pause"
        try=$((try + 1)) pause=$((pause * 2))
    done
}
# Is every file the folder's SHA256SUMS names served by the mirror at DIRURL,
# SHA256SUMS itself the same? (the names, then the list's own bytes)
mirror_serves() {   # FOLDER DIRURL [FILES…]
    local d=$1 url=$2 f want got
    shift 2
    got=$(curl -fsSL --retry 3 --max-time 120 "${url}SHA256SUMS" 2> /dev/null) || return 1
    [ "$got" = "$(cat "$d/SHA256SUMS")" ] || return 1
    for f in "$@"; do
        want=$(stat -f %z "$d/$f")
        got=$(curl -fsSIL --retry 3 --max-time 120 "$url$f" 2> /dev/null | tr -d '\r' | awk 'tolower($1) == "content-length:" { n = $2 } END { print n }')
        [ "$got" = "$want" ] || { echo "  $f: the mirror gives ${got:-nothing}, not $want bytes"; return 1; }
    done
}

# Check one channel folder in the VM (public keys only)
check_dir() {   # DIR ARCH PUBDIR
    limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm check "$1" "$3" "$DEVDIR" "$2"
}

# The tools with releases of their own (from 0.9.9): Zirah USB Maker
# (usb-maker-v<version>) and Zirah for Mac (mac-v<version>); from 0.9.12 the
# Zirah Remote app (remote-v<version>)
TOOLS="usb-maker mac remote"
tool_name() { case "$1" in usb-maker) echo "Zirah USB Maker" ;; mac) echo "Zirah for Mac" ;; remote) echo "Zirah Remote" ;; esac; }
# Its code: what its builds are made from (the folders .github/workflows/usb-maker.yml
# and mac.yml check out), less what doesn't go into the app. A tool gets a new
# release only when this changes. Git pathspecs, no spaces or wildcards.
tool_paths() {
    case "$1" in
    usb-maker) echo "usb-maker scripts/notices keys/release :(exclude)usb-maker/README.md :(exclude)usb-maker/core/tests :(exclude)keys/release/README.md" ;;
    mac) echo "mac usb-maker/core usb-maker/ui usb-maker/src-tauri/icons keys/release :(exclude)mac/README.md :(exclude)usb-maker/core/tests :(exclude)keys/release/README.md" ;;
    remote) echo "remote-app src/remote/line scripts/notices keys/release :(exclude)keys/release/README.md :(exclude)remote-app/README.md :(exclude)remote-app/src-tauri/tests :(exclude)src/remote/line/debian-cargo.toml :(exclude)src/remote/line/examples" ;;
    esac
}
# Where its releases go: the repository USB Maker and Zirah for Mac download Zirah from
tool_repo() {
    local r=${ZIRAH_RELEASES_REPO:-shafqatu/Zirah}
    [[ "$r" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || fx_die "ZIRAH_RELEASES_REPO=$r isn't owner/repo"
    echo "$r"
}
# Its releases so far, oldest first, "VERSION COMMIT": the tags <tool>-v<version>
# (git fetch zirah --tags brings GitHub's) and the folders made here. A tag
# and a folder of one version must name one commit.
tool_releases() {   # TOOL
    local t=$1 tag v c d
    {
        for tag in $(git -C "$ROOT" tag -l "$t-v*"); do
            v=${tag#"$t"-v}
            [[ "$v" =~ ^[0-9]+(\.[0-9]+)*$ ]] || continue
            c=$(git -C "$ROOT" rev-parse --verify --quiet "$tag^{commit}") || continue
            echo "$v $c"
        done
        for d in "$PUBROOT/$t"/v*/; do
            [ -f "$d.line" ] || continue
            echo "$(fx_fpr "$d.line" VERSION) $(fx_fpr "$d.line" COMMIT)"
        done
    } | sort -u | sort -t' ' -k1,1V | awk '
        $1 == v && $2 != c { printf "%s-v%s: commit %s and commit %s (a tag and a folder of releases here)\n", t, v, c, $2 > "/dev/stderr"; bad = 1 }
        $1 != v { print } { v = $1; c = $2 }
        END { exit bad }' t="$t" || fx_die "Two commits for one $(tool_name "$t") version (above): the tag is the release's source"
}
# Which release of the tool goes with Zirah built from COMMIT (one line)
tool_status() {   # TOOL COMMIT
    local t=$1 c=$2 last v lc n
    last=$(tool_releases "$t" | tail -n 1)
    if [ -z "$last" ]; then
        echo "$(tool_name "$t"): no release of its own yet (scripts/publish.sh$([ "$MODE" = test ] && echo " --test") $t …)"
        return 0
    fi
    v=${last%% *}; lc=${last#* }
    # shellcheck disable=SC2046
    if git -C "$ROOT" diff --quiet "$lc" "$c" -- $(tool_paths "$t"); then
        echo "$(tool_name "$t"): $t-v$v, https://github.com/$(tool_repo)/releases/tag/$t-v$v (its code is the same at ${c:0:8})"
    else
        # shellcheck disable=SC2046
        n=$(git -C "$ROOT" rev-list --count "$lc..$c" -- $(tool_paths "$t"))
        echo "$(tool_name "$t"): its code changed after $t-v$v (${n} commits up to ${c:0:8}): a release of its own is due once its version is raised (scripts/publish.sh$([ "$MODE" = test ] && echo " --test") $t …)"
    fi
}
# The tag of the tool's newest release (nothing if none), for an image release's notes
tool_tag() { local l; l=$(tool_releases "$1" | tail -n 1); [ -z "$l" ] || echo "$1-v${l%% *}"; }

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
        for t in $TOOLS; do
            for d in "$PUBROOT/$t"/v*/; do
                d=${d%/}
                [ -f "$d/SHA256SUMS" ] && [ -f "$d/.line" ] || continue
                echo
                echo "$(tool_name "$t") $(fx_fpr "$d/.line" VERSION) (GitHub release $t-$(basename "$d"), never latest, of $(fx_fpr "$d/.line" REPO), from $(fx_fpr "$d/.line" COMMIT | cut -c1-8)): SHA256SUMS $(shasum -a 256 "$d/SHA256SUMS" | cut -d' ' -f1)"
                echo "  $(grep -c . "$d/SHA256SUMS") files, $(du -ch "$d"/Zirah-* | tail -n 1 | cut -f1)"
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
    # The tools' own releases first: an image release's notes link to them
    for t in $TOOLS; do
        for d in "$PUBROOT/$t"/v*/; do
            d=${d%/}
            [ -f "$d/SHA256SUMS" ] && [ -f "$d/.line" ] || continue
            repo=$(fx_fpr "$d/.line" REPO); v=$(fx_fpr "$d/.line" VERSION); tag=$t-v$v; dir=${d#"$ROOT"/}; commit=$(fx_fpr "$d/.line" COMMIT)
            name="$(tool_name "$t") $v"
            found=yes
            if [ -f "$ROOT/docs/release-notes/$tag.md" ]; then
                notes="--notes-file '$ROOT/docs/release-notes/$tag.md'"
            elif [ "$t" = remote ]; then
                notes="--notes \"Zirah Remote $v lets you see and use your Zirah from a Mac, a Windows PC or another Linux, over Zirah's own line: post-quantum sealed (X25519MLKEM768), quick on slow links. On the Zirah, choose Pair an app in Control Panel › Sharing & Casting, and type the six numbers its screen shows. Choose the file for your computer below. SHA256SUMS lists every file, signed with Zirah's release keys (SHA256SUMS.gpg and SHA256SUMS.mldsa), as Zirah's own releases are. The source code is at the bottom.\""
            elif [ "$t" = usb-maker ]; then
                notes="--notes \"Zirah USB Maker $v puts Zirah on a USB stick, on Windows, macOS or Linux. It downloads the newest Zirah from https://github.com/$repo/releases/latest, checks both of its signatures and writes the stick; it can also write an image you downloaded. Choose the file for your computer below. SHA256SUMS lists every file, signed with Zirah's release keys (SHA256SUMS.gpg and SHA256SUMS.mldsa), as Zirah's own releases are. The source code is at the bottom.\""
            else
                notes="--notes \"Zirah for Mac $v runs Zirah in a window on a Mac with an Apple chip (M1 or newer) and macOS 14 or newer, with no USB stick. It downloads the newest Zirah from https://github.com/$repo/releases/latest and checks both of its signatures. Unzip it and move Zirah to Applications; the first time, open System Settings › Privacy & Security and choose Open Anyway. SHA256SUMS lists the zip, signed with Zirah's release keys (SHA256SUMS.gpg and SHA256SUMS.mldsa). The source code is at the bottom.\""
            fi
            # Publishing makes the tag, and a tag runs the tool's workflow as it
            # is at that commit: up to 0.9.8 that one also made a draft release
            # of its own, which would make this one a draft again and put
            # rebuilt, unsigned builds in it. Off while it's published, then.
            case "$t" in usb-maker) wf=usb-maker.yml ;; remote) wf=zirah-remote.yml ;; *) wf=mac.yml ;; esac
            off="" on=""
            if git -C "$ROOT" show "$commit:.github/workflows/$wf" 2> /dev/null | grep -q '^  release:'; then
                off="gh workflow disable $wf --repo $repo   # ${commit:0:8}'s $wf would make a release of its own on the tag"$'\n'
                on=$'\n'"sleep 60; gh workflow enable $wf --repo $repo"
            fi
            cat <<EOF
# ---- $name -> https://github.com/$repo/releases/tag/$tag (its own release, never "latest")
# USB Maker and Zirah for Mac find Zirah through the release marked latest, so
# that one is always a Zirah image release: this one is made and published
# with --latest=false (publishing a draft makes it latest unless told not to).
# It's never taken down: the two-releases rule counts Zirah's image releases only.
# Once: the release, as a draft first. Its tag is the commit the builds came from.
gh api repos/$repo/commits/$commit --silent || echo "Push commit $commit to $repo first (git push)"
gh release view $tag --repo $repo > /dev/null 2>&1 || gh release create $tag --repo $repo --draft --target $commit --latest=false --title "$name" $notes

# Then, from the folder:
cd $dir
have=\$(gh api "repos/$repo/releases?per_page=100" --jq '.[] | select(.tag_name == "$tag") | .assets[] | "\\(.name) \\(.digest // "-")"')
# 1. Each build that isn't there as it is now
while read -r sum f; do printf '%s\n' "\$have" | grep -qxF "\$f sha256:\$sum" || gh release upload $tag "\$f" --repo $repo --clobber < /dev/null; done < SHA256SUMS
# 2. The two signatures, then SHA256SUMS last
gh release upload $tag SHA256SUMS.gpg SHA256SUMS.mldsa --repo $repo --clobber
gh release upload $tag SHA256SUMS --repo $repo --clobber
# 3. Files the list doesn't name
for f in \$(printf '%s\n' "\$have" | cut -d' ' -f1); do case "\$f" in SHA256SUMS*) continue ;; esac; [ -e "\$f" ] || gh release delete-asset $tag "\$f" --repo $repo --yes; done
# 4. Published, and not "latest"
${off}gh release edit $tag --repo $repo --draft=false --latest=false${on}
# 5. Check: it serves this SHA256SUMS, and the latest release is still a Zirah image release
curl -fsSL https://github.com/$repo/releases/download/$tag/SHA256SUMS | diff - SHA256SUMS && echo "$tag serves this SHA256SUMS"
latest=\$(gh api repos/$repo/releases/latest --jq .tag_name); case "\$latest" in v[0-9]*) echo "Latest is still \$latest" ;; *) echo "STOP: \$latest is marked latest; mark the newest Zirah release latest again (gh release edit vVERSION --repo $repo --latest)" ;; esac
cd - > /dev/null
# The website takes the tools from their newest releases: it's built again
# on this release (if this tag's .github/workflows/website.yml knows tool
# tags, from 0.9.9), else by hand: gh workflow run website.yml --repo $repo --ref main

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
        # USB Maker and Zirah for Mac aren't in it: the notes link to their
        # own newest releases (scripts/publish.sh usb-maker, mac)
        umt=$(tool_tag usb-maker); mact=$(tool_tag mac)
        um_link="https://github.com/$repo/releases${umt:+/tag/$umt}"
        mac_link="${mact:+https://github.com/$repo/releases/tag/$mact}"
        # The release's text: docs/release-notes/<tag>.md when it's written
        # (it says it's a beta itself), else a short one
        if [ -f "$ROOT/docs/release-notes/$tag.md" ]; then
            notes="--notes-file '$ROOT/docs/release-notes/$tag.md'"
        else
            notes="--notes \"${first}Get Zirah USB Maker for your computer (Windows, macOS or Linux) from ${umt:+its own release, }$um_link: it writes Zirah to a USB stick and checks every signature.${mac_link:+ On a Mac with an Apple chip, Zirah for Mac runs Zirah in a window: $mac_link.} The images themselves: zirah_${tag#v}_x86-64 for PCs, zirah_${tag#v}_arm64 for ARM computers. The source code is at the bottom.\""
        fi
        cat <<EOF
# ---- stick images $tag -> https://github.com/$repo/releases/tag/$tag (USB Maker reads the latest release)
# Its notes link to USB Maker, $um_link${mac_link:+, and Zirah for Mac, $mac_link}
# (docs/release-notes/$tag.md must too): neither is in this release.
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
# 1. Each image file and description that isn't there as it is now (one made again included);
#    a file of 2 GiB or more is on the mirror only (scripts/publish.sh mirror ${tag#v})
while read -r sum f; do [ "\$(stat -f %z "\$f")" -lt 2147483648 ] || continue; printf '%s\n' "\$have" | grep -qxF "\$f sha256:\$sum" || gh release upload $tag "\$f" --repo $repo --clobber < /dev/null; done < SHA256SUMS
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
  scripts/publish.sh how github too. So are those of USB Maker's and Zirah
  for Mac's own releases (scripts/publish.sh usb-maker, mac: usb-maker-v<version>,
  mac-v<version>) and Zirah Remote's (scripts/publish.sh remote: remote-v<version>),
  which are never marked latest and never taken down.

After uploading, check it from anywhere:
    curl -fsSI ZIRAH_UPDATE_URL/<arch>/stable/SHA256SUMS
EOF
}

case "$CMD" in
add|withdraw)
    T="${2:-}"; V="${3:-}"; CH="${4:-stable}"
    [ -n "$T" ] && [ -n "$V" ] || { usage; exit 1; }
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
    [ -n "$T" ] && [ -n "$V" ] || { usage; exit 1; }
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
        # One source: the same commit, or two commits that differ only in
        # this script, which no image contains (0.9.8: arm64 was built
        # before the fix 569d72da to this script, x86-64 after it)
        OTHER=$(fx_fpr "$LINE" COMMIT)
        if [ "$MODE" != test ] && [ "$OTHER" != "$COMMIT" ]; then
            diff=$(git -C "$ROOT" diff --name-only "$OTHER" "$COMMIT" 2> /dev/null) || diff="?"
            [ "$diff" = scripts/publish.sh ] && { git -C "$ROOT" merge-base --is-ancestor "$OTHER" "$COMMIT" || git -C "$ROOT" merge-base --is-ancestor "$COMMIT" "$OTHER"; } \
                || fx_die "images/v$V was built from commit $OTHER, this one from $COMMIT: one release, one source"
            echo "images/v$V: the other architecture was built from ${OTHER:0:8}, this one from ${COMMIT:0:8}; they differ only in scripts/publish.sh, which no image contains"
        fi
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
    # Only Zirah's own files: USB Maker and Zirah for Mac have releases of
    # their own (scripts/publish.sh usb-maker, mac), never copied into this one
    built=$(date -j -u -f '%Y-%m-%dT%H:%MZ' "$(fx_fpr "$INFO" BUILT)" +%s 2> /dev/null || stat -f %m "$RAW")
    trap 'rm -rf "$NEW"' EXIT
    if with_iso "$V"; then
        # The .iso, made in the build VM (xorriso, mtools), straight into the folder
        ISO="$NEW/zirah_${V}_${ARCH}.iso"
        limactl shell "$VM" -- python3 -I "$ROOT/scripts/iso-pack.py" pack "$RAW" "$ISO" "$V" "$ARCH" "$built" < /dev/null \
            || fx_die "Couldn't make the .iso from $RAW"
        ZIRAH_MIRROR=$(mirror_url "$V") python3 -I "$ROOT/scripts/image-pack.py" pack "$ISO" "$NEW" "$V" "$ARCH" "$built" "$NAME" "$STAGE" \
            || fx_die "Couldn't pack $ISO"
    else
        python3 -I "$ROOT/scripts/image-pack.py" pack "$RAW" "$NEW" "$V" "$ARCH" "$built" "$NAME" "$STAGE" || fx_die "Couldn't pack $RAW"
    fi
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
    # The tools that go with it: their own releases, or that one is due
    for t in $TOOLS; do tool_status "$t" "${COMMIT:-HEAD}"; done
    # Two image releases are kept (the newest two): the older ones to take
    # down once this one is up and marked latest (keeps their tags). Only
    # images/v*: the tools' releases (usb-maker/, mac/) are never taken down.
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
usb-maker|mac|remote)
    TOOL=$CMD; F="${2:-}"; C="${3:-}"
    [ -e "$F" ] && [ -n "$C" ] || { usage; exit 1; }
    TNAME=$(tool_name "$TOOL")
    if [ "$TOOL" = usb-maker ]; then
        re='^Zirah-USB-Maker-([0-9][0-9.]*)-(macos-universal|windows-x64|windows-arm64|linux-x86_64|linux-aarch64)(-setup)?\.(dmg|app\.zip|exe|AppImage|deb)$'
        glob='Zirah-USB-Maker-*'; what='Zirah-USB-Maker-<version>-<system>.<dmg|app.zip|exe|AppImage|deb>'
    elif [ "$TOOL" = remote ]; then
        re='^Zirah-Remote-([0-9][0-9.]*)-(macos-universal|windows-x64|windows-arm64|linux-x86_64|linux-aarch64)(-setup)?\.(dmg|app\.zip|exe|AppImage|deb)$'
        glob='Zirah-Remote-*'; what='Zirah-Remote-<version>-<system>.<dmg|app.zip|exe|AppImage|deb>'
    else
        re='^Zirah-for-Mac-([0-9][0-9.]*)\.zip$'
        glob='Zirah-for-Mac-*.zip'; what='Zirah-for-Mac-<version>.zip'
    fi
    # Its builds in FOLDER (and folders in it, as gh run download leaves
    # them), or the file itself: one version
    files=(); ver=""; names=" "
    while IFS= read -r f; do
        n=$(basename "$f")
        [[ "$n" =~ $re ]] || continue
        [ -z "$ver" ] || [ "$ver" = "${BASH_REMATCH[1]}" ] || fx_die "$F holds $TNAME $ver and ${BASH_REMATCH[1]}: one version at a time"
        ver=${BASH_REMATCH[1]}
        case "$names" in *" $n "*) fx_die "$F holds $n twice (one is $f): give a folder with one copy of each build" ;; esac
        names="$names$n "
        files+=("$f")
    done < <(find "$F" -type f -name "$glob" | sort)
    [ ${#files[@]} -gt 0 ] || fx_die "No $what in $F"
    [[ "$ver" =~ ^[0-9]+(\.[0-9]+)*$ ]] || fx_die "$TNAME $ver: a version is digits and dots, like 0.2.1"
    [ "$TOOL" != mac ] || [ ${#files[@]} -eq 1 ] || fx_die "$F holds ${#files[@]} Zirah for Mac zips: one at a time"
    # The commit they were built from: the release's tag points at it, so its
    # source is the release's "Source code" (GPL). The builds must say so.
    COMMIT=$(git -C "$ROOT" rev-parse --verify --quiet "$C^{commit}") || fx_die "$C isn't a commit this repository has (the one the builds were made from; git fetch zirah first?)"
    if [ "$TOOL" = usb-maker ]; then
        at=$(git -C "$ROOT" show "$COMMIT:usb-maker/src-tauri/tauri.conf.json" 2> /dev/null | python3 -I -c 'import json, sys; print(json.load(sys.stdin)["version"])' 2> /dev/null) || at=""
        [ "$at" = "$ver" ] || fx_die "At ${COMMIT:0:8} USB Maker is ${at:-no version} (usb-maker/src-tauri/tauri.conf.json), these builds $ver: give the commit they were built from (gh run view RUN --json headSha)"
    elif [ "$TOOL" = remote ]; then
        at=$(git -C "$ROOT" show "$COMMIT:remote-app/src-tauri/tauri.conf.json" 2> /dev/null | python3 -I -c 'import json, sys; print(json.load(sys.stdin)["version"])' 2> /dev/null) || at=""
        [ "$at" = "$ver" ] || fx_die "At ${COMMIT:0:8} Zirah Remote is ${at:-no version} (remote-app/src-tauri/tauri.conf.json), these builds $ver: give the commit they were built from (gh run view RUN --json headSha)"
    else
        bv=$(python3 -I - "${files[0]}" <<'PY'
import plistlib, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    p = plistlib.loads(z.read("Zirah.app/Contents/Info.plist"))
print(p.get("CFBundleShortVersionString", "-"), p.get("CFBundleVersion", "-"))
PY
        ) || fx_die "$(basename "${files[0]}") has no Zirah.app/Contents/Info.plist"
        [ "${bv%% *}" = "$ver" ] || fx_die "$(basename "${files[0]}") holds Zirah for Mac ${bv%% *}"
        # (mac/scripts/build.sh: the build number is the count of commits)
        n=$(git -C "$ROOT" rev-list --count "$COMMIT")
        [ "${bv#* }" = "$n" ] || fx_die "$(basename "${files[0]}") was built at a commit with ${bv#* } commits, ${COMMIT:0:8} has $n: give the commit it was built from"
    fi
    # A tool gets a new release only when its own code changes
    rels=$(tool_releases "$TOOL")
    same=$(printf '%s\n' "$rels" | awk -v v="$ver" '$1 == v { print $2 }')
    if [ -n "$same" ]; then
        [ "$same" = "$COMMIT" ] || fx_die "$TOOL-v$ver is commit ${same:0:8}: builds from ${COMMIT:0:8} need a version of their own"
    else
        last=$(printf '%s\n' "$rels" | tail -n 1)
        if [ -n "$last" ]; then
            lv=${last%% *}; lc=${last#* }
            [ "$(printf '%s\n' "$lv" "$ver" | sort -V | tail -n 1)" = "$ver" ] || fx_die "$TNAME $lv is out already: $ver is older"
            # shellcheck disable=SC2046
            if git -C "$ROOT" diff --quiet "$lc" "$COMMIT" -- $(tool_paths "$TOOL"); then
                fx_die "$TNAME's code at ${COMMIT:0:8} is the same as $TOOL-v$lv's (${lc:0:8}): it gets no new release, and Zirah's image releases go with $TOOL-v$lv"
            fi
        fi
    fi
    KEYKIND=release; [ "$MODE" = test ] && KEYKIND=test
    KEYDIR=$(fx_keydir "$KEYKIND") || fx_die "Open the key image: scripts/release-keys.sh$([ "$MODE" = test ] && echo " --test") mount"
    PUBDIR=$(fx_pubdir "$KEYKIND")
    fx_check_keys "$KEYDIR" "$PUBDIR"
    REPO=$(tool_repo)
    D="$PUBROOT/$TOOL/v$ver"
    NEW="$PUBROOT/$TOOL/.v$ver.new"
    rm -rf "$NEW"; mkdir -p "$NEW"
    trap 'rm -rf "$NEW"' EXIT
    for f in "${files[@]}"; do
        [ -e "$NEW/$(basename "$f")" ] && fx_die "$(basename "$f") is in $F twice"
        cp -c "$f" "$NEW/" 2> /dev/null || cp "$f" "$NEW/"
    done
    VMKEYS=$(fx_vm_load "$KEYDIR")
    trap 'fx_vm_unload "$VMKEYS"; rm -rf "$NEW"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    limactl shell "$VM" -- sudo bash "$ROOT/scripts/publish.sh" --in-vm tool-sign "$NEW" "$PUBDIR" "$DEVDIR" "$TOOL" "$VMKEYS"
    fx_vm_unload "$VMKEYS"; VMKEYS=""
    echo "Checking ${NEW#"$ROOT"/}:"
    limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm tool-check "$NEW" "$PUBDIR" "$DEVDIR" "$TOOL" \
        || fx_die "Not published: the folder didn't check out (above)."
    if [ -d "$D" ]; then mv "$D" "$D.old"; fi
    mv "$NEW" "$D"
    rm -rf "$D.old"
    trap - EXIT
    { echo "TOOL=$TOOL"; echo "VERSION=$ver"; echo "KEYS=$KEYKIND"; grep -E '^(GPG_FPR|MLDSA_SHA256)=' "$KEYDIR/FINGERPRINTS"; echo "REPO=$REPO"; echo "COMMIT=$COMMIT"; } > "$D/.line"
    echo "$TOOL/v$ver: $TNAME $ver, built from ${COMMIT:0:8}, for the release $TOOL-v$ver of $REPO (never \"latest\"):"
    (cd "$D" && ls -lh | awk 'NR > 1 { print "  " $NF " (" $5 ")" }')
    if [ "$TOOL" != mac ]; then
        pre=$([ "$TOOL" = usb-maker ] && echo Zirah-USB-Maker || echo Zirah-Remote)
        for sys in macos-universal windows-x64 windows-arm64 linux-x86_64 linux-aarch64; do
            ls "$D"/"$pre"-"$ver"-"$sys"* > /dev/null 2>&1 || echo "  (none for $sys)"
        done
    fi
    manifest
    echo
    echo "The gh commands: scripts/publish.sh$([ "$MODE" = test ] && echo " --test") how github"
    ;;
mirror|mirror-check)
    V="${2:-}"
    [ -n "$V" ] || { usage; exit 1; }
    D="$PUBROOT/images/v$V"
    [ -f "$D/SHA256SUMS" ] && [ -f "$D/SHA256SUMS.gpg" ] && [ -f "$D/SHA256SUMS.mldsa" ] || fx_die "No signed images/v$V (scripts/publish.sh image … $V)"
    [ "$MODE" = release ] || fx_die "The mirror takes real releases only"
    P=$(mirror_project)
    [ -n "$P" ] || fx_die "scripts/release.conf names no mirror (Mirror=)"
    BASE="https://downloads.sourceforge.net/project/$P"
    # The files descriptions send to the mirror (urls): there whatever GitHub has
    ONLY=$(cd "$D" && python3 -I -c 'import json,sys
for f in sys.argv[1:]:
    i = json.load(open(f)).get("iso") or {}
    if i.get("urls"): print(i["name"])' zirah_*.json)
    if [ "$CMD" = mirror ]; then
        sf_login
        DEST="frs.sourceforge.net:/home/frs/project/$P"
        ok=yes
        # Everything but the list first (a broken upload goes on: --partial), then
        # the signatures and the list last, as on GitHub
        files=$(cd "$D" && awk '{ sub(/^\*/, "", $2); print $2 }' SHA256SUMS)
        echo "To $BASE/v$V/ ($(printf '%s\n' $files | grep -c .) files and the list):"
        # shellcheck disable=SC2086
        (cd "$D" && sf_rsync --partial --times --progress $files "$DEST/v$V/") || ok=no
        if [ $ok = yes ]; then
            (cd "$D" && sf_rsync --times SHA256SUMS.gpg SHA256SUMS.mldsa "$DEST/v$V/" \
                && sf_rsync --times SHA256SUMS "$DEST/v$V/") || ok=no
        fi
        if [ $ok = yes ]; then
            (cd "$D" && sf_rsync --times SHA256SUMS.gpg SHA256SUMS.mldsa "$DEST/latest/" \
                && sf_rsync --times SHA256SUMS "$DEST/latest/") || ok=no
        fi
        [ $ok = yes ] || fx_die "The upload to SourceForge stopped (scripts/publish.sh mirror $V again goes on where it stopped)"
        sf_logout
        echo "Uploaded. Checking what the mirror serves:"
    fi
    # Mirrors take a while to fill: up to 30 minutes
    for i in $(seq 1 30); do
        # shellcheck disable=SC2086
        if mirror_serves "$D" "$BASE/v$V/" $ONLY && mirror_serves "$D" "$BASE/latest/"; then
            echo "The mirror serves images/v$V's SHA256SUMS at v$V/ and latest/${ONLY:+, and $(echo $ONLY)}"
            exit 0
        fi
        [ "$i" = 30 ] || { echo "  not yet ($(date +%H:%M)); again in a minute"; sleep 60; }
    done
    fx_die "After 30 minutes the mirror still doesn't serve images/v$V as it is here"
    ;;
mirror-remove)
    V="${2:-}"
    [[ "$V" =~ ^[0-9]+(\.[0-9]+){1,2}$ ]] || { usage; exit 1; }
    [ "$MODE" = release ] || fx_die "The mirror takes real releases only"
    P=$(mirror_project)
    [ -n "$P" ] || fx_die "scripts/release.conf names no mirror (Mirror=)"
    sf_login
    # The version folders there, newest first (sftp echoes its commands: only vN… names count)
    mirror_versions() { printf 'ls -1 /home/frs/project/%s\n' "$P" | $SFTP -q -b - frs.sourceforge.net | sed -n 's|.*/||; /^v[0-9][0-9.]*$/p' | sort -V -r; }
    HAVE=$(mirror_versions) || fx_die "Couldn't list the project $P on SourceForge"
    printf '%s\n' "$HAVE" | grep -qx "v$V" || { echo "The mirror has no v$V/: nothing to take off ($(echo $HAVE))"; exit 0; }
    printf '%s\n' "$HAVE" | head -n 2 | grep -qx "v$V" && fx_die "v$V is one of the two newest folders on the mirror ($(echo $HAVE)): it stays"
    echo "Taking v$V/ off the mirror (the folders there: $(echo $HAVE)):"
    printf 'rm /home/frs/project/%s/v%s/*\nrmdir /home/frs/project/%s/v%s\n' "$P" "$V" "$P" "$V" | $SFTP -q -b - frs.sourceforge.net \
        || fx_die "SourceForge didn't take v$V/ off"
    LEFT=$(mirror_versions) || LEFT="?"
    printf '%s\n' "$LEFT" | grep -qx "v$V" && fx_die "v$V/ is still on the mirror"
    echo "Done: the mirror keeps $(echo $LEFT), and latest/"
    ;;
mirror-login)
    [ "$MODE" = release ] || fx_die "The mirror takes real releases only"
    P=$(mirror_project)
    [ -n "$P" ] || fx_die "scripts/release.conf names no mirror (Mirror=)"
    sf_login
    echo "Signing in to SourceForge as $(sf_user), with the key $(ssh-keygen -lf "$SF_DIR/upload.pub" | awk '{print $2}'):"
    if printf 'ls /home/frs/project/%s\n' "$P" | $SFTP -b - frs.sourceforge.net; then
        echo "The key works: uploads to the project $P can go ahead."
    else
        fx_die "SourceForge didn't let the key in (a key just added to the account can take a while; is its public half in the account's SSH settings, and is the account an admin or release technician of $P?)"
    fi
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
    for t in $TOOLS; do
        for d in "$PUBROOT/$t"/v*/; do
            d=${d%/}
            [ -f "$d/.line" ] || continue
            echo "$t/$(basename "$d"):"
            limactl shell "$VM" -- bash "$ROOT/scripts/publish.sh" --in-vm tool-check "$d" "$(fx_pubdir "$(fx_fpr "$d/.line" KEYS)")" "$DEVDIR" "$t" || rc=1
        done
        # (before 0.9.9, usb-maker/ held the builds for the next image release)
        if ls "$PUBROOT/$t"/Zirah-* > /dev/null 2>&1; then
            echo "$t/: loose builds from before 0.9.9 ($(cd "$PUBROOT/$t" && ls Zirah-* | grep -c .)), in no release; a tool's release is a folder $t/v<version>/ now"
        fi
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
*) usage; exit 1 ;;
esac
