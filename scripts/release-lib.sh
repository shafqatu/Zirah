# Shared by scripts/release-keys.sh, scripts/build.sh, scripts/build-addon.sh
# and scripts/publish.sh (sourced, never run): Zirah's release keys
# (docs/design.md, "Release builds, keys and publishing").
#
# The private keys live only in an encrypted disk image on the Mac
# (scripts/release-keys.sh create), mounted read-only while a release is
# built or published. A build copies them into the build VM onto a tmpfs of
# its own (/run/zirah-release-XXXXXX: RAM, never swapped, the VM has no swap
# anyway), uses them there and unmounts that tmpfs when it ends, failed or
# not. They never go to the repository, out/, the VM's disk or a commit.
#
# The key image holds, in its keys/ folder:
#   secureboot.key  secureboot.crt   Secure Boot / MOK key (RSA 2048): UKIs,
#                                    /usr's verity signature, add-ons, modules
#   pcr-initrd.key  pcr-initrd.pem   the security chip's initrd PCR key (RSA 2048)
#   updates-signing.asc import-pubring.gpg   the update GPG key (ed25519)
#   mldsa.key       mldsa.pem        the post-quantum key (ML-DSA-65): updates'
#                                    SHA256SUMS and add-ons, beside the above
#   KIND (release or test) and FINGERPRINTS
# and the public parts are exported to keys/release/ (committed) or, for a
# TEST RELEASE image, keys/release-test/ (never committed).

FX_VM=ferrix-build
FX_ROOT="${FX_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
FX_DEVDIR="$FX_ROOT/mkosi/mkosi.profiles/sealed"
FX_DEVEXTRA="$FX_DEVDIR/mkosi.extra"
# Private key files a key image has (copied into the VM for a build)
FX_PRIVATE_FILES="secureboot.key pcr-initrd.key updates-signing.asc mldsa.key"
FX_PUBLIC_FILES="secureboot.crt pcr-initrd.pem import-pubring.gpg mldsa.pem KIND FINGERPRINTS"

fx_die() { echo "$*" >&2; exit 1; }

# An OpenSSL that knows ML-DSA (3.5 or newer): Homebrew's, not macOS' LibreSSL
fx_openssl() {
    local o
    for o in "${ZIRAH_OPENSSL:-}" /opt/homebrew/bin/openssl /usr/local/opt/openssl@3/bin/openssl /opt/homebrew/opt/openssl@3/bin/openssl openssl; do
        [ -n "$o" ] || continue
        command -v "$o" > /dev/null 2>&1 || continue
        if "$o" list -signature-algorithms 2> /dev/null | grep -q 'ML-DSA-65'; then
            echo "$o"; return 0
        fi
    done
    fx_die "No OpenSSL with ML-DSA here (3.5 or newer; Homebrew's openssl is one)"
}

# The volume name, image file and public-parts folder of a kind of key image
fx_volname() { [ "$1" = test ] && echo "Zirah TEST RELEASE keys" || echo "Zirah release keys"; }
fx_image()   { [ "$1" = test ] && echo "${ZIRAH_TEST_KEYS_IMAGE:-$HOME/Zirah TEST RELEASE keys.dmg}" || echo "${ZIRAH_KEYS_IMAGE:-$HOME/Zirah release keys.dmg}"; }
fx_pubdir()  { [ "$1" = test ] && echo "$FX_ROOT/keys/release-test" || echo "$FX_ROOT/keys/release"; }

# The keys/ folder of a mounted key image of that kind, checked; or nothing
fx_keydir() {
    local kind=$1 d
    d="/Volumes/$(fx_volname "$kind")/keys"
    [ -f "$d/KIND" ] || return 1
    [ "$(cat "$d/KIND")" = "$kind" ] || fx_die "$d says it holds $(cat "$d/KIND") keys, not $kind keys"
    echo "$d"
}

# Read one value from a FINGERPRINTS file
fx_fpr() { sed -n "s/^$2=//p" "$1" | head -n 1; }

# SHA-256 fingerprints, lower-case hex without colons
fx_cert_fpr() { "$(fx_openssl)" x509 -in "$1" -noout -fingerprint -sha256 | sed 's/.*=//; s/://g' | tr 'A-F' 'a-f'; }
fx_pub_fpr()  { "$(fx_openssl)" pkey -pubin -in "$1" -outform DER | shasum -a 256 | cut -d' ' -f1; }
fx_key_pub_fpr() { "$(fx_openssl)" pkey -in "$1" -passin pass: -pubout -outform DER | shasum -a 256 | cut -d' ' -f1; }

