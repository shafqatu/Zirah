#!/usr/bin/env bash
# Every system add-on (all but "test") for one version of a sealed target,
# the most needed first, then into the version's channel when none failed
# (docs/design.md, "Add-ons built only when their inputs change"). An add-on
# whose inputs are the same as the last release's in that channel isn't
# built again: scripts/build-addon.sh carries it over (its .json names the
# earlier files) and says so in its log.
#
#   scripts/release-addons.sh TARGET VERSION [CHANNEL] [--all] [--no-publish] [--only=NAME,…]
#
#   TARGET        a sealed target: ARCH-sealed-hardware-release (release
#                 keys; the key image mounted), ARCH-sealed-hardware-release-test,
#                 or a development one such as arm64-sealed-hardware
#                 (development keys, channels in out/TARGET/updates/)
#   CHANNEL       beta (the default) or stable: where the last release is
#                 looked for, and where this version goes
#   --all         build every add-on, whatever its inputs (a full build)
#   --no-publish  build only
#   --only=NAME,… only these add-ons (tests; then nothing is published)
#   ZIRAH_ADDON_REUSE=<folder>  compare with the last release in that folder
#                 instead of CHANNEL's (it is still published to CHANNEL)
#
# Each add-on's log is out/release-addons/TARGET-VERSION/NAME.log, and
# summary.txt there says what each did and how long it took. Add-ons already
# in the update set stay as they are: after a failure, run it again.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
usage() { sed -n '2,25p' "$0" >&2; exit 1; }
TARGET="" VERSION="" CHANNEL=beta ALL=no PUBLISH=yes ONLY=""
for a in "$@"; do
    case "$a" in
        --all) ALL=yes ;;
        --no-publish) PUBLISH=no ;;
        --only=*) ONLY=" $(echo "${a#--only=}" | tr ',' ' ') "; PUBLISH=no ;;
        -*) usage ;;
        *) if [ -z "$TARGET" ]; then TARGET=$a; elif [ -z "$VERSION" ]; then VERSION=$a; else CHANNEL=$a; fi ;;
    esac
done
[ -n "$TARGET" ] && [ -n "$VERSION" ] || usage
[[ "$VERSION" =~ ^[0-9]+(\.[0-9]+)*$ ]] || { echo "Version: digits and dots, like 0.9.9" >&2; exit 1; }
case "$CHANNEL" in stable|beta) ;; *) echo "Channel: stable or beta" >&2; exit 1 ;; esac
case "$TARGET" in
    *-sealed*) ;;
    *) echo "TARGET: a sealed target, like x86-64-sealed-hardware-release" >&2; exit 1 ;;
esac
ARCH=${TARGET%%-sealed*}
UPD="out/$TARGET/updates/$VERSION"
[ -d "$UPD" ] || { echo "No update set $UPD (scripts/build.sh first)" >&2; exit 1; }
export ZIRAH_BUILD_BY="${ZIRAH_BUILD_BY:-release-addons}"
case "$TARGET" in
    *-release-test) PUB=(scripts/publish.sh --test add "${TARGET%-release-test}" "$VERSION" "$CHANNEL"); CH="out/publish-test/$ARCH/$CHANNEL" ;;
    *-release) PUB=(scripts/publish.sh add "${TARGET%-release}" "$VERSION" "$CHANNEL"); CH="out/publish/$ARCH/$CHANNEL" ;;
    *) PUB=(limactl shell ferrix-build -- sudo "$ROOT/scripts/update-set.sh" publish "$TARGET" "$VERSION" "$CHANNEL"); CH="out/$TARGET/updates/$CHANNEL" ;;
esac
if [ "$ALL" = yes ]; then
    export ZIRAH_ADDON_REUSE=0
else
    # (ZIRAH_ADDON_REUSE=<folder>: the last release is in another folder)
    export ZIRAH_ADDON_REUSE="${ZIRAH_ADDON_REUSE:-$ROOT/$CH}"
fi
L="out/release-addons/$TARGET-$VERSION"
mkdir -p "$L"
S="$L/summary.txt"

# The most needed first, the long one last
FIRST="viruscheck nvidia-open nvidia vm office aac fonts-cjk mozc orca speech tailscale"
LAST="ai-pictures"
names=()
for n in $FIRST; do names+=("$n"); done
for d in mkosi/addons/*/addon.conf; do
    n=$(basename "$(dirname "$d")")
    case " test $FIRST $LAST " in *" $n "*) continue ;; esac
    case "$n" in lang-*|dict-*) ;; *) names+=("$n") ;; esac
done
for d in mkosi/addons/lang-*/addon.conf mkosi/addons/dict-*/addon.conf; do
    [ -f "$d" ] && names+=("$(basename "$(dirname "$d")")")
done
names+=("$LAST")

echo "Add-ons for $TARGET $VERSION, $(date '+%Y-%m-%d %H:%M'): $([ "$ALL" = yes ] && echo "all built (--all)" || echo "built when their inputs changed since the last release in ${ZIRAH_ADDON_REUSE#"$ROOT"/}")" | tee "$S"
built=0 carried=0 failed=0 kept=0 start=$(date +%s)
for n in "${names[@]}"; do
    [ -f "mkosi/addons/$n/addon.conf" ] || continue
    [ -z "$ONLY" ] || case "$ONLY" in *" $n "*) ;; *) continue ;; esac
    grep -Eq "^ARCHES=.*(^|[\" ])$ARCH([\" ]|$)" "mkosi/addons/$n/addon.conf" || continue
    if [ -f "$UPD/addon-${n}_$VERSION.json" ]; then
        kept=$((kept + 1)); echo "$n: already there" | tee -a "$S"; continue
    fi
    s=$(date +%s)
    if scripts/build-addon.sh "$TARGET" "$n" "$VERSION" > "$L/$n.log" 2>&1 < /dev/null; then
        if grep -q "carried over without building" "$L/$n.log"; then
            r=carried; carried=$((carried + 1))
        else
            r=built; built=$((built + 1))
        fi
    else
        r=FAILED; failed=$((failed + 1))
    fi
    t=$(( $(date +%s) - s ))
    # (a time that includes waiting for another session's build says so)
    w=""; grep -q '^Waiting for the' "$L/$n.log" 2> /dev/null && w="(with a wait for another build) "
    printf '%s: %s in %dm%02ds %s%s\n' "$n" "$r" $((t / 60)) $((t % 60)) "$w" "$(grep -m1 '^Inputs of .* changed since' "$L/$n.log" 2> /dev/null | sed 's/^Inputs of [^ ]* //; s/:$//')" | tee -a "$S"
done
t=$(( $(date +%s) - start ))
echo "$built built, $carried carried over, $failed failed, $kept already there, in $((t / 60)) min" | tee -a "$S"
[ "$failed" -eq 0 ] || { echo "Not published: $failed failed (their logs are in $L/)" | tee -a "$S"; exit 1; }
[ "$PUBLISH" = yes ] || exit 0
if "${PUB[@]}" > "$L/publish.log" 2>&1 < /dev/null; then
    echo "Into $CH: ${PUB[*]} (log: $L/publish.log)" | tee -a "$S"
else
    echo "${PUB[*]} failed: $L/publish.log" | tee -a "$S"; exit 1
fi
