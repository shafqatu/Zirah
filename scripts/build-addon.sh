#!/usr/bin/env bash
# Build a Zirah system add-on for one sealed version (docs/design.md,
# "System add-ons"): a systemd-sysext image (DDI: a root partition with usr/,
# its dm-verity hashes and their signature) made for exactly that version of
# Zirah and signed with Zirah's Secure Boot key.
#
# Usage: scripts/build-addon.sh TARGET NAME VERSION
#   TARGET   x86-64 or arm64 (meaning x86-64-sealed, arm64-sealed) or a whole
#            sealed target such as x86-64-sealed-hardware; or arm64-dev,
#            x86-64-dev: for the development image out/<arch>/zirah_VERSION.raw
#            (its VERSION is mkosi.conf's ImageVersion, 0.0.1), written to
#            out/<arch>/addons/ (no update set: the development image has no
#            updates; such an add-on is merged by hand, docs/design.md,
#            "Virtual machines")
#   NAME     a folder in mkosi/addons/ (nvidia, vm, tailscale, test)
#   VERSION  a sealed version already built: out/TARGET/zirah_VERSION.raw
# Writes out/TARGET/updates/VERSION/addon-NAME_VERSION.raw.xz and .json (and
# the plain .raw with its piece list, .raw.pieces: smaller updates) and
# signs that folder's SHA256SUMS again (scripts/update-set.sh sign); publish
# with "scripts/update-set.sh publish TARGET VERSION CHANNEL" as for updates.
#
# How: the version's /usr (erofs, from its image) is the base; /etc and the
# package database come from /usr/share/factory, as on a running sealed
# Zirah. The build VM's own apt resolves and downloads the add-on's Debian
# packages for the image's architecture against that database, and dpkg
# unpacks them in a throwaway root (overlays over the base, an emulated chroot
# for x86-64). What changed under /usr is the add-on. Kernel modules (DKMS
# packages) are built in a second throwaway root that also gets the image's
# kernel headers and a compiler, signed with Zirah's Secure Boot key, and
# only the .ko files are taken. Settings packages put in /etc (modprobe.d,
# udev rules, enabled units, alternatives) are moved to their /usr places,
# because an extension can only add to /usr.
#
# Each add-on carries two signatures (docs/design.md, "Release builds, keys
# and publishing"): the dm-verity root hash signed with the Secure Boot key
# (PKCS#7, systemd's own format) and, beside it in the same signature
# partition's JSON ("zirahMlDsa65"), an ML-DSA-65 signature of the same root
# hash (context "zirah-addon"); zirah-addons-link loads an add-on only when
# both check out.
#
# Release targets (<target>-release, <target>-release-test, or --release /
# --release-test before TARGET): signed with the release keys from the
# mounted key image (scripts/release-keys.sh mount), which go into the build
# VM only on a tmpfs for this run; never with the development keys.
#
# Environment:
#   ZIRAH_BUILD_BY=<name>       who builds (shown to whoever waits)
#   ZIRAH_ADDON_KEY / _CERT     sign with another key (tests: a wrongly
#                                signed add-on); default: Zirah's Secure Boot
#                                key, mkosi/mkosi.profiles/sealed/mkosi.key/.crt
#                                (a release target takes it only with
#                                ZIRAH_ADDON_OUT, never into its update set)
#   ZIRAH_ADDON_MLDSA_KEY       the same for the ML-DSA key (default
#                                mkosi/mkosi.profiles/sealed/mldsa-signing.key);
#                                ZIRAH_ADDON_MLDSA_KEY=none leaves it out (tests)
#   ZIRAH_ADDON_OUT=<dir>       write there instead of out/TARGET/updates/VERSION
#                                (and don't sign a folder)
#   ZIRAH_ADDON_KEEP=1          keep the build folder in the VM (debugging)
#   ZIRAH_ADDON_SIMULATE=1      only show what apt would install (no lock taken)
#   ZIRAH_ADDON_LEVEL=<level>   make it with this compatibility level (tests
#                                with an image from before os-release had one)
#   ZIRAH_ADDON_TEST_MARK=<a-z0-9>  the test add-on only: a line that makes it
#                                differ from the last one built (update tests)
#   ZIRAH_ADDON_REUSE=<folder>|0  where the last release's add-ons are (default:
#                                the target's channel folder); an add-on whose
#                                inputs list is the same as the last release's
#                                is carried over instead of built (0: built
#                                anyway). Every build writes the list beside the
#                                add-on, addon-NAME_VERSION.inputs (docs/design.md,
#                                "Add-ons built only when their inputs change";
#                                scripts/addon-inputs.sh has the rest)
# Like scripts/build.sh it takes the build lock (one build at a time in the
# VM); scripts/build.sh calls it with the lock held (ZIRAH_BUILD_LOCK_HELD=1).
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

if [ "${1:-}" = --in-vm ]; then
    shift
    IN_VM=yes
else
    IN_VM=no
fi
# --- release ---
RELFLAG=""
case "${1:-}" in --release) RELFLAG=-release; shift ;; --release-test) RELFLAG=-release-test; shift ;; esac
# --- end release ---
TARGET="${1:-}"; NAME="${2:-}"; VERSION="${3:-}"
[ -n "$TARGET" ] && [ -n "$NAME" ] && [ -n "$VERSION" ] || { sed -n '2,20p' "$0" >&2; exit 1; }
case "$TARGET" in arm64|x86-64) TARGET="$TARGET-sealed" ;; esac
# --- release ---
case "$TARGET" in *-release|*-release-test) ;; *) TARGET="$TARGET$RELFLAG" ;; esac
REL=no
case "$TARGET" in *-release) REL=release ;; *-release-test) REL=test ;; esac
# --- end release ---
DEV=no
case "$TARGET" in
    arm64-sealed*|x86-64-sealed*) ;;
    arm64-dev|x86-64-dev) DEV=yes ;;
    *) echo "TARGET: x86-64, arm64, a sealed target, or arm64-dev / x86-64-dev" >&2; exit 1 ;;
esac
[[ "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]] || { echo "Version: digits and dots, like 0.6.1" >&2; exit 1; }
[[ "$NAME" =~ ^[a-z0-9-]+$ ]] && [ -f "$ROOT/mkosi/addons/$NAME/addon.conf" ] || { echo "No add-on '$NAME' in mkosi/addons/" >&2; exit 1; }
ARCH=${TARGET%%-sealed*}
ARCH=${ARCH%-dev}
# Where the image is: out/<target>/ for sealed ones, out/<arch>/ for the development image
IMGDIR=$TARGET
[ "$DEV" = yes ] && IMGDIR=$ARCH
# --- kernel test ---
# ZIRAH_KERNEL (TEST): add-ons for an image built with Debian 13's backports
# kernel (scripts/build.sh with ZIRAH_KERNEL=backports; its development image
# is out/<arch>-kernel-backports/). apt then also sees trixie-backports, for
# that kernel's headers. "backports" takes the add-on's packages from there
# too where it has newer ones (apt -t trixie-backports, as a switch would);
# "backports-headers" keeps Debian 13's (do they build for the newer kernel?).
case "${ZIRAH_KERNEL:-}" in
    "") ;;
    backports|backports-headers) if [ "$DEV" = yes ]; then IMGDIR=$ARCH-kernel-backports; fi ;;
    *) echo "ZIRAH_KERNEL: backports or backports-headers, or unset" >&2; exit 1 ;;