# Development keys' fingerprints (those a release must never be signed with)
fx_dev_fprs() {
    local o; o=$(fx_openssl)
    [ -f "$FX_DEVDIR/mkosi.crt" ] && fx_cert_fpr "$FX_DEVDIR/mkosi.crt"
    [ -f "$FX_DEVEXTRA/usr/lib/systemd/tpm2-pcr-public-key.pem" ] && fx_pub_fpr "$FX_DEVEXTRA/usr/lib/systemd/tpm2-pcr-public-key.pem"
    [ -f "$FX_DEVEXTRA/usr/lib/zirah/mldsa.d/zirah.pem" ] && fx_pub_fpr "$FX_DEVEXTRA/usr/lib/zirah/mldsa.d/zirah.pem"
    true
}

# Check a mounted key image against its exported public parts, and against
# the development keys. MODE: release (real keys only) or test (either kind).
fx_check_keys() {
    local keydir=$1 pubdir=$2 o kind f dev a b
    o=$(fx_openssl)
    kind=$(cat "$keydir/KIND")
    for f in $FX_PRIVATE_FILES $FX_PUBLIC_FILES; do
        [ -s "$keydir/$f" ] || fx_die "The key image lacks $f ($keydir)"
    done
    for f in secureboot.key pcr-initrd.key mldsa.key; do
        "$o" pkey -in "$keydir/$f" -passin pass: -noout 2> /dev/null || fx_die "$keydir/$f can't be read (or needs a password)"
    done
    # Each private key belongs to its public part
    a=$(fx_key_pub_fpr "$keydir/secureboot.key")
    b=$("$o" x509 -in "$keydir/secureboot.crt" -noout -pubkey | "$o" pkey -pubin -outform DER | shasum -a 256 | cut -d' ' -f1)
    [ "$a" = "$b" ] || fx_die "secureboot.key doesn't belong to secureboot.crt"
    [ "$(fx_key_pub_fpr "$keydir/pcr-initrd.key")" = "$(fx_pub_fpr "$keydir/pcr-initrd.pem")" ] || fx_die "pcr-initrd.key doesn't belong to pcr-initrd.pem"
    [ "$(fx_key_pub_fpr "$keydir/mldsa.key")" = "$(fx_pub_fpr "$keydir/mldsa.pem")" ] || fx_die "mldsa.key doesn't belong to mldsa.pem"
    # ... and the exported public parts are these
    [ -d "$pubdir" ] || fx_die "No $pubdir (scripts/release-keys.sh export makes it)"
    cmp -s "$keydir/secureboot.crt" "$pubdir/zirah-secureboot.crt" || fx_die "$pubdir/zirah-secureboot.crt isn't the key image's certificate (scripts/release-keys.sh export)"
    cmp -s "$keydir/pcr-initrd.pem" "$pubdir/tpm2-pcr-public-key.pem" || fx_die "$pubdir/tpm2-pcr-public-key.pem isn't the key image's (export again)"
    cmp -s "$keydir/import-pubring.gpg" "$pubdir/import-pubring.gpg" || fx_die "$pubdir/import-pubring.gpg isn't the key image's (export again)"
    cmp -s "$keydir/mldsa.pem" "$pubdir/zirah-mldsa.pem" || fx_die "$pubdir/zirah-mldsa.pem isn't the key image's (export again)"
    "$o" x509 -in "$pubdir/zirah-secureboot.crt" -outform DER | cmp -s - "$pubdir/zirah-mok.der" || fx_die "$pubdir/zirah-mok.der doesn't match zirah-secureboot.crt"
    # Never the development keys
    dev=$(fx_dev_fprs)
    for a in "$(fx_cert_fpr "$keydir/secureboot.crt")" "$(fx_pub_fpr "$keydir/pcr-initrd.pem")" "$(fx_pub_fpr "$keydir/mldsa.pem")"; do
        if printf '%s\n' "$dev" | grep -qx "$a"; then fx_die "The key image holds a DEVELOPMENT key ($a); refusing"; fi
    done
    cmp -s "$keydir/import-pubring.gpg" "$FX_DEVEXTRA/usr/lib/systemd/import-pubring.gpg" && fx_die "The key image's update key is the DEVELOPMENT one; refusing"
    if "$o" x509 -in "$keydir/secureboot.crt" -noout -subject | grep -qi 'DEV ONLY\|development'; then
        fx_die "The Secure Boot certificate is a development one; refusing"
    fi
    if [ "$kind" = test ]; then
        "$o" x509 -in "$keydir/secureboot.crt" -noout -subject | grep -q 'TEST RELEASE' || fx_die "A test key image whose certificate doesn't say TEST RELEASE"
    else
        "$o" x509 -in "$keydir/secureboot.crt" -noout -subject | grep -q 'TEST' && fx_die "A release key image with a TEST certificate"
    fi
    return 0
}

