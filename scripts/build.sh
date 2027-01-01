#!/usr/bin/env bash
# Build a Zirah image inside the build VM and copy it to out/<target>/.
# Usage: scripts/build.sh [arm64|x86-64] [profile[,profile...]] [version]
#   scripts/build.sh arm64              VM image        -> out/arm64/
#   scripts/build.sh x86-64 hardware    USB/real PC     -> out/x86-64-hardware/
#   scripts/build.sh arm64 sealed       sealed system   -> out/arm64-sealed/
#   scripts/build.sh x86-64 sealed,hardware 0.1.1       -> out/x86-64-sealed-hardware/
# Profiles live in mkosi/mkosi.profiles/. A version (digits and dots) is only
# for sealed builds; without one they take mkosi/mkosi.version.
# A sealed build also writes its update files to out/<target>/updates/<version>/
# (scripts/update-set.sh; publish them to a channel with
# "scripts/update-set.sh publish <target> <version> stable", inside the VM).
# ZIRAH_TEST_BROKEN_DESKTOP=1 scripts/build.sh arm64 sealed 0.1.2 makes a TEST
# version whose login screen quits at once (for testing that an update which
# doesn't start goes back by itself); never publish one anywhere else.
# Several Claude sessions share the build VM: builds wait their turn (one at
# a time, the VM has 8 GB), and a non-sealed build is skipped when out/<target>
# already has every change in the folder, so sessions test on the same image.
# ZIRAH_BUILD_BY=<name> says who builds (shown to whoever waits);
# ZIRAH_BUILD_FORCE=1 builds even when nothing changed.
# ZIRAH_ADDONS="nvidia test" (sealed builds): also builds those system
# add-ons for the new version (scripts/build-addon.sh), into its update set.
# ZIRAH_X86_EMULATED=1 (x86-64 builds): Zirah's x86-64 code is compiled the
# old way, by the image's own compiler under emulation (113 min instead of 72
# with Rosetta, 7.5 h without), not by the build VM's own cross compiler
# (docs/design.md, "x86-64 compiled natively"). The way back for a release,
# without changing any code.
# x86-64 builds run the build root's x86-64 programs under Apple's Rosetta
# when the build VM has it on (build/lima-zirah.yaml), else under qemu-user:
# the same files, slower. BUILD-INFO says which (docs/design.md, "x86-64
# under Rosetta").
#
# Release builds (docs/design.md, "Release builds, keys and publishing"):
#   ZIRAH_UPDATE_URL=https://updates.example.org/zirah/ \
#   ZIRAH_PROJECT_URL=https://github.com/OWNER/Zirah \
#   scripts/build.sh x86-64 sealed,hardware 1.0.0 --release   -> out/x86-64-sealed-hardware-release/
# signs with the release keys from the mounted key image (scripts/release-keys.sh
# mount), which go into the build VM only on a tmpfs, for this build; builds
# with ZIRAH_DEV=0 (no dev account, no serial auto-login, no "development"
# anywhere); checks the result (scripts/release-check.sh) and refuses the
# development keys, an address that isn't https, and the test add-on.
# --release-test does the same with a TEST RELEASE key image (or the real
# one) and allows a local address (http://10.0.2.2:PORT/), for QEMU tests:
# -> out/<target>-release-test/. ZIRAH_UPDATE_URL is where scripts/publish.sh's
# folder will be served; the image looks in ZIRAH_UPDATE_URL/<arch>/<channel>/,
# or, when it has {arch} and {channel} in it (a GitHub release per
# architecture and channel: https://github.com/OWNER/REPO/releases/download/{arch}-{channel}),
# there with them filled in.
# Development builds leave out ZIRAH_UPDATE_URL (they keep the local
# address in mkosi.profiles/sealed/mkosi.extra/usr/lib/zirah/updates.conf).
# What a release calls itself (Beta, RC or nothing after the number) and the
# update channel its computers follow come from scripts/release.conf, so they
# are part of the commit it's built from.
set -euo pipefail

# --- release ---
RELEASE=no
REL_PUB="" REL_VMDIR="" REL_URL="" REL_PROJECT="" REL_KIND="" REL_KEYS="" REL_ARGS=""
REL_STAGE="" REL_CHANNEL="" REL_SHOWN=""
_args=()
for _a in "$@"; do
  case "$_a" in
    --release) RELEASE=release ;;
    --release-test) RELEASE=test ;;
    --*) echo "Unknown option $_a" >&2; exit 1 ;;
    *) _args+=("$_a") ;;
  esac
done
set -- "${_args[@]+"${_args[@]}"}"
# --- end release ---

ARCH="${1:-arm64}"
PROFILE="${2:-}"
VERSION="${3:-}"
# --- kernel test ---
# ZIRAH_KERNEL=backports: a TEST build with Debian 13's backports kernel
# instead of Debian 13's own (mkosi/mkosi.profiles/kernel-backports), into
# out/<target>-kernel-backports. Unset, nothing changes.
case "${ZIRAH_KERNEL:-}" in
  "") ;;
  backports) PROFILE="${PROFILE:+$PROFILE,}kernel-backports" ;;
  *) echo "ZIRAH_KERNEL: backports, or unset for Debian 13's own kernel" >&2; exit 1 ;;
esac
# --- end kernel test ---
case "$ARCH" in
  arm64|x86-64) ;;
  *) echo "Architecture must be arm64 or x86-64" >&2; exit 1 ;;