esac
# --- end kernel test ---

# ---------------------------------------------------------------------------
# On the Mac: wait for the build lock, then do the work in the VM
if [ "$IN_VM" = no ]; then
    # --- release ---
    # (before waiting for the lock: a refusal never touches it)
    if [ "$REL" != no ] && [ -n "${ZIRAH_ADDON_KEY:-}${ZIRAH_ADDON_CERT:-}${ZIRAH_ADDON_MLDSA_KEY:-}" ] && [ -z "${ZIRAH_ADDON_OUT:-}" ]; then
        echo "$TARGET is a release target: another key (ZIRAH_ADDON_KEY, _CERT, _MLDSA_KEY) only with ZIRAH_ADDON_OUT, never into its update set" >&2; exit 1
    fi
    # --- end release ---
    [ -f "$ROOT/out/$IMGDIR/zirah_$VERSION.raw" ] || { echo "No out/$IMGDIR/zirah_$VERSION.raw (scripts/build.sh $ARCH$([ "$DEV" = yes ] || echo " sealed $VERSION") first)" >&2; exit 1; }
    if [ "${ZIRAH_BUILD_LOCK_HELD:-0}" != 1 ] && [ "${ZIRAH_ADDON_SIMULATE:-0}" != 1 ]; then
        LOCK="$ROOT/out/.build.lock"
        waited=no
        while ! mkdir "$LOCK" 2>/dev/null; do
            holder=$(cat "$LOCK/owner" 2>/dev/null || true)
            pid=${holder%% *}
            if [ -n "$pid" ] && ! kill -0 "$pid" 2>/dev/null; then rm -rf "$LOCK"; continue; fi
            [ "$waited" = yes ] || echo "Waiting for the build that is running (${holder#* })" >&2
            waited=yes
            sleep 30
        done
        trap 'rm -rf "$LOCK"' EXIT
        echo "$$ add-on $NAME for $TARGET $VERSION, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
        while limactl shell "$VM" -- pgrep -x mkosi > /dev/null 2>&1; do
            [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
            waited=yes
            sleep 30
        done
    fi
    # --- release ---
    # A release target: its keys (from the key image, into the VM's memory
    # for this run) unless scripts/build.sh already loaded them; another key
    # only for a test add-on written elsewhere (ZIRAH_ADDON_OUT)
    if [ "$REL" != no ]; then
        if [ -z "${ZIRAH_RELEASE_VMDIR:-}" ]; then
            FX_ROOT="$ROOT"
            # shellcheck source=release-lib.sh
            . "$ROOT/scripts/release-lib.sh"
            if [ "$REL" = release ]; then
                relkeys=$(fx_keydir release) || fx_die "Open the release key image first: scripts/release-keys.sh mount"
            else
                relkeys=$(fx_keydir test 2>/dev/null || fx_keydir release 2>/dev/null) || fx_die "Open a key image first: scripts/release-keys.sh --test mount"
            fi
            fx_check_keys "$relkeys" "$(fx_pubdir "$(cat "$relkeys/KIND")")"
            ZIRAH_RELEASE_VMDIR=$(fx_vm_load "$relkeys")
            if [ "${ZIRAH_BUILD_LOCK_HELD:-0}" != 1 ] && [ "${ZIRAH_ADDON_SIMULATE:-0}" != 1 ]; then
                trap 'fx_vm_unload "$ZIRAH_RELEASE_VMDIR"; rm -rf "$LOCK"' EXIT
            else
                trap 'fx_vm_unload "$ZIRAH_RELEASE_VMDIR"' EXIT
            fi
            trap 'exit 130' INT
            trap 'exit 143' TERM
        fi
    fi
    # --- end release ---
    # --- inputs ---
    # Inputs the same as the last release's add-on in the channel: carried
    # over, not built (scripts/addon-inputs.sh)
    . "$ROOT/scripts/addon-inputs.sh"
    inputs_mac
    # --- end inputs ---
    rc=0
    limactl shell "$VM" -- sudo env ZIRAH_ADDON_KEY="${ZIRAH_ADDON_KEY:-}" ZIRAH_ADDON_CERT="${ZIRAH_ADDON_CERT:-}" \
        ZIRAH_ADDON_OUT="${ZIRAH_ADDON_OUT:-}" ZIRAH_ADDON_KEEP="${ZIRAH_ADDON_KEEP:-0}" ZIRAH_ADDON_SIMULATE="${ZIRAH_ADDON_SIMULATE:-0}" \
        ZIRAH_ADDON_MLDSA_KEY="${ZIRAH_ADDON_MLDSA_KEY:-}" ZIRAH_RELEASE_VMDIR="${ZIRAH_RELEASE_VMDIR:-}" ZIRAH_KERNEL="${ZIRAH_KERNEL:-}" \
        ZIRAH_ADDON_LEVEL="${ZIRAH_ADDON_LEVEL:-}" ZIRAH_ADDON_TEST_MARK="${ZIRAH_ADDON_TEST_MARK:-}" \
        bash "$ROOT/scripts/build-addon.sh" --in-vm "$TARGET" "$NAME" "$VERSION" || rc=$?
    exit $rc
fi

# ---------------------------------------------------------------------------
# In the VM, as root
[ "$(id -u)" = 0 ] || { echo "--in-vm runs as root" >&2; exit 1; }
export LC_ALL=C
ADD="$ROOT/mkosi/addons/$NAME"
TITLE="" ARCHES="" PACKAGES="" DKMS_PACKAGES="" DRIVER_VERSION="" RELOAD_MANAGER=0 MODULE="" GPU_LIST="" BUILD_PACKAGES=""
# shellcheck source=/dev/null
. "$ADD/addon.conf"
case " $ARCHES " in *" $ARCH "*) ;; *) echo "The add-on $NAME isn't made for $ARCH (ARCHES=\"$ARCHES\")" >&2; exit 1 ;; esac
case "$ARCH" in x86-64) DEBARCH=amd64 ;; arm64) DEBARCH=arm64 ;; esac
KEY="${ZIRAH_ADDON_KEY:-$ROOT/mkosi/mkosi.profiles/sealed/mkosi.key}"
CRT="${ZIRAH_ADDON_CERT:-$ROOT/mkosi/mkosi.profiles/sealed/mkosi.crt}"
MLKEY="${ZIRAH_ADDON_MLDSA_KEY:-$ROOT/mkosi/mkosi.profiles/sealed/mldsa-signing.key}"
# --- release ---
# A release target signs with the release keys on the VM's tmpfs
# (ZIRAH_RELEASE_VMDIR), never with the development ones
UPD_ENV=()
if [ "$REL" != no ]; then
    RD="${ZIRAH_RELEASE_VMDIR:-}"
    case "$RD" in /run/zirah-release-??????) ;; *) echo "A release target needs the release keys loaded (ZIRAH_RELEASE_VMDIR)" >&2; exit 1 ;; esac
    [ -n "${ZIRAH_ADDON_KEY:-}" ] || KEY="$RD/secureboot.key"
    [ -n "${ZIRAH_ADDON_CERT:-}" ] || CRT="$RD/secureboot.crt"
    [ -n "${ZIRAH_ADDON_MLDSA_KEY:-}" ] || MLKEY="$RD/mldsa.key"
    UPD_ENV=(env ZIRAH_UPDATES_KEY="$RD/updates-signing.asc" ZIRAH_MLDSA_KEY="$RD/mldsa.key" ZIRAH_GNUPG_TMP="$RD")
    if [ -z "${ZIRAH_ADDON_OUT:-}" ] && { cmp -s "$CRT" "$ROOT/mkosi/mkosi.profiles/sealed/mkosi.crt" \
         || openssl x509 -in "$CRT" -noout -subject | grep -qi 'DEV ONLY\|development'; }; then
        echo "$TARGET is a release target: refusing to sign it with the development key" >&2; exit 1
    fi
