#!/usr/bin/env bash
# Zirah's release signing keys, in an encrypted disk image on this Mac
# (docs/design.md, "Release builds, keys and publishing"; step by step in
# keys/README.md). Run it in your own terminal: it asks for the passphrase
# itself, and nobody else needs to see it.
#
#   scripts/release-keys.sh create     make the image (~/Zirah release keys.dmg,
#                                      AES-256) and every release key inside it;
#                                      exports the public parts to keys/release/
#   scripts/release-keys.sh mount      open it, read-only (for a release build
#                                      or publishing)
#   scripts/release-keys.sh unmount    close it (and clear keys a build left in
#                                      the build VM's memory, if any)
#   scripts/release-keys.sh status     is it open, and the keys' fingerprints
#   scripts/release-keys.sh export     write the public parts to keys/release/ again
#   scripts/release-keys.sh backup [COPY]
#                                      how to copy the image to a USB stick; with
#                                      the path of such a copy, checks it
#   scripts/release-keys.sh sourceforge-key
#                                      add the download mirror's upload key to an
#                                      image made before it (create makes it too)
#                                      and show its public half
#
# --test (any command) works on a TEST RELEASE image instead (~/Zirah TEST
# RELEASE keys.dmg, public parts in keys/release-test/, never committed): keys
# for trying the release tools, marked TEST RELEASE everywhere, which a real
# release (scripts/build.sh … --release) refuses.
#
# The keys are made in a fresh folder inside the opened image and never
# leave it, except: a release build or publish.sh copies them into the build
# VM's memory (a tmpfs) while it runs. The update GPG key is made by the
# build VM's GnuPG in memory (/dev/shm) and written straight into the image,
# because this Mac has no GnuPG; nothing of it stays in the VM.
# ZIRAH_KEYS_IMAGE (ZIRAH_TEST_KEYS_IMAGE) puts the image somewhere else.
set -euo pipefail

FX_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=release-lib.sh
. "$FX_ROOT/scripts/release-lib.sh"

KIND=release
args=()
for a in "$@"; do
    case "$a" in
        --test) KIND=test ;;
        -h|--help) sed -n '2,/^set -euo pipefail$/p' "$0" | sed '$d'; exit 0 ;;
        *) args+=("$a") ;;
    esac
done
set -- "${args[@]+"${args[@]}"}"
CMD="${1:-}"
IMG=$(fx_image "$KIND")
VOLNAME=$(fx_volname "$KIND")
VOL="/Volumes/$VOLNAME"
PUBDIR=$(fx_pubdir "$KIND")
if [ "$KIND" = test ]; then LABEL="Zirah TEST RELEASE"; TFLAG=" --test"; else LABEL="Zirah release"; TFLAG=""; fi