esac

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
for p in ${PROFILE//,/ }; do
  if [ ! -e "$ROOT/mkosi/mkosi.profiles/$p" ] && [ ! -e "$ROOT/mkosi/mkosi.profiles/$p.conf" ]; then
    echo "No profile '$p' in mkosi/mkosi.profiles/" >&2; exit 1
  fi
done
TARGET="$ARCH${PROFILE:+-${PROFILE//,/-}}"
PROFILE_ARG="${PROFILE:+--profile=$PROFILE}"
# The sealed system (mkosi/mkosi.profiles/sealed) has no root partition in the
# image, so the system partition isn't made tight afterwards (below).
SEALED=no
case ",$PROFILE," in *,sealed,*) SEALED=yes ;; esac
VERSION_ARG=""
if [ -n "$VERSION" ]; then
  [ "$SEALED" = yes ] || { echo "A version is only for sealed builds" >&2; exit 1; }
  [[ "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]] || { echo "Version: digits and dots, like 0.1.1" >&2; exit 1; }
  VERSION_ARG="--image-version=$VERSION"
fi
X86_COMPILE=
if [ "$ARCH" = x86-64 ]; then
  if [ "${ZIRAH_X86_EMULATED:-0}" = 1 ]; then
    VERSION_ARG="$VERSION_ARG --environment=ZIRAH_NATIVE_TOOLS=0"
    X86_COMPILE="emulated, by the image's own compiler (ZIRAH_X86_EMULATED=1)"
  else
    X86_COMPILE="natively, by the build VM's cross compiler of the same GCC and binutils (mkosi/mkosi.build)"
  fi
fi
if [ "${ZIRAH_TEST_BROKEN_DESKTOP:-0}" = 1 ]; then
  [ "$SEALED" = yes ] || { echo "ZIRAH_TEST_BROKEN_DESKTOP is only for sealed builds" >&2; exit 1; }
  VERSION_ARG="$VERSION_ARG --environment=ZIRAH_TEST_BROKEN_DESKTOP=1"
fi
# Reproducible builds (docs/design.md, "Smaller updates"): systemd-repart's
# seed (the /usr erofs's UUID, the verity salt, the image's partition and
# disk IDs) is the version's own, not a new random one each build, so a
# version built again comes out the same. Each version still gets its own
# IDs, as before (an older and a newer Zirah on one disk, or two sticks).
if [ "$SEALED" = yes ]; then
  SEED_VERSION="${VERSION:-$(tr -d '[:space:]' < "$ROOT/mkosi/mkosi.version")}"
  SEED=$(python3 -I -c 'import sys, uuid; print(uuid.uuid5(uuid.NAMESPACE_URL, "zirah-image:" + sys.argv[1] + ":" + sys.argv[2]))' "$ARCH" "$SEED_VERSION")
  VERSION_ARG="$VERSION_ARG --seed=$SEED"
fi

# --- release ---
# OUTT: the folder in out/ (a release build's has -release or -release-test
# after the target, so development files never mix with release ones). The
# build folder in the VM (and its caches) stays the target's own.
OUTT="$TARGET"
if [ "$RELEASE" != no ]; then
  FX_ROOT="$ROOT"
  # shellcheck source=release-lib.sh
  . "$ROOT/scripts/release-lib.sh"
  [ "$SEALED" = yes ] || fx_die "A release is a sealed build: scripts/build.sh ARCH sealed[,hardware] VERSION --release"
  [ -n "$VERSION" ] || fx_die "A release build needs its version: scripts/build.sh $ARCH $PROFILE VERSION --release"
  [ "${ZIRAH_TEST_BROKEN_DESKTOP:-0}" != 1 ] || fx_die "ZIRAH_TEST_BROKEN_DESKTOP is never a release"
  case " ${ZIRAH_ADDONS:-} " in *" test "*) [ "$RELEASE" = test ] || fx_die "The test add-on is never in a release (ZIRAH_ADDONS)" ;; esac
  REL_URL=$(fx_update_base "$RELEASE" "$ARCH")
  REL_PROJECT=$(fx_project_url "$RELEASE")
  if [ "$RELEASE" = release ]; then
    REL_KEYS=$(fx_keydir release) || fx_die "Open the release key image first: scripts/release-keys.sh mount"
    OUTT="$TARGET-release"; REL_KIND=release
  else
    # A TEST RELEASE key image if one is open, else the real one
    REL_KEYS=$(fx_keydir test 2>/dev/null || fx_keydir release 2>/dev/null) \
      || fx_die "Open a key image first: scripts/release-keys.sh --test mount (or scripts/release-keys.sh mount)"
    OUTT="$TARGET-release-test"; REL_KIND=release-test
  fi
  REL_PUB=$(fx_pubdir "$(cat "$REL_KEYS/KIND")")
  fx_check_keys "$REL_KEYS" "$REL_PUB"
  # Its stage and channel (scripts/release.conf): "Zirah 0.9 Beta" follows
  # beta; a finished "Zirah 1.0" normally stable
  [ -f "$ROOT/scripts/release.conf" ] || fx_die "scripts/release.conf is missing"
  REL_STAGE=$(sed -n 's/^Stage=[[:space:]]*//p' "$ROOT/scripts/release.conf" | tail -n 1 | tr -d '[:space:]')
  REL_CHANNEL=$(sed -n 's/^Channel=[[:space:]]*//p' "$ROOT/scripts/release.conf" | tail -n 1 | tr -d '[:space:]')
  case "$REL_STAGE" in
    beta) _label=" Beta" ;;
    rc) _label=" RC" ;;
    "") _label="" ;;
    *) fx_die "scripts/release.conf: Stage is beta, rc or nothing (not '$REL_STAGE')" ;;
  esac
  case "$REL_CHANNEL" in beta|stable) ;; *) fx_die "scripts/release.conf: Channel is beta or stable (not '$REL_CHANNEL')" ;; esac
  [ -z "$REL_STAGE" ] || [ "$REL_CHANNEL" = beta ] || fx_die "scripts/release.conf: a $REL_STAGE build follows the beta channel (Channel=beta)"
  [[ "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]] || fx_die "A release's version is digits and dots, like 0.9.0 (the stage, $REL_STAGE, is in scripts/release.conf)"
  # Shown as 0.9 for 0.9.0 and 1.0 for 1.0.0; 0.9.1 stays 0.9.1
  if [[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.0$ ]]; then REL_SHOWN="${VERSION%.0}$_label"; else REL_SHOWN="$VERSION$_label"; fi
  # The browser helpers' ids must stay the ones computers already have
  for _k in passwords downloads; do
    [ -f "$ROOT/out/browser-helper-keys/$ARCH/zirah-$_k.pem" ] || fx_die "out/browser-helper-keys/$ARCH/zirah-$_k.pem is missing: a release keeps the browser helpers' ids (src/browser-helpers/README.md)"
  done
  echo "Release build ($REL_KIND) of $TARGET $VERSION with the $(cat "$REL_KEYS/KIND") keys, updates from $(fx_channel_url "$REL_URL" "$REL_CHANNEL") -> out/$OUTT/" >&2
  echo "It says \"Zirah $REL_SHOWN\" and follows the $REL_CHANNEL channel (scripts/release.conf)" >&2
fi
# --- end release ---

# Build on the VM's own disk: faster than the shared folder, and it keeps
# file ownership inside the image correct. mkosi uses the mkosi.cache/ and
# mkosi.output/ folders it finds next to the config.
WORK="/var/tmp/ferrix/$TARGET"

# One build at a time: a lock folder in out/ (mkdir is atomic; macOS has no
# flock), taken over when the build that holds it is gone.
LOCK="$ROOT/out/.build.lock"
mkdir -p "$ROOT/out/$TARGET"
waited=no
while ! mkdir "$LOCK" 2>/dev/null; do
  holder=$(cat "$LOCK/owner" 2>/dev/null || true)
  pid=${holder%% *}
  if [ -n "$pid" ] && ! kill -0 "$pid" 2>/dev/null; then
    rm -rf "$LOCK"; continue
  fi
  [ "$waited" = yes ] || echo "Waiting for the build that is running (${holder#* })" >&2
  waited=yes
  sleep 30
done
trap 'rm -rf "$LOCK"' EXIT
echo "$$ $TARGET, by ${ZIRAH_BUILD_BY:-unknown}, since $(date '+%H:%M')" > "$LOCK/owner"
# A build started some other way (an older copy of this script) may still run
while limactl shell "$VM" -- pgrep -f "[m]kosi --arch" > /dev/null 2>&1; do
  [ "$waited" = yes ] || echo "Waiting for the mkosi build already running in $VM" >&2
  waited=yes
  sleep 30
done
# Which program runs the x86-64 build root's programs (Lima registers Rosetta
# at every start of the VM, after qemu-user, so it wins when it is on)
X86_RUNNER=
if [ "$ARCH" = x86-64 ]; then
  if [ "$(limactl shell "$VM" -- head -n 1 /proc/sys/fs/binfmt_misc/rosetta 2> /dev/null < /dev/null)" = enabled ]; then
    X86_RUNNER="Rosetta"
  else
    X86_RUNNER="qemu-user (Rosetta is off in $VM)"
    echo "Note: Rosetta is off in $VM, so the x86-64 build root's programs run under qemu-user: the same files, about 40 min slower. 'echo 1 | sudo tee /proc/sys/fs/binfmt_misc/rosetta' in the VM turns it on (docs/design.md, \"x86-64 under Rosetta\")" >&2
  fi
fi

# --- prebuilt ---
# Programs Zirah builds from their own source once per version and
# architecture, kept as packages in out/prebuilt/ (Rosenpass, post-quantum
# keys for VPNs: scripts/build-rosenpass.sh ARCH, run by hand; rclone for
# cloud drives: scripts/build-rclone.sh ARCH, run from here). The image
# gets Rosenpass when this architecture's package is there; without it the
# build carries on with a warning (that image has no post-quantum VPN keys).
case "$ARCH" in arm64) PREARCH=arm64 ;; x86-64) PREARCH=amd64 ;; esac
PREBUILT_ARGS=""
if ls "$ROOT/out/prebuilt/"rosenpass_*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="--package=rosenpass"
else
  echo "WARNING: no Rosenpass package for $ARCH in out/prebuilt/: this image gets no post-quantum VPN keys (make it with scripts/build-rosenpass.sh $ARCH)" >&2