fi
# --- end release ---
# A missing key fails here, at once, never at a password prompt
[ -s "$KEY" ] && [ -s "$CRT" ] || { echo "No signing key: $KEY and $CRT (a sealed build makes them)" >&2; exit 1; }
openssl pkey -in "$KEY" -noout -passin pass: 2>/dev/null || { echo "The signing key $KEY can't be read without a password; refusing" >&2; exit 1; }
if [ "$MLKEY" != none ]; then
    [ -s "$MLKEY" ] || { echo "No ML-DSA key: $MLKEY (a sealed build makes it)" >&2; exit 1; }
    openssl pkey -in "$MLKEY" -noout -passin pass: 2>/dev/null || { echo "The ML-DSA key $MLKEY can't be read without a password; refusing" >&2; exit 1; }
fi
IMG="$ROOT/out/$IMGDIR/zirah_$VERSION.raw"
if [ "$DEV" = yes ]; then
    DEST="${ZIRAH_ADDON_OUT:-$ROOT/out/$ARCH/addons}"
    ZIRAH_ADDON_OUT=$DEST   # no update set to sign
else
    DEST="${ZIRAH_ADDON_OUT:-$ROOT/out/$TARGET/updates/$VERSION}"
fi
[ -n "${ZIRAH_ADDON_OUT:-}" ] || [ -d "$DEST" ] || { echo "No update set out/$TARGET/updates/$VERSION" >&2; exit 1; }
mkdir -p "$DEST"