# The passphrase: typed at the terminal (not shown), or one line on stdin
# when there's no terminal (scripted tests with a made-up passphrase). It
# goes to hdiutil on its stdin, never on a command line or into a file.
read_pass() {   # PROMPT [again]
    local p q
    if [ -t 0 ]; then
        IFS= read -r -s -p "$1: " p; echo >&2
        if [ "${2:-}" = again ]; then
            IFS= read -r -s -p "Type it again: " q; echo >&2
            [ "$p" = "$q" ] || { echo "The two didn't match." >&2; return 1; }
            [ ${#p} -ge 12 ] || { echo "Use 12 characters or more (a few unrelated words is good)." >&2; return 1; }
        fi
    else
        IFS= read -r p || true
    fi
    [ -n "$p" ] || { echo "No passphrase given." >&2; return 1; }
    printf '%s' "$p"
}

attach() {   # [-readonly]
    local pw
    pw=$(read_pass "Passphrase for $(basename "$IMG")") || exit 1
    printf '%s\0' "$pw" | hdiutil attach -stdinpass -nobrowse -owners on "$@" "$IMG" 2> >(grep -v -i deprecated >&2) > /dev/null \
        || fx_die "Couldn't open $IMG (wrong passphrase?)"
    pw=""
    [ -f "$VOL/keys/KIND" ] || { hdiutil detach "$VOL" > /dev/null 2>&1 || true; fx_die "$VOLNAME has no keys/ folder"; }
}

show_fprs() {   # FINGERPRINTS file
    local f=$1
    echo "  Kind:                    $(fx_fpr "$f" KIND)"
    echo "  Made:                    $(fx_fpr "$f" MADE)"
    echo "  Secure Boot / MOK (RSA): $(fx_fpr "$f" SECUREBOOT_SHA256)"
    echo "     certificate valid to: $(fx_fpr "$f" SECUREBOOT_NOTAFTER)"
    echo "  Chip PCR key (RSA):      $(fx_fpr "$f" PCR_SHA256)"
    echo "  Update key (GnuPG):      $(fx_fpr "$f" GPG_FPR)"
    echo "  ML-DSA-65 key:           $(fx_fpr "$f" MLDSA_SHA256)"
}

# The download mirror's upload key (scripts/publish.sh mirror): an SSH key,
# ed25519, without a passphrase (the image's encryption guards it), in
# sourceforge/ beside keys/. Only its public half leaves the image: you paste
# it into your SourceForge account's SSH settings. Never exported to
# keys/release/: it signs nothing anyone checks.
make_sf_key() {   # VOLUME
    local d="$1/sourceforge" c=zirah-sourceforge-upload
    [ "$KIND" = test ] && c="$c-TEST-RELEASE"
    ( umask 077; mkdir -p "$d" )
    ssh-keygen -q -t ed25519 -N '' -C "$c" -f "$d/upload_ed25519" < /dev/null || fx_die "ssh-keygen couldn't make the SourceForge upload key"
    chmod 600 "$d/upload_ed25519"; chmod 644 "$d/upload_ed25519.pub"
}
show_sf_key() {   # VOLUME
    local k="$1/sourceforge/upload_ed25519.pub"
    if [ -f "$k" ]; then echo "  SourceForge upload key:  $(ssh-keygen -lf "$k" | awk '{print $2}') ($(awk '{print $3}' "$k"))"
    else echo "  SourceForge upload key:  none (scripts/release-keys.sh$TFLAG sourceforge-key)"; fi
}

# The public parts, into keys/release/ (committed) or keys/release-test/
export_public() {
    local k="$VOL/keys" o
    o=$(fx_openssl)
    ( umask 022; mkdir -p "$PUBDIR" ); chmod 755 "$PUBDIR"
    cp "$k/secureboot.crt" "$PUBDIR/zirah-secureboot.crt"
    "$o" x509 -in "$k/secureboot.crt" -outform DER -out "$PUBDIR/zirah-mok.der"
    cp "$k/pcr-initrd.pem" "$PUBDIR/tpm2-pcr-public-key.pem"
    cp "$k/import-pubring.gpg" "$PUBDIR/import-pubring.gpg"
    cp "$k/mldsa.pem" "$PUBDIR/zirah-mldsa.pem"
    cp "$k/FINGERPRINTS" "$PUBDIR/FINGERPRINTS"
    {
        echo "# $LABEL keys: the public parts"
        echo
        [ "$KIND" = test ] && { echo "**TEST RELEASE keys, for trying the release tools. Never commit this folder; a real release refuses these keys.**"; echo; }
        echo "Exported by \`scripts/release-keys.sh$TFLAG export\` from the key image on $(fx_fpr "$k/FINGERPRINTS" MADE)."
        echo "The private parts are only in the encrypted key image and its USB copy (keys/README.md)."
        echo "What each key signs: docs/design.md, \"Release builds, keys and publishing\"."
        echo
        echo "| File | What it is | SHA-256 fingerprint |"
        echo "|---|---|---|"
        echo "| zirah-secureboot.crt, zirah-mok.der | Secure Boot / MOK certificate (RSA 2048, SHA-256), \`$($o x509 -in "$k/secureboot.crt" -noout -subject -nameopt RFC2253 | sed 's/^subject=//')\`, valid $($o x509 -in "$k/secureboot.crt" -noout -startdate | sed 's/.*=//') to $($o x509 -in "$k/secureboot.crt" -noout -enddate | sed 's/.*=//') | \`$(fx_fpr "$k/FINGERPRINTS" SECUREBOOT_SHA256)\` |"
        echo "| tpm2-pcr-public-key.pem | the security chip's initrd PCR key (RSA 2048) | \`$(fx_fpr "$k/FINGERPRINTS" PCR_SHA256)\` |"
        echo "| import-pubring.gpg | the update key (GnuPG, ed25519, no expiry): $(fx_fpr "$k/FINGERPRINTS" GPG_UID) | \`$(fx_fpr "$k/FINGERPRINTS" GPG_FPR)\` (GnuPG fingerprint) |"
        echo "| zirah-mldsa.pem | the post-quantum signing key (ML-DSA-65) | \`$(fx_fpr "$k/FINGERPRINTS" MLDSA_SHA256)\` |"
        echo
        echo "To check a copy of the key image against these: \`scripts/release-keys.sh$TFLAG status\` with it mounted."
    } > "$PUBDIR/README.md"
    chmod 644 "$PUBDIR"/*
    echo "Public parts written to ${PUBDIR#"$FX_ROOT"/}/"
}

case "$CMD" in
create)
    [ ! -e "$IMG" ] || fx_die "$IMG already exists. (Keys are made once; delete it only if you mean to start again.)"
    [ ! -d "$VOL" ] || fx_die "Something called $VOLNAME is already mounted"
    O=$(fx_openssl)
    limactl shell "$FX_VM" -- gpg --version < /dev/null > /dev/null 2>&1 || fx_die "The build VM ($FX_VM) must be running: its GnuPG makes the update key (scripts/vm.sh start)"
    echo "Making $IMG: an encrypted disk image (AES-256) for the $LABEL keys."
    echo "Choose a passphrase you won't forget: without it the keys are gone, and a"
    echo "new key means every installed Zirah has to be told about it by hand."
    PW=$(read_pass "New passphrase" again) || exit 1
    printf '%s\0' "$PW" | hdiutil create -quiet -size 32m -fs APFS -volname "$VOLNAME" -encryption AES-256 -stdinpass "$IMG" \
        || fx_die "hdiutil couldn't make $IMG"
    printf '%s\0' "$PW" | hdiutil attach -stdinpass -nobrowse -owners on "$IMG" 2> >(grep -v -i deprecated >&2) > /dev/null || fx_die "Couldn't open the new image"
    PW=""
    trap 'cd /; hdiutil detach "$VOL" > /dev/null 2>&1 || true' EXIT
    umask 077
    T=$(mktemp -d "$VOL/.making.XXXXXX")
    cd "$T"
    if [ "$KIND" = test ]; then
        CN_SB="Zirah TEST RELEASE Secure Boot key (TEST ONLY)"
        GPG_UID="Zirah TEST RELEASE update signing key (TEST ONLY)"
    else
        CN_SB="Zirah release Secure Boot key"
        GPG_UID="Zirah release update signing key"
    fi
    # Secure Boot / MOK: RSA 2048 with SHA-256, the size Debian's shim and
    # MokManager, every UEFI firmware, the kernel's module and dm-verity
    # checks and the stages tested so far all take; a code-signing
    # certificate that isn't a CA. Valid for 30 years: shim, MokManager and
    # the kernel ignore the dates, but Zirah's own userspace checks
    # (zirah-addons-link, systemd's verity.d check) don't, and an expired
    # certificate would stop add-ons on computers that missed the key change
    # (which is planned, not forced by a date: docs/design.md).
    cat > sb.cnf <<EOF
[req]
distinguished_name = dn
prompt = no
x509_extensions = ext
[dn]
O = Zirah
CN = $CN_SB
[ext]
basicConstraints = critical,CA:FALSE
keyUsage = critical,digitalSignature
extendedKeyUsage = codeSigning
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
EOF
    "$O" req -new -x509 -config sb.cnf -newkey rsa:2048 -sha256 -nodes -days 10957 \
        -keyout secureboot.key -out secureboot.crt 2> /dev/null
    rm -f sb.cnf
    # The chip's initrd PCR key: RSA 2048, which every TPM 2.0 chip takes
    "$O" genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out pcr-initrd.key
    "$O" pkey -in pcr-initrd.key -pubout -out pcr-initrd.pem
    # The post-quantum key (ML-DSA-65, FIPS 204), beside the classical ones
    "$O" genpkey -quiet -algorithm ML-DSA-65 -out mldsa.key
    "$O" pkey -in mldsa.key -pubout -out mldsa.pem
    # The update key (GnuPG, ed25519, as systemd-sysupdate checks): made in
    # the build VM's memory, written here, deleted there
    limactl shell "$FX_VM" -- bash -euo pipefail -c "
        umask 077
        h=\$(mktemp -d -p /dev/shm fx-keys.XXXXXX)
        trap 'gpgconf --homedir \"\$h\" --kill all 2>/dev/null; rm -rf \"\$h\"' EXIT
        gpg --homedir \"\$h\" --batch --quiet --passphrase '' --quick-gen-key '$GPG_UID' ed25519 sign never 2>/dev/null
        gpg --homedir \"\$h\" --batch --armor --export-secret-keys
        echo '-----ZIRAH PUBRING-----'
        gpg --homedir \"\$h\" --batch --export | base64 -w 76
        echo '-----ZIRAH FPR-----'
        gpg --homedir \"\$h\" --batch --with-colons --list-keys 2>/dev/null | awk -F: '\$1==\"fpr\"{print \$10; exit}'
    " < /dev/null > gpg.out
    sed -n '1,/^-----ZIRAH PUBRING-----$/p' gpg.out | sed '$d' > updates-signing.asc
    sed -n '/^-----ZIRAH PUBRING-----$/,/^-----ZIRAH FPR-----$/p' gpg.out | sed '1d;$d' | base64 -D > import-pubring.gpg
    GPGFPR=$(sed -n '/^-----ZIRAH FPR-----$/,$p' gpg.out | sed -n 2p)
    rm -f gpg.out
    grep -q 'BEGIN PGP PRIVATE KEY BLOCK' updates-signing.asc && [ -s import-pubring.gpg ] && [[ "$GPGFPR" =~ ^[0-9A-F]{40,64}$ ]] \
        || fx_die "Making the update key didn't work"
    echo "$KIND" > KIND
    {
        echo "KIND=$KIND"
        echo "MADE=$(date -u +%Y-%m-%dT%H:%MZ)"
        echo "SECUREBOOT_SUBJECT=$CN_SB"
        echo "SECUREBOOT_SHA256=$(fx_cert_fpr secureboot.crt)"
        echo "SECUREBOOT_NOTAFTER=$("$O" x509 -in secureboot.crt -noout -enddate | sed 's/.*=//')"
        echo "PCR_SHA256=$(fx_pub_fpr pcr-initrd.pem)"
        echo "GPG_UID=$GPG_UID"
        echo "GPG_FPR=$GPGFPR"
        echo "MLDSA_SHA256=$(fx_pub_fpr mldsa.pem)"
    } > FINGERPRINTS
    cd "$VOL"
    mv "$T" "$VOL/keys"
    make_sf_key "$VOL"
    cat > "$VOL/README.txt" <<EOF
$LABEL signing keys (scripts/release-keys.sh in the Zirah repository).
keys/ holds the private keys: never copy them anywhere but a second copy of
this whole encrypted image (scripts/release-keys.sh backup). What each one
signs: docs/design.md, "Release builds, keys and publishing".
sourceforge/ holds the key that uploads to the download mirror; only its
.pub goes anywhere (your SourceForge account's SSH settings).
EOF
    export_public
    fx_check_keys "$VOL/keys" "$PUBDIR"
    echo
    echo "Made the $LABEL keys in $IMG:"
    show_fprs "$VOL/keys/FINGERPRINTS"
    show_sf_key "$VOL"
    echo
    echo "The SourceForge upload key's public half, for your SourceForge account's SSH settings:"
    cat "$VOL/sourceforge/upload_ed25519.pub"
    cd /
    hdiutil detach "$VOL" 2>&1 | grep -v -i deprecated || true
    [ ! -d "$VOL" ] || fx_die "Couldn't close $VOL; close it with: scripts/release-keys.sh$TFLAG unmount"
    trap - EXIT
    echo
    echo "The image is closed again. Next: a copy on a USB stick (scripts/release-keys.sh$TFLAG backup),"
    [ "$KIND" = test ] || echo "and commit keys/release/ (public parts only)."
    ;;
mount)
    [ -f "$IMG" ] || fx_die "No $IMG (scripts/release-keys.sh$TFLAG create)"
    if [ -d "$VOL" ]; then echo "$VOLNAME is already open at $VOL"; exit 0; fi
    attach -readonly
    echo "Opened read-only at $VOL"
    show_fprs "$VOL/keys/FINGERPRINTS"
    show_sf_key "$VOL"
    if [ -d "$PUBDIR" ]; then
        fx_check_keys "$VOL/keys" "$PUBDIR" && echo "  The public parts in ${PUBDIR#"$FX_ROOT"/}/ match."
    fi
    ;;
unmount|umount)
    left=$(fx_vm_leftovers || true)
    if [ -n "$left" ]; then
        echo "Clearing keys a build left in the build VM's memory: $left"
        fx_vm_unload all
    fi
    if [ -d "$VOL" ]; then cd /; hdiutil detach "$VOL" > /dev/null 2>&1 && echo "Closed $VOLNAME" || fx_die "Couldn't close $VOLNAME (something still uses it; close it in Finder or try again)"; else echo "$VOLNAME isn't open"; fi
    ;;
status)
    for k in release test; do
        i=$(fx_image "$k"); v="/Volumes/$(fx_volname "$k")"
        [ -f "$i" ] || [ -d "$v" ] || continue
        echo "$(fx_volname "$k"): $i ($([ -f "$i" ] && du -h "$i" | cut -f1 || echo missing)), $([ -d "$v" ] && echo "open at $v" || echo closed)"
        if [ -f "$v/keys/FINGERPRINTS" ]; then show_fprs "$v/keys/FINGERPRINTS"; TFLAG=$([ "$k" = test ] && echo " --test"); show_sf_key "$v"
        elif [ -f "$(fx_pubdir "$k")/FINGERPRINTS" ]; then echo "  (closed; the exported public parts say:)"; show_fprs "$(fx_pubdir "$k")/FINGERPRINTS"; fi
    done
    left=$(fx_vm_leftovers || true)
    if [ -n "$left" ]; then echo "Keys still in the build VM's memory (a build was stopped hard): $left  -> scripts/release-keys.sh unmount clears them"
    else echo "No keys in the build VM."; fi
    ;;
export)
    [ -d "$VOL/keys" ] || fx_die "Open the image first: scripts/release-keys.sh$TFLAG mount"
    export_public
    fx_check_keys "$VOL/keys" "$PUBDIR"
    ;;
backup)
    COPY="${2:-}"
    if [ -n "$COPY" ]; then
        [ -f "$COPY" ] || fx_die "No file $COPY"
        [ -f "$IMG" ] || fx_die "No $IMG to compare with"
        echo "Comparing (a minute at most)…"
        a=$(shasum -a 256 "$IMG" | cut -d' ' -f1); b=$(shasum -a 256 "$COPY" | cut -d' ' -f1)
        if [ "$a" = "$b" ]; then echo "The copy is identical: $a"; else fx_die "The copy differs from $IMG. Copy it again."; fi
        exit 0
    fi
    cat <<EOF
Keep a second copy of the key image on a USB stick, kept away from this Mac
(a drawer, a safe). The image is encrypted, so the stick holds nothing
readable without your passphrase. You do the copying; this only checks it.

 1. Close the image if it's open:      scripts/release-keys.sh$TFLAG unmount
 2. Plug in a USB stick you use only for this. If it's new, format it in
    Disk Utility (Erase, "APFS" or "ExFAT"); note its name, e.g. ZIRAHKEYS.
 3. Copy the image onto it:
       cp "$IMG" /Volumes/ZIRAHKEYS/
 4. Check the copy is identical:
       scripts/release-keys.sh$TFLAG backup "/Volumes/ZIRAHKEYS/$(basename "$IMG")"
 5. Check the copy opens with your passphrase (read-only, then close it):
       hdiutil attach -readonly "/Volumes/ZIRAHKEYS/$(basename "$IMG")"
       scripts/release-keys.sh$TFLAG status      (the same fingerprints as keys/release/README.md)
       hdiutil detach "/Volumes/$VOLNAME"
 6. Eject the stick (diskutil eject /Volumes/ZIRAHKEYS) and put it away.
    Write the passphrase down only if you keep that paper somewhere else
    than the stick.
Do this again only if you ever make new keys: the keys never change on their own.
EOF
    ;;
sourceforge-key)
    [ -f "$IMG" ] || fx_die "No $IMG (scripts/release-keys.sh$TFLAG create)"
    [ ! -d "$VOL" ] || fx_die "Close $VOLNAME first (scripts/release-keys.sh$TFLAG unmount): this opens it writable, for a moment"
    command -v ssh-keygen > /dev/null || fx_die "missing: ssh-keygen"
    attach
    trap 'cd /; hdiutil detach "$VOL" > /dev/null 2>&1 || true' EXIT
    if [ -f "$VOL/sourceforge/upload_ed25519" ]; then
        echo "$VOLNAME already has a SourceForge upload key (sourceforge/upload_ed25519): nothing made."
    else
        make_sf_key "$VOL"
        echo "Made the SourceForge upload key in $VOLNAME (sourceforge/upload_ed25519)."
    fi
    show_sf_key "$VOL"
    echo
    echo "Its public half, for your SourceForge account's SSH settings:"
    cat "$VOL/sourceforge/upload_ed25519.pub"
    cd /
    hdiutil detach "$VOL" 2>&1 | grep -v -i deprecated || true
    [ ! -d "$VOL" ] || fx_die "Couldn't close $VOL; close it with: scripts/release-keys.sh$TFLAG unmount"
    trap - EXIT
    echo
    echo "The image is closed again. Once the public half is in the account, with the"
    echo "image open: scripts/publish.sh mirror-login says whether SourceForge takes it."
    ;;
*) sed -n '2,/^set -euo pipefail$/p' "$0" | sed '$d' >&2; exit 1 ;;
esac