fi
# Cloud drives' engine (rclone 1.76 with only the services Files uses,
# scripts/build-rclone.sh, about 27 MB): made here the first time for this
# architecture (Go cross-compiles in the build VM, a few minutes). If that
# fails the image is built anyway, without cloud drives (Files and Control
# Panel say the engine is missing); this never fails the build.
if ! ls "$ROOT/out/prebuilt/"zirah-rclone_*_"$PREARCH".deb > /dev/null 2>&1; then
  echo "No cloud drives engine for $ARCH in out/prebuilt/ yet: building it (scripts/build-rclone.sh $ARCH)" >&2
  ZIRAH_BUILD_LOCK_HELD=1 "$ROOT/scripts/build-rclone.sh" "$ARCH" >&2 \
    || echo "WARNING: the cloud drives engine didn't build for $ARCH: this image has no cloud drives (try scripts/build-rclone.sh $ARCH)" >&2
fi
if ls "$ROOT/out/prebuilt/"zirah-rclone_*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-rclone"
fi
# Zirah Chat's engine, Delta Chat's core (deltachat-rpc-server 2.73, about
# 20 MB; scripts/build-deltachat.sh ARCH, run by hand: Rust under emulation
# takes an hour or two for x86-64). Without it the image is built anyway:
# Zirah Chat then says its engine is missing; never fails.
if ls "$ROOT/out/prebuilt/"deltachat-rpc-server_*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=deltachat-rpc-server"
else
  echo "Note: no Delta Chat core for $ARCH in out/prebuilt/: this image's Zirah Chat can't send or receive (make it with scripts/build-deltachat.sh $ARCH)" >&2
fi
# Zirah Phone's obexd (an iPhone's texts over Bluetooth MAP), rebuilt from
# Debian's BlueZ 5.82 source without Evolution's libraries
# (scripts/build-obexd.sh ARCH, run by hand). Without it the image is built
# anyway: Zirah Phone then says an iPhone's texts can't come; never fails.
if ls "$ROOT/out/prebuilt/"bluez-obexd_*zirah*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=bluez-obexd"
else
  echo "Note: no Zirah obexd for $ARCH in out/prebuilt/: this image's Zirah Phone gets no iPhone texts (make it with scripts/build-obexd.sh $ARCH)" >&2
fi
# AAC music for AirPods and other earbuds isn't in the image (the legal
# check, 21 Dec 2026: Fraunhofer's library is non-free and comes with no
# patent rights): it's the "aac" add-on (mkosi/addons/aac), which people pick
# in Control Panel › Bluetooth. Earbuds play in SBC without it.
# The X server for Linux boxes' apps that need X11 (xwayland-satellite,
# about 3 MB, scripts/build-xwayland-satellite.sh ARCH, run by hand: a Rust
# build). Without it the image is built anyway: Lockers' "Apps that need X11"
# then says this copy of Zirah has none; never fails.
if ls "$ROOT/out/prebuilt/"zirah-xwayland-satellite_*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-xwayland-satellite"
else
  echo "Note: no X server for Linux boxes for $ARCH in out/prebuilt/: this image's boxes get no X11 apps (make it with scripts/build-xwayland-satellite.sh $ARCH)" >&2
fi
# Windows apps' runtime (Wine 11.16 with Zirah's patches; on arm64 with FEX
# and Box64), about 400 MB: scripts/build-wine.sh ARCH all, run by hand (a
# long build). Without it the image is built anyway: double-clicking a Windows
# program then says this copy of Zirah has no Windows apps; never fails.
if ls "$ROOT/out/prebuilt/"zirah-windows-runtime_*_"$PREARCH".deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-windows-runtime"
else
  echo "Note: no Windows apps runtime for $ARCH in out/prebuilt/: this image runs no Windows programs (make it with scripts/build-wine.sh $ARCH all)" >&2
