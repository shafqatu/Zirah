#!/usr/bin/env bash
# The release check's checks of what an image holds, on a development build,
# before anything is signed with the release keys (scripts/release.sh; docs/
# design.md, "One command for a release"). On 25 Dec 2026 the first signed
# 0.9.8 build failed its check (llama.cpp and whisper.cpp weren't hardened)
# and had to be built again; a development build of the same commit shows
# that in a quarter of an hour, with no key image.
#
#   scripts/release-precheck.sh [--as-built] TARGET VERSION
#       TARGET: a development sealed build in out/TARGET/ (arm64-sealed-hardware,
#       x86-64-sealed, …) of VERSION. Runs scripts/release-audit against
#       scripts/release-baseline/ARCH (Zirah's own programs hardened, nothing
#       more exposed than in the last release) and checks that every
#       language Zirah is translated into can be chosen, as
#       scripts/release-check.sh does; its checks of keys, names and the update
#       address need the release build itself.
#       The audit is built first (cargo, offline, a compile: through
#       out/vm-slot.sh when it's there, so it waits for a slot). --as-built: the
#       audit as last built in the VM, no compile (a rehearsal, while an image
#       build holds the slots); it says which build it used.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VM=ferrix-build
if [ "${1:-}" = --in-vm ]; then
    shift
    USR=$1 ARCH=$2 BUILD=${3:-build}
    export LC_ALL=C
    [ "$(id -u)" = 0 ] || { echo "--in-vm runs as root" >&2; exit 1; }
    T=$(mktemp -d /run/zirah-precheck.XXXXXX)
    trap 'mountpoint -q "$T/usr" && umount "$T/usr"; rm -rf "$T"' EXIT
    mkdir -p "$T/usr"
    mount -o ro,loop -t erofs "$USR" "$T/usr"
    U="$T/usr" fail=0
    bad() { echo "  PRECHECK FAILED: $*" >&2; fail=1; }
    ok() { echo "  ok: $*"; }
    # As scripts/release-check.sh: every translated language can be chosen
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
    elif [ -n "$missing" ]; then bad "translated, but can't be chosen:$missing"
    else ok "all $n languages Zirah speaks can be chosen"; fi
    # As scripts/release-check.sh: the audit, built offline as the VM user
    AUDIT=/var/tmp/zirah-release-audit-target/release/release-audit
    if [ "$BUILD" = as-built ]; then
        [ -x "$AUDIT" ] || { echo "No audit built yet in the VM ($AUDIT): run without --as-built" >&2; exit 1; }
        echo "  (the audit as built $(date -r "$AUDIT" '+%d %b %H:%M'), not built again: --as-built)"
    fi
    if [ "$BUILD" = as-built ] || (cd / && runuser -u "${SUDO_USER:-root}" -- env CARGO_HOME=/var/tmp/zirah-cargo-home \
        cargo build --release --offline --quiet --manifest-path "$ROOT/scripts/release-audit/Cargo.toml" \
        --target-dir /var/tmp/zirah-release-audit-target); then
        "$AUDIT" check "$U" --baseline "$ROOT/scripts/release-baseline/$ARCH" || fail=1
    else
        bad "scripts/release-audit doesn't build"
    fi
    [ "$fail" = 0 ] && echo "Precheck passed." || { echo "Precheck FAILED (above)." >&2; exit 1; }
    exit 0
fi
BUILD=build
[ "${1:-}" = --as-built ] && { BUILD=as-built; shift; }
TARGET=${1:?TARGET}; V=${2:?VERSION}
case "$TARGET" in *-release*) echo "A development build: the release build checks itself" >&2; exit 1 ;; *-sealed*) ;; *) echo "A sealed target" >&2; exit 1 ;; esac
ARCH=${TARGET%%-sealed*}
shopt -s nullglob
usr=("$ROOT/out/$TARGET/updates/$V/zirah_$V.usr-$ARCH".*.raw)
shopt -u nullglob
[ ${#usr[@]} = 1 ] || { echo "No /usr of $V in out/$TARGET/updates/$V/ (scripts/build.sh $ARCH … $V first)" >&2; exit 1; }
echo "Precheck of $TARGET $V (${usr[0]#"$ROOT"/}):"
SLOT="$(dirname "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)")/out/vm-slot.sh"
if [ "$BUILD" = build ] && [ -x "$SLOT" ]; then
    # the audit's build is a compile: in a slot (the main checkout's out/vm-slot.sh waits for one)
    cd "$ROOT" && exec "$SLOT" sudo bash "$ROOT/scripts/release-precheck.sh" --in-vm "${usr[0]}" "$ARCH" build
fi
limactl shell "$VM" -- sudo bash "$ROOT/scripts/release-precheck.sh" --in-vm "${usr[0]}" "$ARCH" "$BUILD" < /dev/null