# Copy the key image's keys into the build VM, onto a tmpfs of their own.
# Prints the folder (in the VM). Only the files given (default: all).
fx_vm_load() {
    local keydir=$1 d f
    d=$(limactl shell "$FX_VM" -- sudo sh -c '
        set -e
        d=$(mktemp -d /run/zirah-release-XXXXXX)
        mount -t tmpfs -o size=8m,mode=0700,noswap,nodev,nosuid,noexec zirah-release "$d"
        echo "$d"' < /dev/null) || fx_die "Couldn't make a tmpfs for the keys in $FX_VM"
    case "$d" in /run/zirah-release-??????) ;; *) fx_die "Unexpected key folder in the VM: $d" ;; esac
    for f in $FX_PRIVATE_FILES $FX_PUBLIC_FILES; do
        limactl shell "$FX_VM" -- sudo sh -c "umask 077; cat > '$d/$f'" < "$keydir/$f" \
            || { fx_vm_unload "$d"; fx_die "Couldn't copy $f into the VM"; }
    done
    # The update key's public keyring as GnuPG reads it, and a check that the
    # secret key is the one whose public part the image will trust
    limactl shell "$FX_VM" -- sudo bash -c "
        set -e; umask 077
        h=\$(mktemp -d '$d/gnupg.XXXXXX')
        a=\$(gpg --homedir \"\$h\" --batch --with-colons --show-keys '$d/updates-signing.asc' 2>/dev/null | awk -F: '\$1==\"fpr\"{print \$10; exit}')
        b=\$(gpg --homedir \"\$h\" --batch --with-colons --show-keys '$d/import-pubring.gpg' 2>/dev/null | awk -F: '\$1==\"fpr\"{print \$10; exit}')
        gpgconf --homedir \"\$h\" --kill all 2>/dev/null || true; rm -rf \"\$h\"
        [ -n \"\$a\" ] && [ \"\$a\" = \"\$b\" ] || { echo 'updates-signing.asc does not belong to import-pubring.gpg' >&2; exit 1; }
    " < /dev/null || { fx_vm_unload "$d"; fx_die "The update key in the key image doesn't match its public keyring"; }
    echo "$d"
}

# Unmount a key tmpfs in the VM (all of them with "all")
fx_vm_unload() {
    local d=$1
    if [ "$d" = all ]; then
        limactl shell "$FX_VM" -- sudo sh -c '
            for d in /run/zirah-release-*; do
                [ -d "$d" ] || continue
                for g in "$d"/gnupg.*; do [ -d "$g" ] && gpgconf --homedir "$g" --kill all 2>/dev/null; done
                umount "$d" 2>/dev/null || umount -l "$d"; rmdir "$d"
            done' < /dev/null 2> /dev/null || true
        return 0
    fi
    case "$d" in /run/zirah-release-??????) ;; *) return 0 ;; esac
    limactl shell "$FX_VM" -- sudo sh -c "
        for g in '$d'/gnupg.*; do [ -d \"\$g\" ] && gpgconf --homedir \"\$g\" --kill all 2>/dev/null; done
        umount '$d' 2>/dev/null || umount -l '$d'
        rmdir '$d' 2>/dev/null; true" < /dev/null 2> /dev/null || true
}

# Key tmpfs folders still in the VM (a build that was killed hard)
fx_vm_leftovers() { limactl shell "$FX_VM" -- sh -c 'for d in /run/zirah-release-*; do [ -d "$d" ] && echo "$d"; done; true' < /dev/null 2> /dev/null; }

# The update address of a build: ZIRAH_UPDATE_URL, checked. Two forms:
#   - a plain address, where scripts/publish.sh's folder will be: the image
#     looks in ZIRAH_UPDATE_URL/<arch>/<channel>/;
#   - an address with {arch} and {channel} in it, e.g. a GitHub release per
#     architecture and channel:
#     https://github.com/OWNER/REPO/releases/download/{arch}-{channel}
#     {arch} is filled in now, {channel} by the image (it can change channel).
#     {arch} without {channel} means <channel>/ after it; {channel} without
#     {arch} is refused (both architectures would share one place).
# MODE release: a real https address; test: any http(s) address, a local
# one included. Prints the image's BaseURL.
fx_update_base() {
    local mode=$1 arch=$2 url="${ZIRAH_UPDATE_URL:-}" plain host
    [ -n "$url" ] || fx_die "Set ZIRAH_UPDATE_URL to where the updates will be (https://…/, or with {arch} and {channel}), see docs/design.md"
    plain=${url//\{arch\}/x}; plain=${plain//\{channel\}/x}
    [[ "$plain" =~ ^https?://[A-Za-z0-9.-]+(:[0-9]+)?(/[A-Za-z0-9._~%/-]*)?$ ]] \
        || fx_die "ZIRAH_UPDATE_URL: an http(s) address of letters, digits and . _ ~ % / - only, and the placeholders {arch} and {channel} ($url)"
    if [[ "$url" == *"{channel}"* && "$url" != *"{arch}"* ]]; then
        fx_die "ZIRAH_UPDATE_URL has {channel} but no {arch}: both architectures would share one place"
    fi
    host=$(printf '%s' "$plain" | sed -E 's|^https?://([^/:]+).*|\1|' | tr 'A-Z' 'a-z')
    if [ "$mode" = release ]; then
        [[ "$url" == https://* ]] || fx_die "A release needs an https update address, not $url (--release-test allows a local one)"
        case "$host" in
            localhost|*.localhost|*.local|*.invalid|*.test|*.example|example.com|example.org|example.net|*.example.com|*.example.org|*.example.net|*.internal|*.lan|*.home.arpa) fx_die "$host isn't a real address for a release (--release-test for testing)" ;;
        esac
        [[ "$host" =~ ^[0-9.]+$ ]] && fx_die "A release's update address must be a name, not an IP address ($host)"
        [[ "$host" == *.* ]] || fx_die "$host isn't a real address for a release"
    fi
    if [[ "$url" == *"{arch}"* ]]; then
        echo "${url//\{arch\}/$arch}"
    else
        echo "${url%/}/$arch/"
    fi
}

# A channel's address from a BaseURL (as the image works it out)
fx_channel_url() {   # BASEURL CHANNEL
    local u
    if [[ "$1" == *"{channel}"* ]]; then u=${1//\{channel\}/$2}; echo "${u%/}/"; else echo "${1%/}/$2/"; fi
}

# The project address in the SBAT line. Release: a real https address;
# test: the development placeholder unless set.
fx_project_url() {
    local mode=$1 url="${ZIRAH_PROJECT_URL:-}"
    if [ -z "$url" ]; then
        [ "$mode" = release ] && fx_die "Set ZIRAH_PROJECT_URL (the project's https address, for the SBAT line in every start file)"
        echo "https://zirah.invalid/"; return 0
    fi
    [[ "$url" =~ ^https://[A-Za-z0-9.-]+(:[0-9]+)?(/[A-Za-z0-9._~%/-]*)?$ ]] || fx_die "ZIRAH_PROJECT_URL: an https address of letters, digits and . _ ~ % / - only"
    if [ "$mode" = release ] && [[ "$url" == *zirah.invalid* ]]; then fx_die "ZIRAH_PROJECT_URL is the placeholder"; fi
    echo "$url"
}

# The git commit and whether the tree had uncommitted changes
fx_git_state() {
    local c d
    c=$(git -C "$FX_ROOT" rev-parse --short=12 HEAD 2> /dev/null || echo unknown)
    if [ -n "$(git -C "$FX_ROOT" status --porcelain 2> /dev/null | head -n 1)" ]; then d=yes; else d=no; fi
    echo "commit $c, uncommitted changes: $d"
}