fi
# Zirah Reader's MuPDF (books, in the sealed zirah-reader-book), rebuilt from
# Debian's mupdf source without the fonts MuPDF carries for other scripts
# (scripts/build-mupdf.sh ARCH, run by hand). Its libmupdf25.1 and
# libmupdf-dev carry Debian's version + "zirah1", so apt takes them over
# Debian's from Zirah's own repository (every out/prebuilt/*.deb goes there)
# and nothing is added here. Without them, or once Debian ships a newer mupdf
# (a security fix), the image gets Debian's libmupdf25.1 (about 72 MB) and
# books still open; this never fails the build.
if ! ls "$ROOT/out/prebuilt/"libmupdf25.1_*zirah*_"$PREARCH".deb > /dev/null 2>&1 \
    || ! ls "$ROOT/out/prebuilt/"libmupdf-dev_*zirah*_"$PREARCH".deb > /dev/null 2>&1; then
  echo "Note: no lean MuPDF for $ARCH in out/prebuilt/: this image gets Debian's libmupdf25.1, about 72 MB (make it with scripts/build-mupdf.sh $ARCH)" >&2
fi
# Zirah's offline places list (Weather's "Add a place", Clocks' world clocks):
# GeoNames cities5000 compacted into the zirah-places package (arch all,
# scripts/build-places.sh, about 2.3 MB in the image), made here the first
# time. Without it Weather and Clocks take typed coordinates only; this never
# fails the build.
if ! ls "$ROOT/out/prebuilt/"zirah-places_*_all.deb > /dev/null 2>&1; then
  echo "No places list in out/prebuilt/ yet: making it (scripts/build-places.sh)" >&2
  "$ROOT/scripts/build-places.sh" >&2 \
    || echo "WARNING: the places list didn't build: Weather and Clocks take typed coordinates only (try scripts/build-places.sh)" >&2
fi
if ls "$ROOT/out/prebuilt/"zirah-places_*_all.deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-places"
fi
# tldr's pages for the Terminal (tldr-pages, CC BY 4.0, pinned release and
# SHA-256: scripts/build-tldr.sh, about 9 MB in the sealed image), made here
# the first time. Without them tldr says it has no pages; this never fails
# the build.
if ! ls "$ROOT/out/prebuilt/"zirah-tldr-pages_*_all.deb > /dev/null 2>&1; then
  echo "No tldr pages in out/prebuilt/ yet: making them (scripts/build-tldr.sh)" >&2
  "$ROOT/scripts/build-tldr.sh" >&2 \
    || echo "WARNING: tldr's pages didn't build: tldr says it has no pages (try scripts/build-tldr.sh)" >&2
fi
if ls "$ROOT/out/prebuilt/"zirah-tldr-pages_*_all.deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-tldr-pages"
fi
# Zirah Dictionary's Urdu, Pashto and English (Wiktionary and OPED in dictd's
# format, scripts/build-dictionary-ur-ps.sh, about 5.9 MB in the image; OK'd
# 13 December 2026), made here the first time. Without it the Dictionary has
# English and the FreeDict add-ons only; this never fails the build.
if ! ls "$ROOT/out/prebuilt/"zirah-dictionary-ur-ps_*_all.deb > /dev/null 2>&1; then
  echo "No Urdu and Pashto dictionaries in out/prebuilt/ yet: making them (scripts/build-dictionary-ur-ps.sh)" >&2
  "$ROOT/scripts/build-dictionary-ur-ps.sh" >&2 \
    || echo "WARNING: the Urdu and Pashto dictionaries didn't build: the Dictionary has English only (try scripts/build-dictionary-ur-ps.sh)" >&2
fi
if ls "$ROOT/out/prebuilt/"zirah-dictionary-ur-ps_*_all.deb > /dev/null 2>&1; then
  PREBUILT_ARGS="$PREBUILT_ARGS --package=zirah-dictionary-ur-ps"
fi
# --- end prebuilt ---