W="/var/tmp/ferrix/addons/$TARGET-$NAME-$VERSION"
CACHE="/var/tmp/ferrix/addons/cache-$DEBARCH"
mounts=()
LOOP=""
cleanup() {
    local i
    for ((i = ${#mounts[@]} - 1; i >= 0; i--)); do umount -l "${mounts[$i]}" 2>/dev/null || true; done
    [ -n "$LOOP" ] && losetup -d "$LOOP" 2>/dev/null || true
    # (never across a mount: the roots had /dev and /sys bound inside)
    [ "${ZIRAH_ADDON_KEEP:-0}" = 1 ] || rm -rf --one-file-system "$W"
}
trap cleanup EXIT
domount() { mount "$@"; mounts+=("${!#}"); }
if findmnt -rn -o TARGET | grep -q "^$W/"; then echo "Something is still mounted under $W; refusing" >&2; exit 1; fi
rm -rf --one-file-system "$W"
mkdir -p "$W/base-usr" "$W/tree/usr" "$W/log" "$CACHE/archives/partial" "$CACHE/lists/partial"

LOOP=$(losetup -r -P --show -f "$IMG")
udevadm settle 2>/dev/null || true
if [ "$DEV" = yes ]; then
    # The development image: one root file system (ext4, the last partition);
    # its /usr is the base, its own /etc and package database the skeleton's
    ROOTDEV=$(lsblk -lno PATH,FSTYPE "$LOOP" | awk '$2 == "ext4" { print $1 }' | tail -n 1)
    [ -n "$ROOTDEV" ] || { echo "No root file system (ext4) in $IMG" >&2; exit 1; }
    mkdir -p "$W/base-root"
    domount -o ro,noload -t ext4 "$ROOTDEV" "$W/base-root"
    domount --bind "$W/base-root/usr" "$W/base-usr"
    ETC_SRC="$W/base-root/etc"
    DPKG_SRC="$W/base-root/var/lib/dpkg"
else
    # The version's /usr, read-only, from its image (partition label zirah_VERSION)
    USRDEV=$(lsblk -lno PATH,PARTLABEL "$LOOP" | awk -v l="zirah_$VERSION" '$2 == l { print $1 }' | head -n 1)
    [ -n "$USRDEV" ] || { echo "No partition zirah_$VERSION in $IMG" >&2; exit 1; }
    domount -o ro -t erofs "$USRDEV" "$W/base-usr"
    ETC_SRC="$W/base-usr/share/factory/etc"
    DPKG_SRC="$W/base-usr/share/factory/var/lib/dpkg"
fi
KVER=$(ls "$W/base-usr/lib/modules" | head -n 1)
[ -n "$KVER" ] || { echo "No kernel in /usr/lib/modules of $VERSION" >&2; exit 1; }
# Its compatibility level (os-release's SYSEXT_LEVEL, Zirah from 0.9.3 on):
# an add-on made with it fits every version with the same level, so one
# whose files didn't change carries over to the next version unchanged
# (scripts/publish.sh add); without one (0.9.2 and older) only this version
# (ZIRAH_ADDON_LEVEL: another, for tests with an image made before levels)
LEVEL=${ZIRAH_ADDON_LEVEL:-$(sed -n 's/^SYSEXT_LEVEL=//p' "$W/base-usr/lib/os-release" | tr -d "\"'" | tail -n 1)}
echo "Add-on $NAME for Zirah $VERSION ($TARGET, kernel $KVER)"

# apt, the VM's own, for the image's architecture: its lists and downloads are
# kept between builds (CACHE); the package database is the root's.
write_apt_conf() {   # ROOTDIR
    local r=$1
    mkdir -p "$W/apt-etc/sources.list.d" "$W/apt-etc/preferences.d" "$W/apt-etc/apt.conf.d"
    cat > "$W/apt-etc/sources.list.d/debian.sources" <<EOF
Types: deb
URIs: http://deb.debian.org/debian
Suites: trixie trixie-updates
Components: main contrib non-free non-free-firmware
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg

Types: deb
URIs: http://deb.debian.org/debian-security
Suites: trixie-security
Components: main contrib non-free non-free-firmware
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg
EOF
    # An add-on's own package repository (Tailscale's): mkosi/addons/NAME/
    # apt.sources, deb822, with its signing key beside it (@ADD@ is that folder)
    if [ -f "$ADD/apt.sources" ]; then
        sed "s|@ADD@|$ADD|g" "$ADD/apt.sources" > "$W/apt-etc/sources.list.d/$NAME.sources"
    fi
    # Only this configuration: the VM's own /etc/apt/apt.conf.d (hooks such as
    # apt-listchanges) is read before command-line options, so apt gets a
    # config file of its own first
    : > "$W/apt-etc/apt.conf"
    printf 'Dir::Etc::Main "%s";\nDir::Etc::Parts "%s";\n' "$W/apt-etc/apt.conf" "$W/apt-etc/apt.conf.d" > "$W/apt.conf"
    APT=(env APT_CONFIG="$W/apt.conf" apt-get -q -y
         -o "APT::Architecture=$DEBARCH" -o "APT::Architectures::=$DEBARCH"
         -o "Dir::Etc=$W/apt-etc" -o "Dir::Etc::SourceParts=$W/apt-etc/sources.list.d"
         -o "Dir::Etc::Parts=$W/apt-etc/apt.conf.d" -o "Dir::Etc::PreferencesParts=$W/apt-etc/preferences.d"
         -o "Dir::State=$CACHE" -o "Dir::State::Lists=$CACHE/lists" -o "Dir::State::status=$r/var/lib/dpkg/status"
         -o "Dir::Cache=$CACHE" -o "Dir::Cache::Archives=$r/var/cache/apt/archives"
         -o "Dir::Log=$W/log" -o "Debug::NoLocking=true"
         -o "APT::Install-Recommends=false" -o "APT::Install-Suggests=false"
         -o "DPkg::Chroot-Directory=$r" -o "DPkg::Options::=--force-confold"
         -o "DPkg::Options::=--path-exclude=/usr/share/doc/*" -o "DPkg::Options::=--path-include=/usr/share/doc/*/copyright"
         -o "DPkg::Options::=--path-exclude=/usr/share/man/*"
         -o "DPkg::Options::=--path-exclude=/usr/share/info/*" -o "DPkg::Options::=--path-exclude=/usr/share/lintian/*"
         -o "DPkg::Options::=--path-exclude=/usr/share/locale/*" -o "DPkg::Options::=--path-include=/usr/share/locale/locale.alias")
    # --- kernel test ---
    # ZIRAH_KERNEL (see above): trixie-backports too. apt takes from it only
    # what Debian 13 doesn't have (the backports kernel's headers), unless
    # told to prefer it (backports: -t trixie-backports)
    if [ -n "${ZIRAH_KERNEL:-}" ]; then
        printf '\nTypes: deb\nURIs: http://deb.debian.org/debian\nSuites: trixie-backports\nComponents: main contrib non-free non-free-firmware\nSigned-By: /usr/share/keyrings/debian-archive-keyring.gpg\n' \
            >> "$W/apt-etc/sources.list.d/debian.sources"
        if [ "$ZIRAH_KERNEL" = backports ]; then APT+=(-o "APT::Default-Release=trixie-backports"); fi
    fi
    # --- end kernel test ---
    mkdir -p "$W/log"
}

# A throwaway root: the base /usr and a skeleton with /etc and the package
# database from /usr/share/factory, each under an overlay whose upper layer
# keeps what changed. make_root DIR
make_root() {
    local d=$1 l
    mkdir -p "$d/skel" "$d/up" "$d/work" "$d/uup" "$d/uwork" "$d/root"
    cp -a "$ETC_SRC" "$d/skel/etc"
    mkdir -p "$d/skel/var/lib" "$d/skel/var/cache/apt/archives" "$d/skel/var/log" "$d/skel/tmp" "$d/skel/root" \
             "$d/skel/run" "$d/skel/proc" "$d/skel/sys" "$d/skel/dev" "$d/skel/usr"
    cp -a "$DPKG_SRC" "$d/skel/var/lib/dpkg"
    chmod 1777 "$d/skel/tmp"
    for l in bin sbin lib lib64 lib32 libx32; do
        [ -e "$W/base-usr/$l" ] && ln -s "usr/$l" "$d/skel/$l"
    done
    domount -t overlay overlay -o "lowerdir=$d/skel,upperdir=$d/up,workdir=$d/work" "$d/root"
    domount -t overlay overlay -o "lowerdir=$W/base-usr,upperdir=$d/uup,workdir=$d/uwork" "$d/root/usr"
    domount -t proc proc "$d/root/proc"
    domount --rbind /sys "$d/root/sys"
    domount --bind /dev "$d/root/dev"
    domount -t tmpfs tmpfs "$d/root/run"
    # Downloads are kept between builds; apt hands dpkg (inside the root)
    # their paths, so they have to be inside it
    domount --bind "$CACHE/archives" "$d/root/var/cache/apt/archives"
    # Names for downloads inside (some package scripts look things up)
    rm -f "$d/root/etc/resolv.conf"; cat /etc/resolv.conf > "$d/root/etc/resolv.conf"
    # No services start inside
    printf '#!/bin/sh\nexit 101\n' > "$d/root/usr/sbin/policy-rc.d"; chmod 755 "$d/root/usr/sbin/policy-rc.d"
    # The base's dpkg settings keep documentation out (WithDocs=no); apt
    # talks to dpkg inside the root
    write_apt_conf "$d/root"
}

# Installed packages and their versions in a root: "name version"
pkglist() { chroot "$1" dpkg-query -W -f '${Package} ${Version}\n' 2>/dev/null | sort; }

install_pkgs() {   # ROOTDIR PACKAGES...  (ALLOW_FAIL=1: go on when a package script fails)
    local r=$1; shift
    "${APT[@]}" update > "$W/log/update.log" 2>&1 || { tail -n 20 "$W/log/update.log" >&2; exit 1; }
    pkglist "$r" > "$W/log/before.txt"
    local rc=0
    "${APT[@]}" install "$@" >> "$W/log/install.log" 2>&1 || rc=$?
    grep -E '^(Setting up|E:|W:)' "$W/log/install.log" | sed 's/^/  /' | tail -n 60 || true
    if [ "$rc" != 0 ] && [ "${ALLOW_FAIL:-0}" = 1 ]; then
        echo "  (a package script failed; going on: $(grep -m 1 -E '^Error!|error:' "$W/log/install.log" || true))"
    elif [ "$rc" != 0 ]; then
        echo "apt-get install failed (log: $W/log/install.log)" >&2; tail -n 30 "$W/log/install.log" >&2; exit 1
    fi
    pkglist "$r" > "$W/log/after.txt"
    # Packages the base had that apt changed (a newer Debian release of a
    # library): their files would replace the base's while the add-on is merged
    join -j 1 "$W/log/before.txt" "$W/log/after.txt" | awk '$2 != $3 { print "  changed in the base: " $1 " " $2 " -> " $3 }' | tee "$W/log/changed.txt"
}

if [ "${ZIRAH_ADDON_SIMULATE:-0}" = 1 ]; then
    make_root "$W/s"
    "${APT[@]}" update > "$W/log/update.log" 2>&1 || { tail -n 20 "$W/log/update.log" >&2; exit 1; }
    for set in "$PACKAGES" "linux-headers-$KVER $DKMS_PACKAGES" "$BUILD_PACKAGES"; do
        [ -n "${set// /}" ] || continue
        echo "== apt-get install $set"
        # shellcheck disable=SC2086
        "${APT[@]}" install -s $set 2>&1 | grep -E '^(Inst|E:|W:)|newly installed|upgraded' | sed 's/^Inst /  + /'
    done
    exit 0
fi

# --- inputs ---
# What the add-on is made from (scripts/addon-inputs.sh): listed before it's
# built, and compared with the last release's when asked to (reuse)
. "$ROOT/scripts/addon-inputs.sh"
inputs_plan
# --- end inputs ---

MODDIR=""
# Built modules are kept per kernel, driver and signing certificate: the next
# version with the same kernel takes them as they are (/var/tmp, the VM's disk)
MODCACHE="/var/tmp/ferrix/addons/modules/$NAME-$KVER-$DRIVER_VERSION-$(openssl x509 -in "$CRT" -noout -fingerprint -sha256 | tr -dc 'A-F0-9' | cut -c1-16)"
if [ -n "$DKMS_PACKAGES" ] && [ -d "$MODCACHE/updates" ]; then
    echo "Kernel modules for $KVER from the cache ($MODCACHE)"
    MODDIR="$MODCACHE"
elif [ -n "$DKMS_PACKAGES" ]; then
    # ---- Kernel modules, built against the image's kernel and signed --------
    echo "Building kernel modules ($DKMS_PACKAGES) for $KVER"
    make_root "$W/k"
    R="$W/k/root"
    # DKMS signs with Zirah's Secure Boot key; the key is only in this
    # throwaway root's /run (a tmpfs), never in the add-on
    install -d -m 700 "$R/run/zirah-addon-key"
    install -m 600 "$KEY" "$R/run/zirah-addon-key/key.pem"
    openssl x509 -in "$CRT" -outform DER -out "$R/run/zirah-addon-key/cert.der"
    mkdir -p "$R/etc/dkms/framework.conf.d"
    printf 'mok_signing_key=/run/zirah-addon-key/key.pem\nmok_certificate=/run/zirah-addon-key/cert.der\n' > "$R/etc/dkms/framework.conf.d/zirah-addon.conf"
    install_pkgs "$R" "linux-headers-$KVER"
    # An add-on may fix its DKMS sources for this kernel (mkosi/addons/NAME/
    # dkms-fix.sh): then the packages' own first build may fail, the fix is
    # applied, and the modules are built below
    if [ -x "$ADD/dkms-fix.sh" ]; then
        # shellcheck disable=SC2086
        ALLOW_FAIL=1 install_pkgs "$R" $DKMS_PACKAGES
        R="$R" KVER="$KVER" "$ADD/dkms-fix.sh"
        chroot "$R" dpkg --configure -a >> "$W/log/install.log" 2>&1 || true
    else
        # shellcheck disable=SC2086
        install_pkgs "$R" $DKMS_PACKAGES
    fi
    # Debian's DKMS packages build for every kernel with headers when they're
    # installed; build here in case that didn't happen (the VM's own kernel
    # is another one)
    for mod in $(chroot "$R" dkms status 2>/dev/null | sed -n 's|^\([^/]*\)/\([^,]*\),.*|\1/\2|p' | sort -u); do
        if ! chroot "$R" dkms status -m "${mod%/*}" -v "${mod#*/}" -k "$KVER" 2>/dev/null | grep -q installed; then
            echo "  dkms build $mod for $KVER"
            chroot "$R" dkms build -m "${mod%/*}" -v "${mod#*/}" -k "$KVER" > "$W/log/dkms.log" 2>&1 || { tail -n 40 "$W/log/dkms.log" >&2; exit 1; }
            chroot "$R" dkms install --force -m "${mod%/*}" -v "${mod#*/}" -k "$KVER" >> "$W/log/dkms.log" 2>&1 || { tail -n 40 "$W/log/dkms.log" >&2; exit 1; }
        fi
    done
    MODDIR="$W/modules"
    mkdir -p "$MODDIR"
    (cd "$R/usr/lib/modules/$KVER" && find updates -name '*.ko*' -exec cp -a --parents {} "$MODDIR/" \;)
    n=$(find "$MODDIR" -name '*.ko*' | wc -l)
    [ "$n" -gt 0 ] || { echo "No kernel modules were built (log: $W/log/install.log, $W/log/dkms.log)" >&2; exit 1; }
    want=$(openssl x509 -in "$CRT" -noout -subject -nameopt multiline | sed -n 's/^ *commonName *= //p')
    for ko in $(find "$MODDIR" -name '*.ko*'); do
        signer=$(modinfo -F signer "$ko" 2>/dev/null || true)
        [ "$signer" = "$want" ] || { echo "$(basename "$ko") is signed by '$signer', not '$want'" >&2; exit 1; }
    done
    echo "  $n modules, signed by $want"
    rm -rf --one-file-system "$MODCACHE"; mkdir -p "$(dirname "$MODCACHE")"; cp -a "$MODDIR" "$MODCACHE"
fi

if [ -n "$PACKAGES" ]; then
    # ---- The add-on's packages ------------------------------------------------
    echo "Installing $PACKAGES"
    make_root "$W/p"
    R="$W/p/root"
    # shellcheck disable=SC2086
    install_pkgs "$R" $PACKAGES
    # The packages it brings (the add-on itself has no package database), for
    # scripts/debian-check.py: has Debian fixed any of them since?
    # (and for the licence check below: "package source-package" of each)
    ALL_PACKAGES=$(chroot "$R" dpkg-query -W -f '${Package} ${source:Package}\n')
    ADDED_PACKAGES=$(chroot "$R" dpkg-query -W -f '${Package} ${Version} ${source:Package}\n' | sort \
        | awk 'NR == FNR { base[$1 " " $2] = 1; next } !(($1 " " $2) in base) { print $1, $3 }' "$W/log/before.txt" -)
    if [ -z "${ZIRAH_ADDON_OUT:-}" ]; then
        mkdir -p "$ROOT/out/$TARGET/packages"
        chroot "$R" dpkg-query -W -f '${Package} ${Version} ${source:Package} ${source:Version}\n' | sort \
            | awk 'NR == FNR { base[$1 " " $2] = 1; next } !(($1 " " $2) in base)' "$W/log/before.txt" - \
            > "$ROOT/out/$TARGET/packages/addon-${NAME}_$VERSION.txt"
    fi
    if [ -n "$MODDIR" ]; then
        mkdir -p "$R/usr/lib/modules/$KVER"
        cp -a "$MODDIR/updates" "$R/usr/lib/modules/$KVER/"
        # The kernel's module lists, with the add-on's modules in them (the
        # add-on's copies replace the base's while it's merged)
        depmod -b "$R" "$KVER"
    fi
    # An add-on may finish its root before it's packed (mkosi/addons/NAME/
    # finish.sh, run with R, the root, and UUP, /usr's upper layer): the office
    # add-on puts LibreOffice's settings files, which Debian keeps in /etc
    # behind links from /usr, in /usr itself
    if [ -x "$ADD/finish.sh" ]; then
        R="$R" UUP="$W/p/uup" "$ADD/finish.sh" || { echo "$ADD/finish.sh failed" >&2; exit 1; }
    fi
    # Settings that packages put in /etc go to their /usr places
    resolve() { chroot "$R" readlink -f "$1" 2>/dev/null; }
    copy_etc() {   # ETC-DIR USR-DIR: each file or link there, as a plain file
        local from=$1 to=$2 f real
        [ -d "$W/p/up$from" ] || return 0
        for f in "$W/p/up$from"/*; do
            [ -e "$f" ] || [ -L "$f" ] || continue
            real=$(resolve "$from/$(basename "$f")")
            [ -n "$real" ] && [ -f "$R$real" ] || { echo "  left out $from/$(basename "$f") (no file behind it)"; continue; }
            mkdir -p "$W/p/uup${to#/usr}"
            [ -e "$W/p/uup${to#/usr}/$(basename "$f")" ] || cp "$R$real" "$W/p/uup${to#/usr}/$(basename "$f")"
            echo "  $from/$(basename "$f") -> $to/"
        done
    }
    copy_etc /etc/modprobe.d /usr/lib/modprobe.d
    copy_etc /etc/udev/rules.d /usr/lib/udev/rules.d
    copy_etc /etc/modules-load.d /usr/lib/modules-load.d
    # Enabled units: static links in /usr/lib/systemd/system
    if [ -d "$W/p/up/etc/systemd/system" ]; then
        (cd "$W/p/up/etc/systemd/system" && find . -mindepth 2 -maxdepth 2 -type l) | while read -r l; do
            l=${l#./}
            case "$(dirname "$l")" in *.wants|*.requires) ;; *) continue ;; esac
            mkdir -p "$W/p/uup/lib/systemd/system/$(dirname "$l")"
            ln -sfn "../$(basename "$(readlink "$W/p/up/etc/systemd/system/$l")")" "$W/p/uup/lib/systemd/system/$l"
            echo "  enabled $l"
        done
    fi
    # Links into /etc (alternatives) point at the files behind them instead
    (cd "$W/p/uup" && find . -type l) | while read -r l; do
        l=${l#./}
        t=$(readlink "$W/p/uup/$l")
        case "$t" in /etc/*) ;; *) continue ;; esac
        real=$(resolve "/usr/$l")
        if [ -n "$real" ] && [ "${real#/usr/}" != "$real" ] && [ -e "$R$real" ]; then
            ln -sfn "$real" "$W/p/uup/$l"
        else
            echo "  removed /usr/$l -> $t (nothing in /usr behind it)"
            rm -f "$W/p/uup/$l"
        fi
    done
    # Debian's GLX alternatives (glx-diversions) move the base's libGL,
    # libEGL and libGLESv2 aside and point their links at the moved copies;
    # with GLVND and Wayland nothing needs that, and the base stays in charge
    # of Mesa: the links and the copies stay out of the add-on
    if [ -d "$W/p/uup/lib/mesa-diverted" ]; then
        (cd "$W/p/uup" && find . -type l) | while read -r l; do
            case "$(readlink "$W/p/uup/$l")" in /usr/lib/mesa-diverted/*|*mesa-diverted/*) rm -f "$W/p/uup/$l"; echo "  left the base's ${l#.}" ;; esac
        done
        rm -rf "$W/p/uup/lib/mesa-diverted"
    fi
    # What else went into /etc stays out of the add-on (listed for the log)
    (cd "$W/p/up" && find etc \( -type f -o -type l \) 2>/dev/null | grep -v -E '^etc/(ld.so.cache|resolv.conf|alternatives/|modprobe.d/|udev/rules.d/|modules-load.d/|systemd/system/)' | sed 's/^/  not in the add-on: \//' | head -n 40) || true
    # The add-on: /usr's upper layer, less overlay whiteouts and the policy file
    rm -f "$W/p/uup/sbin/policy-rc.d"
    (cd "$W/p/uup" && find . -type c) | while read -r c; do echo "  dropped a whiteout: /usr/${c#./}"; rm -f "$W/p/uup/$c"; done
    # Each package's copyright file stays (as in the base image: its licence
    # travels with it); the rest of its documentation doesn't
    if [ -d "$W/p/uup/share/doc" ]; then
        find "$W/p/uup/share/doc" -mindepth 1 \( -type f -o -type l \) ! -name copyright -delete
        find "$W/p/uup/share/doc" -mindepth 1 -depth -type d -empty -delete
    fi
    rm -rf "$W/p/uup/share/man" "$W/p/uup/share/info" "$W/p/uup/share/lintian"
    cp -a "$W/p/uup/." "$W/tree/usr/"
fi

# Which cards it's for (NVIDIA): NVIDIA's own list, supported-gpus.json in
# Debian's nvidia-driver package (downloaded, not installed): every card of
# this driver's branch by PCI ID, with its name and whether NVIDIA marks it
# "kernelopen" (open modules). It goes into the add-on and its .json, where
# zirah-updated picks the add-on whose GPU_LIST matches the card.
GPUS="$W/gpus.json"
echo '{}' > "$GPUS"
if [ -n "$GPU_LIST" ]; then
    mkdir -p "$W/dl" && (cd "$W/dl" && "${APT[@]}" download nvidia-driver > "$W/log/gpus.log" 2>&1) \
        || { echo "Couldn't download nvidia-driver for its GPU list" >&2; tail -n 5 "$W/log/gpus.log" >&2; exit 1; }
    dpkg-deb --fsys-tarfile "$W"/dl/nvidia-driver_*.deb | tar -xO ./usr/share/doc/nvidia-driver/supported-gpus.json.gz | gunzip > "$W/dl/supported-gpus.json"
    python3 -I - "$W/dl/supported-gpus.json" "$GPUS" <<'PY'
import json, sys
chips = json.load(open(sys.argv[1]))["chips"]
out = {}
# Turing cards (GTX 16, RTX 20): the open modules drive them, but only the
# closed ones can switch a laptop's card off while nothing uses it (NVIDIA's
# README, "Open Linux Kernel Modules", known issues). A third word,
# "laptop-closed", says so, and zirah-updated gives laptops with such a card
# the closed modules (src/updated/addons.cpp, cardKind). "runtimepm" is
# NVIDIA's own mark for the chips that can do it at all.
marked = any("runtimepm" in c.get("features", []) for c in chips)
def turing(dev):
    n = int(dev.split(":")[1], 16)
    return 0x1e00 <= n <= 0x1fff or 0x2180 <= n <= 0x21ff
for c in chips:
    if c.get("legacybranch"):
        continue   # needs an older driver than this one
    dev = "10de:" + c["devid"].lower().replace("0x", "").zfill(4)
    kind = "open" if "kernelopen" in c.get("features", []) else "closed"
    # Several names can share an ID (desktop and laptop); keep the first
    card = [c["name"], kind]
    if kind == "open" and turing(dev) and ("runtimepm" in c.get("features", []) or not marked):
        card.append("laptop-closed")
    out.setdefault(dev, card)
json.dump(out, open(sys.argv[2], "w"), separators=(",", ":"), sort_keys=True)
print("  NVIDIA's list: %d cards, %d with open modules, %d of them with closed ones in a laptop"
      % (len(out), sum(1 for v in out.values() if v[1] == "open"), sum(1 for v in out.values() if len(v) > 2)))
PY
    mkdir -p "$W/tree/usr/share/zirah/addons"
    cp "$GPUS" "$W/tree/usr/share/zirah/addons/$NAME-gpus.json"
fi

# An add-on's own programs (mkosi/addons/NAME/build.sh), built in a third
# throwaway root that also gets BUILD_PACKAGES (a compiler, an SDK): those
# never go into the add-on, only what the script writes to /out inside that
# root does. The repository is at /src there, read-only. The office add-on
# builds Zirah AI there, its C++ LibreOffice extension, against the
# LibreOffice SDK of the same Debian release the add-on carries.
if [ -f "$ADD/build.sh" ]; then
    echo "Building the add-on's own programs (mkosi/addons/$NAME/build.sh; build root: $BUILD_PACKAGES)"
    make_root "$W/b"
    R="$W/b/root"
    # shellcheck disable=SC2086
    [ -z "${BUILD_PACKAGES// /}" ] || install_pkgs "$R" $BUILD_PACKAGES
    mkdir -p "$R/src" "$R/out"
    domount -o bind,ro "$ROOT" "$R/src"
    # How many compiles at once (ZIRAH_JOBS): every core, but an add-on for
    # the other chip compiles under qemu-user, where one big C++ file takes
    # a gigabyte or more; eight at once ran the 8 GB build VM out of memory
    # (ai-pictures for x86-64, 23 Dec 2026). There: one job per 2 GiB.
    JOBS=$(nproc)
    case "$ARCH:$(uname -m)" in
        arm64:aarch64|x86-64:x86_64) ;;
        *)  MEMJ=$(awk '/^MemTotal:/ { print int($2 / 2097152) }' /proc/meminfo)
            [ "${MEMJ:-0}" -ge 1 ] 2>/dev/null || MEMJ=1
            [ "$MEMJ" -lt "$JOBS" ] && JOBS=$MEMJ ;;
    esac
    if ! chroot "$R" /usr/bin/env -i PATH=/usr/bin:/usr/sbin HOME=/root LC_ALL=C.UTF-8 ZIRAH_ARCH="$ARCH" ZIRAH_JOBS="$JOBS" \
            bash "/src/mkosi/addons/$NAME/build.sh" > "$W/log/build.log" 2>&1; then
        tail -n 40 "$W/log/build.log" >&2
        echo "mkosi/addons/$NAME/build.sh failed (log: $W/log/build.log)" >&2
        exit 1
    fi
    sed 's/^/  /' "$W/log/build.log" | tail -n 12
    cp -a "$R/out/." "$W/tree/"
fi

# Zirah's own files for the add-on
[ -d "$ADD/extra" ] && cp -a "$ADD/extra/." "$W/tree/"
# Licences (legal check, 21 Dec 2026): every package the add-on brings has
# its copyright file in the add-on or in the base image, and an add-on with
# programs of its own (build.sh) carries their licences under
# /usr/share/doc or /usr/share/licenses. A missing one stops the build.
missing=""
if [ -n "${ADDED_PACKAGES:-}" ]; then
    # A package whose doc folder is a link to another package of the same
    # source (dpkg leaves the link out here) is covered by that package's file
    missing=$(awk 'FILENAME == ARGV[1] { have[$1] = 1; next }
                   FILENAME == ARGV[2] { if ($1 in have) ok[$2] = 1; next }
                   !($1 in have) && !($2 in ok) { printf " %s", $1 }' \
        <(for d in "$W/tree/usr/share/doc" "$W/base-usr/share/doc"; do
              [ -d "$d" ] && find "$d" -mindepth 2 -maxdepth 2 -name copyright -printf '%h\n' | sed 's|.*/||'
          done | sort -u) \
        <(printf '%s\n' "$ALL_PACKAGES") <(printf '%s\n' "$ADDED_PACKAGES"))
fi
# (Only the folders that are there: find fails on a missing one, and with
# pipefail that read as "no licence" for every add-on with a build.sh)
lic_dirs=()
for d in "$W/tree/usr/share/doc" "$W/tree/usr/share/licenses"; do [ -d "$d" ] && lic_dirs+=("$d"); done
if [ -f "$ADD/build.sh" ] && { [ ${#lic_dirs[@]} -eq 0 ] || [ -z "$(find "${lic_dirs[@]}" -type f \( -iname 'copyright' -o -iname 'LICEN[CS]E*' -o -iname 'COPYING*' -o -iname '*-licences.txt' \) -print -quit)" ]; }; then
    missing="$missing (mkosi/addons/$NAME/build.sh: no licence under /usr/share/doc or /usr/share/licenses)"
fi
if [ -n "$missing" ]; then
    echo "No licence text for:$missing" >&2
    echo "Every package and program in an add-on has to carry its licence (Debian's copyright file, or the project's own LICENSE)." >&2
    exit 1
fi

# What it is, and which Zirah it fits: systemd-sysext merges it only when ID
# matches and then, when both say one, SYSEXT_LEVEL (Zirah from 0.9.3 on);
# otherwise VERSION_ID (sealed Zirah's VERSION_ID is its version). Nothing
# in it names the version or the time it was made (only its .json does), so
# an add-on whose files didn't change comes out byte for byte the same.
mkdir -p "$W/tree/usr/lib/extension-release.d"
{
    echo "ID=zirah"
    if [ -n "$LEVEL" ]; then echo "SYSEXT_LEVEL=$LEVEL"; else echo "VERSION_ID=$VERSION"; fi
    echo "ARCHITECTURE=$ARCH"
    echo "SYSEXT_SCOPE=system"
    [ "$RELOAD_MANAGER" = 1 ] && echo "EXTENSION_RELOAD_MANAGER=1"
    echo "ZIRAH_ADDON_NAME=$NAME"
    echo "ZIRAH_ADDON_TITLE=\"$TITLE\""
    echo "ZIRAH_ADDON_DRIVER=$DRIVER_VERSION"
    [ -n "$GPU_LIST" ] && echo "ZIRAH_ADDON_GPUS=$GPU_LIST"
    # (tests: a test add-on that differs from the last one built)
    [ "$NAME" = test ] && [ -n "${ZIRAH_ADDON_TEST_MARK:-}" ] && echo "ZIRAH_ADDON_TEST_MARK=${ZIRAH_ADDON_TEST_MARK//[^a-z0-9]/}"
    # (kernel modules fit only this kernel)
    [ -n "$DKMS_PACKAGES" ] && echo "ZIRAH_ADDON_KERNEL=$KVER"
    [ -n "$LEVEL" ] || echo "ZIRAH_ADDON_BUILT=$(date -u +%Y-%m-%dT%H:%MZ)"
} > "$W/tree/usr/lib/extension-release.d/extension-release.$NAME"
chown -R root:root "$W/tree"
# Without overlayfs's own notes (trusted.overlay.*: the throwaway roots'
# overlays leave them on the folders, among them a new random overlay.uuid
# each build); they mean nothing in an add-on
python3 -I - "$W/tree" <<'PY'
import os, sys
for root, dirs, files in os.walk(sys.argv[1]):
    for p in [root] + [os.path.join(root, n) for n in dirs + files]:
        try:
            names = os.listxattr(p, follow_symlinks=False)
        except OSError:
            continue
        for x in names:
            if x.startswith("trusted.overlay."):
                os.removexattr(p, x, follow_symlinks=False)
PY
# Every file's time the same (what the packages say, or this build's time
# for what was made here, would differ from build to build); erofs keeps them
if [ -n "$LEVEL" ]; then
    export SOURCE_DATE_EPOCH=1767225600   # 2026-01-01
    find "$W/tree" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
fi

# ---- The image: erofs, dm-verity, the signed root hash ------------------------
RAW="$W/$NAME.raw"
# The seed (partition UUIDs, the verity salt) is the add-on's own, the same
# for every version, so an add-on whose files didn't change comes out the same
# and an update downloads nothing of it (smaller updates, scripts/pieces.py)
SEED=$(python3 -I -c 'import sys, uuid; print(uuid.uuid5(uuid.NAMESPACE_URL, "zirah-addon:" + sys.argv[1] + ":" + sys.argv[2]))' "$NAME" "$ARCH")
systemd-repart --empty=create --size=auto --dry-run=no --offline=yes --architecture="$ARCH" \
    --definitions="$ROOT/mkosi/addons/repart.d" --copy-source="$W/tree" \
    --private-key="$KEY" --certificate="$CRT" --seed="$SEED" --json=off "$RAW" > "$W/log/repart.log" 2>&1 \
    || { tail -n 30 "$W/log/repart.log" >&2; exit 1; }
# The post-quantum signature: ML-DSA-65 over the same root hash, added to
# the signature partition's JSON (16 KiB, room to spare) beside systemd's
# PKCS#7 one ("zirahMlDsa65"; systemd reads only its own fields)
python3 -I - "$RAW" "$MLKEY" "$W/roothash" <<'PY'
import base64, json, subprocess, sys
raw, key, rhfile = sys.argv[1:4]
SIG_TYPES = {"6db69de6-29f4-4758-a7a5-962190f00ce3", "41092b05-9fc8-4523-994f-2def0408b176",   # root-verity-sig arm64, x86-64
             "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a", "e7bb33fb-06cf-4e81-8273-e543b413e2e2"}   # usr-verity-sig arm64, x86-64
t = json.loads(subprocess.run(["sfdisk", "-J", raw], capture_output=True, check=True).stdout)["partitiontable"]
sector = t.get("sectorsize", 512)
p = [p for p in t["partitions"] if p["type"].lower() in SIG_TYPES]
if len(p) != 1:
    sys.exit("build-addon: no single signature partition in the add-on")
start, size = p[0]["start"] * sector, p[0]["size"] * sector
with open(raw, "r+b") as f:
    f.seek(start)
    j = json.loads(f.read(size).rstrip(b"\0"))
    with open(rhfile, "w") as h:
        h.write(j["rootHash"])
    if key == "none":
        sys.exit(0)
    # (deterministic, FIPS 204's other mode: the same root hash gets the same
    # signature, so an unchanged add-on stays byte for byte the same)
    sig = subprocess.run(["openssl", "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", rhfile,
                          "-pkeyopt", "context-string:zirah-addon", "-pkeyopt", "deterministic:1"],
                         capture_output=True, check=True).stdout
    j["zirahMlDsa65"] = base64.b64encode(sig).decode()
    out = json.dumps(j, separators=(",", ":")).encode()
    if len(out) >= size:
        sys.exit("build-addon: no room for the ML-DSA signature")
    f.seek(start)
    f.write(out + b"\0" * (size - len(out)))
print("  ML-DSA-65 signature added (%d bytes)" % len(sig))
PY
systemd-dissect --no-pager "$RAW" 2>/dev/null | sed -n '1,/^$/p' | sed 's/^/  /' || true
rawsize=$(stat -c %s "$RAW")
xz -T0 -6 -c --check=crc64 "$RAW" > "$DEST/addon-${NAME}_$VERSION.raw.xz"
size=$(stat -c %s "$DEST/addon-${NAME}_$VERSION.raw.xz")
# Plain as well, with its piece list: a computer that has the add-on for an
# earlier version downloads only the pieces that changed (smaller updates)
cp --sparse=never "$RAW" "$DEST/addon-${NAME}_$VERSION.raw"
python3 -I "$ROOT/scripts/pieces.py" make "$DEST/addon-${NAME}_$VERSION.raw" > /dev/null
signer=$(openssl x509 -in "$CRT" -noout -subject -nameopt multiline | sed -n 's/^ *commonName *= //p')
[ "$MLKEY" = none ] || signer="$signer + ML-DSA-65"
# What the add-on is, for zirah-updated (Control Panel shows the size before
# installing; "gpuList" and "gpus" say which cards it's for)
# ("rootHash": what its files are; "rawSha256": the image, signatures and
# all; "image": the version in its file names, which a later version's .json
# names when scripts/publish.sh carries this one over because it came out
# byte for byte the same; "level": the compatibility level it was made with)
python3 -I - "$DEST/addon-${NAME}_$VERSION.json" "$GPUS" "$NAME" "$TITLE" "$VERSION" "$DRIVER_VERSION" "$KVER" "$size" "$rawsize" "$signer" "$GPU_LIST" "$(cat "$W/roothash")" "$LEVEL" "$(sha256sum "$RAW" | cut -d' ' -f1)" <<'PY'
import json, sys, time
out, gpus, name, title, version, driver, kver, size, rawsize, signer, gpulist, roothash, level, rawsha = sys.argv[1:15]
o = {"name": name, "title": title, "version": version, "image": version, "driver": driver, "kernel": kver, "size": int(size),
     "installedSize": int(rawsize), "signer": signer, "built": int(time.time()), "rootHash": roothash, "rawSha256": rawsha}
if level:
    o["level"] = level
if gpulist:
    o["gpuList"] = gpulist
    o["gpus"] = json.load(open(gpus))
json.dump(o, open(out, "w"), separators=(",", ":"))
PY
# --- inputs ---
# Its inputs list beside it (addon-NAME_VERSION.inputs), for the next release
inputs_record
# --- end inputs ---
if [ -z "${ZIRAH_ADDON_OUT:-}" ]; then
    ${UPD_ENV[@]+"${UPD_ENV[@]}"} "$ROOT/scripts/update-set.sh" sign "$TARGET" "$VERSION"
fi
echo "Add-on $NAME for $VERSION: $(numfmt --to=iec "$size") download, $(numfmt --to=iec "$rawsize") on disk, signed by $signer -> $DEST/addon-${NAME}_$VERSION.raw.xz"