# Nothing changed since out/<target> was built (often because another session
# just built it while this one waited): use that image.
STAMP="$ROOT/out/$TARGET/.sources-built"
if [ "$SEALED" = no ] && [ "${ZIRAH_BUILD_FORCE:-0}" != 1 ] && [ -f "$STAMP" ] \
   && ls "$ROOT/out/$TARGET"/*.raw > /dev/null 2>&1 \
   && [ -z "$(cd "$ROOT" && find src mkosi branding packages scripts/build.sh -newer "$STAMP" -print 2>/dev/null | head -1)" ]; then
  echo "out/$TARGET already has every change: $(cat "$ROOT/out/$TARGET/BUILD-INFO" 2>/dev/null)"
  echo "Test with it (a test disk as a clone takes no space: cp -c). ZIRAH_BUILD_FORCE=1 builds anyway."
  ls -lh "$ROOT/out/$TARGET"
  exit 0
fi

# Sealed builds sign their updates with Zirah's update key: a development
# key made here the first time (never committed: *.key); its public part goes
# into the image (mkosi.extra/usr/lib/systemd/import-pubring.gpg) for
# systemd-sysupdate to check the updates with.
UPDKEY="$ROOT/mkosi/mkosi.profiles/sealed/updates-signing"
UPDPUB="$ROOT/mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/systemd/import-pubring.gpg"
if [ "$SEALED" = yes ] && [ "$RELEASE" = no ] && [ ! -f "$UPDKEY.key" ]; then
  limactl shell "$VM" -- bash -euo pipefail -c "
    h=\$(mktemp -d); chmod 700 \$h
    gpg --homedir \$h --batch --passphrase '' --quick-gen-key 'Zirah development updates (DEV ONLY) <updates@zirah.invalid>' ed25519 sign never
    gpg --homedir \$h --batch --armor --export-secret-keys > '$UPDKEY.key'
    mkdir -p \$(dirname '$UPDPUB')
    gpg --homedir \$h --batch --export > '$UPDPUB'
    chmod 600 '$UPDKEY.key'
    gpgconf --homedir \$h --kill all; rm -rf \$h
  "
fi

# Sealed builds sign the PCR 11 value their start files reach on entering the
# initrd, and only that phase, with a key of their own: the security chip
# then unlocks an installed disk for any version of Zirah signed with it, but
# only while the initrd runs, which closes that window as soon as the disk is
# open (zirah-pcr-close). A development key made here the first time
# (pcr-initrd.key, never committed; RSA 2048, which every TPM 2.0 chip takes).
# Its public part ships in the image for systemd-repart and -cryptenroll
# (mkosi.extra/usr/lib/systemd/tpm2-pcr-public-key.pem, committed). The key
# before it (pcr-signing.key) signed every phase up to "ready", so a running
# Zirah could unseal the disk's key too, a stick of the same version
# included; no disk is bound to it any more.
PCRKEY="$ROOT/mkosi/mkosi.profiles/sealed/pcr-initrd"
PCRPUB="$ROOT/mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/systemd/tpm2-pcr-public-key.pem"
# The post-quantum key (ML-DSA-65): a second signature on the updates'
# SHA256SUMS and on each add-on, beside the classical ones (docs/design.md,
# "Release builds, keys and publishing"). A development key made here the
# first time (mldsa-signing.key, never committed); its public part ships in
# the image (mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem, committed).
MLKEY="$ROOT/mkosi/mkosi.profiles/sealed/mldsa-signing"
MLPUB="$ROOT/mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem"
if [ "$SEALED" = yes ] && [ "$RELEASE" = no ]; then
  limactl shell "$VM" -- bash -euo pipefail -c "
    umask 077
    [ -f '$PCRKEY.key' ] || openssl genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:2048 -out '$PCRKEY.key'
    [ -f '$MLKEY.key' ] || openssl genpkey -quiet -algorithm ML-DSA-65 -out '$MLKEY.key'
    umask 022
    mkdir -p \$(dirname '$PCRPUB') \$(dirname '$MLPUB')
    openssl pkey -in '$PCRKEY.key' -pubout -out '$PCRPUB.new'
    if cmp -s '$PCRPUB.new' '$PCRPUB'; then rm -f '$PCRPUB.new'; else mv -f '$PCRPUB.new' '$PCRPUB'; fi
    openssl pkey -in '$MLKEY.key' -pubout -out '$MLPUB.new'
    if cmp -s '$MLPUB.new' '$MLPUB'; then rm -f '$MLPUB.new'; else mv -f '$MLPUB.new' '$MLPUB'; fi
  "
fi

# --- release ---
# The release keys, into the build VM on a tmpfs of their own, for this
# build only: unmounted when this script ends, also when the build fails.
if [ "$RELEASE" != no ]; then
  REL_VMDIR=$(fx_vm_load "$REL_KEYS")
  trap 'fx_vm_unload "$REL_VMDIR"; rm -rf "$LOCK"' EXIT
  trap 'exit 130' INT
  trap 'exit 143' TERM
  D="$REL_VMDIR"
  # mkosi signs the UKI and /usr's verity signature with the release key;
  # ExtraSearchPaths shows the key folder (read-only) inside mkosi's
  # sandboxes, where ukify reads the initrd PCR key from its ukify.conf.
  # ZIRAH_DEV=0: no dev account, no serial auto-login.
  REL_ARGS="--environment=ZIRAH_DEV=0 --environment=ZIRAH_BUILD_KIND=$REL_KIND"
  REL_ARGS="$REL_ARGS --environment=ZIRAH_UPDATE_URL=$REL_URL --environment=ZIRAH_PROJECT_URL=$REL_PROJECT"
  # The channel new computers follow (updates.conf, mkosi.finalize.chroot)
  REL_ARGS="$REL_ARGS --environment=ZIRAH_CHANNEL=$REL_CHANNEL"
  REL_ARGS="$REL_ARGS --secure-boot-key=$D/secureboot.key --secure-boot-certificate=$D/secureboot.crt"
  REL_ARGS="$REL_ARGS --verity-key=$D/secureboot.key --verity-certificate=$D/secureboot.crt --extra-search-path=$D"
elif [ "$SEALED" = yes ]; then
  # Development builds: an update address or project address given here
  # replaces the defaults (updates.conf, mkosi.postinst)
  if [ -n "${ZIRAH_UPDATE_URL:-}" ]; then
    FX_ROOT="$ROOT"
    # shellcheck source=release-lib.sh
    . "$ROOT/scripts/release-lib.sh"
    REL_ARGS="--environment=ZIRAH_UPDATE_URL=$(fx_update_base test "$ARCH")"
  fi
  [ -z "${ZIRAH_PROJECT_URL:-}" ] || REL_ARGS="$REL_ARGS --environment=ZIRAH_PROJECT_URL=$ZIRAH_PROJECT_URL"
fi
# --- end release ---

# This build has every change made in the folder before now
touch "$LOCK/sources"
limactl shell "$VM" -- sudo bash -euo pipefail -c "
  mkdir -p '$WORK/mkosi.cache' '$WORK/mkosi.output'
  rsync -a --delete --chown=root:root --exclude mkosi.cache --exclude mkosi.output --exclude mkosi.builddir --exclude src '$ROOT/mkosi/' '$WORK/'
  # Sealed builds leave out the hardware profile's 'Zirah (safe graphics)'
  # boot entry (a second UKI profile) for now: mkosi 25.3 signs each profile's
  # expected PCRs on its own, and systemd-measure refuses a profile without a
  # kernel ('Either --linux= or --current must be specified'). Only this
  # build's copy changes. To bring it back: sign the joined UKI's profiles
  # (newer mkosi, or a Zirah signing step); docs/design.md has the note.
  if [ '$SEALED' = yes ]; then
    sed -i '/^UnifiedKernelImageProfiles=safe-graphics.uki-profile/d' '$WORK/mkosi.profiles/hardware/mkosi.conf'
  fi
  # Sealed builds: the certificate of Zirah's Secure Boot key (mkosi.crt, the
  # one the UKI is signed with) in the form MokManager enrolls, DER, for
  # Install Zirah's mokutil --import and the stick's 'Enroll key from disk'.
  # Made for each build in the build's own copy, so it always matches
  # mkosi.crt; never the private key.
  SX='$WORK/mkosi.profiles/sealed/mkosi.extra'
  if [ '$RELEASE' != no ]; then
    # --- release ---
    # No development key in this build's copy (mkosi would pick up mkosi.key
    # by itself), and the release public parts in place of the development
    # ones: the MOK certificate, verity.d's, the chip's PCR key, the update
    # keyring and the ML-DSA key. The private keys stay on the tmpfs ($REL_VMDIR).
    rm -f '$WORK/mkosi.profiles/sealed/mkosi.key' '$WORK/mkosi.profiles/sealed/mkosi.crt' \
          '$WORK/mkosi.profiles/sealed/pcr-initrd.key' '$WORK/mkosi.profiles/sealed/updates-signing.key' \
          '$WORK/mkosi.profiles/sealed/mldsa-signing.key'
    mkdir -p \"\$SX/usr/share/zirah/secureboot\" \"\$SX/usr/lib/verity.d\" \"\$SX/usr/lib/systemd\" \"\$SX/usr/lib/zirah/mldsa.d\"
    install -m 644 '$REL_PUB/zirah-mok.der' \"\$SX/usr/share/zirah/secureboot/zirah-mok.der\"
    install -m 644 '$REL_PUB/zirah-secureboot.crt' \"\$SX/usr/lib/verity.d/zirah.crt\"
    install -m 644 '$REL_PUB/tpm2-pcr-public-key.pem' \"\$SX/usr/lib/systemd/tpm2-pcr-public-key.pem\"
    install -m 644 '$REL_PUB/import-pubring.gpg' \"\$SX/usr/lib/systemd/import-pubring.gpg\"
    install -m 644 '$REL_PUB/zirah-mldsa.pem' \"\$SX/usr/lib/zirah/mldsa.d/zirah.pem\"
    # The version without '(development)' and with its stage (scripts/
    # release.conf: 'Zirah 0.9 Beta'), here and in the initrd (its os-release
    # comes from mkosi.branding too), and on the console's login. ZIRAH_STAGE
    # tells programs it's a beta (the installer's first page, Updates).
    sed -i -E -e 's/^PRETTY_NAME=.*/PRETTY_NAME=\"Zirah $REL_SHOWN\"/' -e 's/^VERSION=.*/VERSION=\"$REL_SHOWN\"/' \\
              -e 's/^VERSION_ID=.*/VERSION_ID=$VERSION/' -e '/^ZIRAH_STAGE=/d' -e '/^ZIRAH_BUILT=/d' '$WORK/mkosi.branding/usr/lib/os-release'
    [ -z '$REL_STAGE' ] || echo 'ZIRAH_STAGE=$REL_STAGE' >> '$WORK/mkosi.branding/usr/lib/os-release'
    # The day shown on About. Every file in the image has one fixed time
    # (mkosi.conf, SourceDateEpoch=), so it's written down: the commit's day,
    # the same however often this version is built.
    echo 'ZIRAH_BUILT=$(cd "$ROOT" && git log -1 --format=%cs)' >> '$WORK/mkosi.branding/usr/lib/os-release'
    printf 'Zirah $REL_SHOWN \\\\n \\\\l\\n\\n' > '$WORK/mkosi.extra/etc/issue'
    # --- end release ---
  elif [ '$SEALED' = yes ]; then
    MOKDIR=\"\$SX/usr/share/zirah/secureboot\"
    mkdir -p \"\$MOKDIR\"
    openssl x509 -in '$WORK/mkosi.profiles/sealed/mkosi.crt' -outform DER -out \"\$MOKDIR/zirah-mok.der\"
    # The same certificate in /usr/lib/verity.d: systemd-sysext merges a
    # system add-on (scripts/build-addon.sh) only when its dm-verity root hash
    # is signed by it (or by a key the kernel trusts), also with Secure Boot
    # off and on computers without it.
    VERDIR='$WORK/mkosi.profiles/sealed/mkosi.extra/usr/lib/verity.d'
    mkdir -p \"\$VERDIR\"
    openssl x509 -in '$WORK/mkosi.profiles/sealed/mkosi.crt' -out \"\$VERDIR/zirah.crt\"
  fi
  # Zirah's own programs, compiled into the image by mkosi.build.chroot.
  # Compared by content, and without keeping the files' times: a copied file
  # is newer than the last compile even if it was edited just before it, so
  # ninja rebuilds what changed (and only that).
  rsync -rlpgoD --checksum --delete --chown=root:root '$ROOT/src/' '$WORK/src/'
  rsync -rlpgoD --checksum --delete --chown=root:root '$ROOT/branding/' '$WORK/branding/'
  mkdir -p '$WORK/mkosi.builddir'
  # The Chrome-type browser helpers' signing keys (src/browser-helpers): an
  # extension's id comes from its key, and a browser treats a new id as a new
  # extension (the person's incognito allowance and the helper's settings are
  # lost). So every build of an architecture uses the keys kept in
  # out/browser-helper-keys/ARCH (the ones Zirah 0.9.2 shipped), also in a
  # new or borrowed build folder. Copied only when they differ.
  if ls '$ROOT/out/browser-helper-keys/$ARCH/'*.pem > /dev/null 2>&1; then
    HK='$WORK/mkosi.builddir/debian~trixie~$ARCH/zirah/browser-helpers-keys'
    mkdir -p \"\$HK\"
    rsync -rc --chmod=D700,F600 '$ROOT/out/browser-helper-keys/$ARCH/' \"\$HK/\"
  fi
  # Zirah's own packages (packages/<name>/) are built into a small apt
  # repository inside mkosi's build sandbox (SandboxTrees=zirah.sandbox), where
  # apt sees it as an ordinary package source for every image, the initrd too.
  # (mkosi's own mkosi.packages/ folder isn't indexed reliably in mkosi 25.3.)
  # Unsigned for now; release builds will sign it (M9).
  SANDBOX='$WORK/zirah.sandbox'
  REPO=\"\$SANDBOX/etc/apt/zirah-repo\"
  mkdir -p \"\$REPO\" \"\$SANDBOX/etc/apt/sources.list.d\"
  for pkg in '$ROOT'/packages/*/; do
    dpkg-deb --root-owner-group --build \"\$pkg\" \"\$REPO/\" >/dev/null
  done
  # and those Zirah builds from their own source (out/prebuilt/, above)
  for deb in '$ROOT'/out/prebuilt/*.deb; do
    [ -f \"\$deb\" ] && cp \"\$deb\" \"\$REPO/\"
  done
  (cd \"\$REPO\" && apt-ftparchive packages . > Packages && apt-ftparchive release . > Release)
  printf 'Types: deb\nURIs: file:///etc/apt/zirah-repo\nSuites: ./\nTrusted: yes\n' > \"\$SANDBOX/etc/apt/sources.list.d/zirah.sources\"
  # Every UKI carries the door in the dark (Splash=, the BMP from branding/
  # boot-splash.py in the mkosi.sandbox tree): systemd-stub draws it the
  # moment the computer hands over (docs/design.md, \"Start-up pictures\").
  # Sealed builds: ukify signs only the initrd's PCR 11 phase, with the
  # initrd key (above), and embeds that key's public part (.pcrpkey). mkosi
  # 25.3 would sign every phase with its one key (SignExpectedPcr=, off in
  # the sealed profile); ukify reads /etc/systemd/ukify.conf, which mkosi's
  # sandbox shows from this sandbox tree. The private key is copied only into
  # this build folder's sandbox, never into an image.
  if [ '$RELEASE' != no ]; then
    # --- release ---
    # The initrd PCR key stays on the tmpfs: mkosi copies sandbox trees into
    # its workspace on the VM's disk, so only the public part goes there, and
    # ukify reads the private one from the key folder, which
    # --extra-search-path shows inside mkosi's sandboxes
    rm -rf \"\$SANDBOX/etc/zirah-pcr\"
    install -d -m 755 \"\$SANDBOX/etc/zirah-pcr\"
    install -m 644 '$REL_PUB/tpm2-pcr-public-key.pem' \"\$SANDBOX/etc/zirah-pcr/initrd.pem\"
    mkdir -p \"\$SANDBOX/etc/systemd\"
    printf '[UKI]\nSplash=/etc/zirah/boot-splash.bmp\nPCRBanks=sha256\nPCRPKey=/etc/zirah-pcr/initrd.pem\n\n[PCRSignature:initrd]\nPCRPrivateKey=$REL_VMDIR/pcr-initrd.key\nPCRPublicKey=/etc/zirah-pcr/initrd.pem\nPhases=enter-initrd\n' > \"\$SANDBOX/etc/systemd/ukify.conf\"
    # --- end release ---
  elif [ '$SEALED' = yes ]; then
    install -d -m 700 \"\$SANDBOX/etc/zirah-pcr\"
    install -m 600 '$PCRKEY.key' \"\$SANDBOX/etc/zirah-pcr/initrd.key\"
    install -m 644 '$PCRPUB' \"\$SANDBOX/etc/zirah-pcr/initrd.pem\"
    mkdir -p \"\$SANDBOX/etc/systemd\"
    printf '[UKI]\nSplash=/etc/zirah/boot-splash.bmp\nPCRBanks=sha256\nPCRPKey=/etc/zirah-pcr/initrd.pem\n\n[PCRSignature:initrd]\nPCRPrivateKey=/etc/zirah-pcr/initrd.key\nPCRPublicKey=/etc/zirah-pcr/initrd.pem\nPhases=enter-initrd\n' > \"\$SANDBOX/etc/systemd/ukify.conf\"
  else
    rm -rf \"\$SANDBOX/etc/zirah-pcr\"
    mkdir -p \"\$SANDBOX/etc/systemd\"
    printf '[UKI]\nSplash=/etc/zirah/boot-splash.bmp\n' > \"\$SANDBOX/etc/systemd/ukify.conf\"
  fi
  cd '$WORK'
  # Sealed builds: mkosi only replaces this version's files, so the output
  # folder would keep every version (2.5 GB each); their update files are in
  # out/ already
  [ '$SEALED' = yes ] && rm -f mkosi.output/zirah_*
  mkosi --architecture='$ARCH' $PROFILE_ARG $VERSION_ARG $REL_ARGS $PREBUILT_ARGS -f build
"

if [ "$SEALED" = yes ]; then
  # A sealed image is the ESP and /usr with its verity partitions, already at
  # their final sizes; the data partition is made when it first starts.
  limactl shell "$VM" -- sudo bash -euo pipefail -c "
    for img in '$WORK/mkosi.output'/*.raw; do
      [ -f \"\$img\" ] && [ ! -L \"\$img\" ] || continue
      case \"\$img\" in *.usr-*) continue ;; esac   # the partition files split out
      sfdisk -l \"\$img\" | sed -n '/^Device/,\$p'
    done
  "
  # --- release ---
  # Before anything leaves the build folder: is it signed with the release
  # keys only, built as a release, with no development parts and no copy of
  # a private key? (scripts/release-check.sh; it fails the build otherwise)
  if [ "$RELEASE" != no ]; then
    limactl shell "$VM" -- sudo bash "$ROOT/scripts/release-check.sh" "$WORK/mkosi.output" "$VERSION" "$ARCH" \
      "$REL_PUB" "$REL_VMDIR" "$REL_URL" "$REL_PROJECT" "$REL_KIND" "$ROOT/mkosi/mkosi.profiles/sealed" \
      "$REL_STAGE" "$REL_CHANNEL" "Zirah $REL_SHOWN"
  fi
  # --- end release ---
else
# Make the system partition tight. mkosi sizes it with about 50% empty room;
# instead its file system is shrunk to what it holds plus SPARE_MB, and the
# partition and the image are cut to match. On first boot the partition grows
# to fill the stick or disk it was written to (mkosi.extra/usr/lib/repart.d,
# systemd-repart), and the file system with it (systemd-growfs).
# What it holds is counted from the file system's own used blocks, not asked
# of resize2fs -M: with flex_bg its estimate leaves out the groups between the
# last one the inodes need and the end of that flex group (up to 16 groups,
# 2 GB, too much), and on 2 January 2027 (137,300 inodes: 17 groups, 15 left
# out) it was the whole file system, the resize to it plus SPARE_MB asked for
# more than the partition and the build stopped. -f lets resize2fs go below
# its estimate; it still refuses if the files don't fit, and then the file
# system keeps its size.
SPARE_MB=300
limactl shell "$VM" -- sudo bash -euo pipefail -c "
  for img in '$WORK/mkosi.output'/*.raw; do
    [ -f \"\$img\" ] && [ ! -L \"\$img\" ] || continue
    # The system partition is the last one
    read -r nr start sectors <<< \"\$(partx -g -o NR,START,SECTORS \"\$img\" | tail -1)\"
    loop=\$(losetup --show -f -o \$((start * 512)) --sizelimit \$((sectors * 512)) \"\$img\")
    e2fsck -fy \"\$loop\" > /dev/null || [ \$? -le 1 ]
    sb() { dumpe2fs -h \"\$loop\" 2> /dev/null | awk -F: -v k=\"\$1\" '\$1 == k { print \$2 + 0 }'; }
    bs=\$(sb 'Block size')
    # its size now, in whole MiB (it ends where the partition ends, or before)
    now() { echo \$(( (bs * \$(sb 'Block count') + 1048575) / 1048576 )); }
    mib=\$(( (bs * (\$(sb 'Block count') - \$(sb 'Free blocks')) + $SPARE_MB * 1048576 + 1048575) / 1048576 ))
    if [ \$mib -lt \$(now) ]; then
      if ! resize2fs -f \"\$loop\" \${mib}M > /dev/null 2>&1; then
        echo \"The system partition couldn't be shrunk to \$mib MiB; it keeps its size\" >&2
        e2fsck -fy \"\$loop\" > /dev/null || [ \$? -le 1 ]
        mib=\$(now)
      fi
    else
      mib=\$(now)
    fi
    e2fsck -fy \"\$loop\" > /dev/null || [ \$? -le 1 ]
    losetup -d \"\$loop\"
    # The partition table, written again for the shorter image (it ends
    # 1 MiB after the partition, room for the backup table): the same IDs,
    # types, names and flags, the system partition's new size
    table=\$(sfdisk -d \"\$img\" | grep -v '^last-lba:' | sed -E \"/^[^ ]*\$nr :/ s/size= *[0-9]+/size=\$((mib * 2048))/\")
    truncate -s \$(( (start + mib * 2048) * 512 + 1048576 )) \"\$img\"
    echo \"\$table\" | sfdisk --quiet --no-reread --no-tell-kernel \"\$img\" > /dev/null 2>&1
    sfdisk --verify \"\$img\" > /dev/null
    echo \"System partition: \$mib MiB (its files and $SPARE_MB MiB spare); the image is \$(du -h --apparent-size \"\$img\" | cut -f1)\"
  done
"
fi

mkdir -p "$ROOT/out/$OUTT"
if [ "$SEALED" = yes ]; then
  # --- release ---
  US_ENV="ZIRAH_MKOSI_OUTPUT='$WORK/mkosi.output'"
  [ "$RELEASE" = no ] || US_ENV="$US_ENV ZIRAH_UPDATES_KEY='$REL_VMDIR/updates-signing.asc' ZIRAH_MLDSA_KEY='$REL_VMDIR/mldsa.key' ZIRAH_GNUPG_TMP='$REL_VMDIR'"
  # --- end release ---
  # Sealed images are kept per version (an older one to start from, newer
  # ones to update to); the same version is replaced. The partition files
  # mkosi split out (zirah_<version>.usr-*.raw) become the update files.
  limactl shell "$VM" -- sudo bash -euo pipefail -c "
    img=\$(ls -t '$WORK/mkosi.output'/zirah_*.raw | grep -v '\\.usr-' | head -1)
    rm -f '$ROOT/out/$OUTT/'\$(basename \$img)
    cp --sparse=always \$img '$ROOT/out/$OUTT/'
    env $US_ENV '$ROOT/scripts/update-set.sh' make '$OUTT' \$(basename \$img .raw | sed 's/^zirah_//')
    # The whole image is kept in out/ only (the VM's disk is small). The
    # partition files and the UKI stay until the next sealed build, so
    # update-set.sh make can be run again (with --security or --note).
    rm -f \$img
  "
  # System add-ons for this version, built against its /usr and added to its
  # update set (scripts/build-addon.sh; the lock stays with this build)
  for addon in ${ZIRAH_ADDONS:-}; do
    v=$(basename "$(ls -t "$ROOT/out/$OUTT"/zirah_*.raw | head -1)" .raw); v=${v#zirah_}
    # (an add-on that fails doesn't take the image with it: it's built
    # again on its own, scripts/build-addon.sh TARGET NAME VERSION)
    ZIRAH_BUILD_LOCK_HELD=1 ZIRAH_RELEASE_VMDIR="$REL_VMDIR" "$ROOT/scripts/build-addon.sh" "$OUTT" "$addon" "$v" \
      || echo "The add-on $addon for $v didn't build (see above); the image is fine" >&2
  done
else
rm -f "$ROOT/out/$TARGET"/*.raw
# The image is kept in out/ only: the VM's copy goes once it's copied (the
# VM's disk is small, and mkosi -f makes the image anew each build anyway).
limactl shell "$VM" -- sudo bash -euo pipefail -c "
  for img in '$WORK/mkosi.output'/*.raw; do
    [ -f \"\$img\" ] && [ ! -L \"\$img\" ] || continue
    cp --sparse=always \"\$img\" '$ROOT/out/$TARGET/'
    rm -f \"\$img\"
  done
"
fi
# What the image has, for the next build and for whoever tests with it
mv "$LOCK/sources" "$STAMP"
echo "built $(date '+%b %d %H:%M') by ${ZIRAH_BUILD_BY:-unknown}, with every change made before $(stat -f '%Sm' -t '%H:%M' "$STAMP")" > "$ROOT/out/$OUTT/BUILD-INFO"
# --- release ---
# What it is: release or development, its keys, and the source it came from
git_state=$(cd "$ROOT" && git rev-parse --short=12 HEAD 2>/dev/null || echo unknown)
if [ -z "$(cd "$ROOT" && git status --porcelain 2>/dev/null | head -n 1)" ]; then git_dirty=no; else git_dirty=yes; fi
{
  if [ "$RELEASE" != no ]; then
    echo "kind: $REL_KIND ($(cat "$REL_KEYS/KIND") keys)"
    echo "keys: Secure Boot $(fx_fpr "$REL_KEYS/FINGERPRINTS" SECUREBOOT_SHA256), chip PCR $(fx_fpr "$REL_KEYS/FINGERPRINTS" PCR_SHA256), updates GPG $(fx_fpr "$REL_KEYS/FINGERPRINTS" GPG_FPR), ML-DSA $(fx_fpr "$REL_KEYS/FINGERPRINTS" MLDSA_SHA256)"
    echo "updates from: $(fx_channel_url "$REL_URL" "$REL_CHANNEL")"
    echo "name: Zirah $REL_SHOWN, follows the $REL_CHANNEL channel (scripts/release.conf)"
    echo "project address (SBAT): $REL_PROJECT"
  elif [ "$SEALED" = yes ]; then
    echo "kind: development (development keys, made on first use, in mkosi/mkosi.profiles/sealed/)"
  else
    echo "kind: development"
  fi
  echo "source: commit $git_state, uncommitted changes: $git_dirty"
  [ -z "$X86_COMPILE" ] || echo "x86-64 code compiled: $X86_COMPILE"
  [ -z "$X86_RUNNER" ] || echo "x86-64 programs of the build ran under: $X86_RUNNER"
} >> "$ROOT/out/$OUTT/BUILD-INFO"
if [ "$RELEASE" != no ]; then
  # The same for scripts/publish.sh, with the update set
  v=$(basename "$(ls -t "$ROOT/out/$OUTT"/zirah_*.raw | head -1)" .raw); v=${v#zirah_}
  {
    echo "KIND=$REL_KIND"
    echo "TARGET=$TARGET"
    echo "ARCH=$ARCH"
    echo "VERSION=$v"
    echo "NAME=Zirah $REL_SHOWN"
    echo "STAGE=$REL_STAGE"
    echo "CHANNEL=$REL_CHANNEL"
    echo "BASEURL=$REL_URL"
    echo "PROJECT=$REL_PROJECT"
    grep -E '^(KIND|SECUREBOOT_SHA256|PCR_SHA256|GPG_FPR|MLDSA_SHA256)=' "$REL_KEYS/FINGERPRINTS" | sed 's/^KIND=/KEYS=/'
    echo "COMMIT=$git_state"
    echo "DIRTY=$git_dirty"
    echo "BUILT=$(date -u +%Y-%m-%dT%H:%MZ)"
  } > "$ROOT/out/$OUTT/updates/$v/.release-info"
fi
# --- end release ---
ls -lh "$ROOT/out/$OUTT"
