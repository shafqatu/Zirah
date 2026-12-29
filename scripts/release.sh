#!/usr/bin/env bash
# One command for a release (docs/design.md, "One command for a release"):
# every step from the signed builds to the public check, in order, side by
# side where they can be, stopping only when a check fails. Run it again
# after a stop: it picks up after the last step that finished.
#
#   scripts/release.sh VERSION [options]        (make release VERSION=…)
#
# The steps (out/release-run/VERSION/steps.log says when each began and ended;
# each one's output is in logs/STEP.log there):
#   space         room on the Mac and in the build VM for the whole run
#   preflight     tools, the key image, the commit, the notes, release.conf,
#                 the keys a build here needs that git doesn't hold
#   seed          the last release's update channels in out/publish/ (APFS
#                 copies of --prev-publish), checked against what GitHub serves
#   prepare-ARCH  the computer the update test starts from: the last release's
#                 image set up through the Welcome, with files and an add-on
#                 (scripts/release-test.py prepare; QEMU, while the builds run)
#   precheck-ARCH the release check's checks of what the image holds, on a
#                 development build of the same commit, before anything is
#                 signed (scripts/release-precheck.sh; arm64 by default)
#   build-ARCH    the signed build (scripts/build.sh ARCH sealed,hardware V --release)
#   upload-base-ARCH  its big files to the channel's GitHub release, unseen
#                 (no list names them yet)
#   iso-ARCH      from 0.9.12: the .iso made from the build (scripts/iso-pack.py,
#                 in the VM), the very file the tests start from
#   fresh-ARCH    the stick image (the .iso from 0.9.12) installed on a blank
#                 disk, the Welcome, the checks (QEMU, as soon as the build is there)
#   dvd-ARCH      from 0.9.12: the same with the .iso as the machine's DVD
#   addons-ARCH   the add-ons (scripts/release-addons.sh: built when their
#                 inputs changed, else carried over)
#   publish-add-ARCH  the version into out/publish/ARCH/CHANNEL (signed)
#   upload-addons-ARCH  the add-ons' new files, unseen
#   update-ARCH   the prepared computer updates itself from the new channel
#                 (served here), restarts into it, and is checked
#   images        the stick images packed and signed (publish.sh image)
#   upload-images the draft release vVERSION with them
#   mirror        the same files onto the download mirror (scripts/publish.sh
#                 mirror; scripts/release.conf's Mirror=): if it fails, a
#                 warning, unless a file is there only (an .iso of 2 GiB or more)
#   gate          every test passed, and your OK: a prompt, or --yes-publish
#   channels      the new lists go up: from then on computers see VERSION
#   go-public     vVERSION public, as Latest
#   public-check  everything as anyone gets it, without a login (and the
#                 mirror's SHA256SUMS: scripts/publish.sh mirror-check)
# The build VM does one thing at a time (image and add-on builds share a
# lock): arm64's build and add-ons, then x86-64's; arm64's tests and uploads
# go on beside x86-64's build. At most two QEMU machines (out/qemu-queue.txt
# in the main checkout: this run books its slots and waits its turn).
#
# Options:
#   --test               development keys, the build's own channel
#                        (out/TARGET/updates/CHANNEL/, served here), and a folder
#                        standing in for GitHub (out/release-run/VERSION-test/
#                        github/): no key image, nothing goes anywhere
#   --arches "A B"       arm64 x86-64 (default both)
#   --yes-publish        your OK to publish once every test passed (else asked)
#   --prev VERSION       the last release (default: the newest vX tag before VERSION)
#   --prev-publish DIR   its out/publish/ (default: the main checkout's
#                        out/release-<prev without dots>/out/publish)
#   --from-image A=RAW   the image the update test starts from (default: the
#                        last release's out/…/A-sealed-hardware-release/zirah_PREV.raw;
#                        --test: none, so no update test unless given)
#   --use-build A=DIR    take a build already made (DIR, e.g. another worktree's
#                        out/arm64-sealed-hardware-release) instead of building
#   --precheck "A …"     arches checked on a development build first (default
#                        arm64; "" none); --test checks its own build
#   --addons "N …"       only these add-ons (tests; --test's default: dict-deu), or none
#   --known-failed UNIT  a failed unit the tests note but don't fail on (repeat)
#   --notes FILE         the release notes (default: out/release-run/VERSION/notes.md)
#   --skip "STEP …"      leave steps out (--test only for tests: a real release
#                        isn't published without every test)
#   --port N             where the channel is served for the tests (8441)
#   --status             what's done and what runs, then stop
# Environment: ZIRAH_UPDATE_URL (https://updates.zirah.org/{arch}-{channel}),
# ZIRAH_PROJECT_URL (https://github.com/shafqatu/Zirah), ZIRAH_RELEASE_SPACE_GB
# (the room the run needs on the Mac, instead of the estimate).
#
# Never done here: opening the key image (scripts/release-keys.sh mount, by
# you), and taking an older release down (the end says which; ask first).
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
MAIN="$(dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
VM=ferrix-build
PY=python3

usage() { sed -n '2,73p' "$0" >&2; exit 2; }
V="" MODE=release ARCHES="arm64 x86-64" YES=no PREV="" PREV_PUB="" PRECHECK=unset ADDONS=unset
NOTES="" SKIP="" PORT=8441 STATUS=no KNOWN=() FROM_IMAGES=() USE_BUILDS=()
while [ $# -gt 0 ]; do
    case "$1" in
        --test) MODE=test ;;
        --arches) ARCHES=$2; shift ;;
        --yes-publish) YES=yes ;;
        --prev) PREV=$2; shift ;;
        --prev-publish) PREV_PUB=$2; shift ;;
        --from-image) FROM_IMAGES+=("$2"); shift ;;
        --use-build) USE_BUILDS+=("$2"); shift ;;
        --precheck) PRECHECK=$2; shift ;;
        --addons) ADDONS=$2; shift ;;
        --known-failed) KNOWN+=(--known-failed "$2"); shift ;;
        --notes) NOTES=$2; shift ;;
        --skip) SKIP=" $2 "; shift ;;
        --port) PORT=$2; shift ;;
        --status) STATUS=yes ;;
        -h|--help) usage ;;
        -*) echo "Unknown option $1" >&2; usage ;;
        *) [ -z "$V" ] && V=$1 || usage ;;
    esac
    shift
done
[ -n "$V" ] || usage
[[ "$V" =~ ^[0-9]+(\.[0-9]+)*$ ]] || { echo "VERSION: digits and dots, like 0.9.9" >&2; exit 2; }
for a in $ARCHES; do case "$a" in arm64|x86-64) ;; *) echo "--arches: arm64 and/or x86-64" >&2; exit 2 ;; esac; done
# arm64 first: its build is short, and its tests run beside x86-64's build
_order=""
for a in arm64 x86-64; do case " $ARCHES " in *" $a "*) _order="$_order$a " ;; esac; done
ARCHES=$_order
[[ "$PORT" =~ ^[0-9]+$ ]] || { echo "--port: a number" >&2; exit 2; }

RUN="$ROOT/out/release-run/$V$([ "$MODE" = test ] && echo -test)"
mkdir -p "$RUN/done" "$RUN/logs" "$RUN/tests" "$RUN/state"
[ -n "$NOTES" ] || NOTES="$RUN/notes.md"
# The default in a variable of its own: inside ${…:-…}, bash ends the word at
# the first '}', so {arch}-{channel} came out as {arch-{channel}} (26 Dec).
UPDATE_URL_DEFAULT='https://updates.zirah.org/{arch}-{channel}'
UPDATE_URL=${ZIRAH_UPDATE_URL:-$UPDATE_URL_DEFAULT}
PROJECT_URL=${ZIRAH_PROJECT_URL:-https://github.com/shafqatu/Zirah}
REPO=${PROJECT_URL#https://github.com/}
export ZIRAH_REPO=$REPO
if [ "$MODE" = test ]; then
    export ZIRAH_FAKE_GITHUB="$RUN/github"
    CHANNEL=$(sed -n 's/^Channel=//p' mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/zirah/updates.conf)
    [ "$PRECHECK" = unset ] && PRECHECK=""
    [ "$ADDONS" = unset ] && ADDONS="dict-deu"
else
    CHANNEL=$(sed -n 's/^Channel=//p' scripts/release.conf)
    [ "$PRECHECK" = unset ] && PRECHECK="arm64"
    [ "$ADDONS" = unset ] && ADDONS=""
fi
CHANNEL=${CHANNEL:-stable}
export ZIRAH_BUILD_BY="release-$V$([ "$MODE" = test ] && echo -test)"

target() {   # ARCH -> the target folder in out/
    if [ "$MODE" = test ]; then echo "$1-sealed"; else echo "$1-sealed-hardware-release"; fi
}
plain_target() { local t; t=$(target "$1"); echo "${t%-release}"; }
channel_dir() {   # ARCH -> the channel folder this run fills
    if [ "$MODE" = test ]; then echo "$ROOT/out/$(target "$1")/updates/$CHANNEL"; else echo "$ROOT/out/publish/$1/$CHANNEL"; fi
}
images_dir() { if [ "$MODE" = test ]; then echo "$RUN/images/v$V"; else echo "$ROOT/out/publish/images/v$V"; fi; }
gh_tag() { echo "$1-$CHANNEL"; }

# ------------------------------------------------------------------ the log
log() { local l; l="$(date '+%d %b %H:%M:%S') $*"; echo "$l"; echo "$l" >> "$RUN/steps.log"; }
stop_run() { [ -f "$RUN/STOP" ] || echo "$*" > "$RUN/STOP"; log "STOPPING: $*"; }
stopped() { [ -f "$RUN/STOP" ]; }
dur() { local s=$1; printf '%dh%02dm' $((s / 3600)) $((s % 3600 / 60)); }
skipped() { case "$SKIP" in *" $1 "*) return 0 ;; esac; return 1; }

# step NAME FUNCTION ARGS…: once; its output in logs/NAME.log
step() {
    local n=$1; shift
    if [ -f "$RUN/done/$n" ]; then log "$n: done before ($(cat "$RUN/done/$n"))"; return 0; fi
    if skipped "$n"; then echo "skipped (--skip)" > "$RUN/done/$n"; log "$n: SKIPPED (--skip)"; return 0; fi
    stopped && return 1
    local s; s=$(date +%s)
    echo "$$ $(date '+%H:%M')" > "$RUN/state/$n"
    log "$n: started"
    if ( "$@" ) > "$RUN/logs/$n.log" 2>&1 < /dev/null; then
        echo "$(date '+%d %b %H:%M'), took $(dur $(( $(date +%s) - s )))" > "$RUN/done/$n"
        rm -f "$RUN/state/$n"
        log "$n: done in $(dur $(( $(date +%s) - s )))"
        return 0
    fi
    rm -f "$RUN/state/$n"
    log "$n: FAILED after $(dur $(( $(date +%s) - s ))) (log: ${RUN#"$ROOT"/}/logs/$n.log)"
    tail -n 12 "$RUN/logs/$n.log" | sed 's/^/        /' | tee -a "$RUN/steps.log"
    stop_run "$n failed"
    return 1
}
# wait_for STEP…: until each is done (or skipped); no when the run stops
wait_for() {
    local n
    for n in "$@"; do
        until [ -f "$RUN/done/$n" ]; do
            stopped && return 1
            sleep 20
        done
    done
}
is_done() { [ -f "$RUN/done/$1" ]; }

# ------------------------------------------------------------------ room
mac_free_gb() { df -g "$ROOT" | awk 'NR == 2 { print $4 }'; }
vm_free_gb() { limactl shell "$VM" -- df -BG --output=avail /var/tmp < /dev/null 2> /dev/null | tail -1 | tr -dc 0-9; }
# guard: before each heavy step, the floors (the Mac 12 GB, the VM 5 GB)
floors() {
    local m v
    m=$(mac_free_gb); [ "${m:-0}" -ge 12 ] || { echo "The Mac has ${m} GB free, under 12 GB: stopped before $1" >&2; return 1; }
    v=$(vm_free_gb); [ "${v:-0}" -ge 5 ] || { echo "The build VM has ${v} GB free, under 5 GB: stopped before $1" >&2; return 1; }
}

do_space() {
    # What a run takes (0.9.8's sizes): a signed build 8 GB (test 6), add-ons
    # and the channel 3 GB a chip (test 2: the VM copies it), images 2 GB a chip,
    # two test machines at once 5 GB each (their disks go after a pass); the
    # VM: 8 GB a build. A precheck 16 GB on the Mac: its development build
    # stays in the VM, whose disk file grew by that much (0.9.9, 26 Dec).
    # Then the floors on top: the Mac 12 GB, the VM 5 GB.
    local need=0 vmneed=5 a n
    for a in $ARCHES; do
        if ! is_done "build-$a" && ! use_build_dir "$a" > /dev/null; then
            need=$((need + $([ "$MODE" = test ] && echo 6 || echo 8))); vmneed=$((vmneed + 8))
        fi
        case " $PRECHECK " in *" $a "*) is_done "precheck-$a" || { need=$((need + 16)); vmneed=$((vmneed + 8)); } ;; esac
        is_done "publish-add-$a" || need=$((need + $([ "$MODE" = test ] && echo 2 || echo 3)))
    done
    n=$(echo $ARCHES | wc -w)
    is_done images || need=$((need + 2 * n))
    # from 0.9.12: each chip's .iso for the tests, and again in images/ (2-3 GB each)
    with_iso && { is_done images || need=$((need + 5 * n)); }
    # test machines still to run, two at once at most, 5 GB each
    local t=0
    for a in $ARCHES; do
        is_done "fresh-$a" || t=$((t + 1))
        with_iso && { is_done "dvd-$a" || t=$((t + 1)); }
        is_done "update-$a" || { [ "$MODE" = test ] && ! from_image "$a" > /dev/null; } || t=$((t + 1))
    done
    [ $t -gt 2 ] && t=2
    need=$((need + 5 * t))
    need=${ZIRAH_RELEASE_SPACE_GB:-$need}
    local m v
    m=$(mac_free_gb); v=$(vm_free_gb)
    echo "The Mac: ${m} GB free, the run takes about ${need} GB, and 12 GB must stay free."
    echo "The build VM: ${v:-?} GB free in /var/tmp, needs about ${vmneed} GB (5 GB stay free)."
    [ "${m:-0}" -ge $((need + 12)) ] || { echo "Not enough room on the Mac: free $((need + 12 - m)) GB more (or set ZIRAH_RELEASE_SPACE_GB if this run needs less)."; return 1; }
    [ "${v:-0}" -ge "$vmneed" ] || { echo "Not enough room in the build VM: free $((vmneed - v)) GB more in /var/tmp."; return 1; }
}

# ------------------------------------------------------------------ checks before anything starts
use_build_dir() {   # ARCH -> DIR given with --use-build
    local e
    for e in "${USE_BUILDS[@]+"${USE_BUILDS[@]}"}"; do [ "${e%%=*}" = "$1" ] && { echo "${e#*=}"; return 0; }; done
    return 1
}
from_image() {   # ARCH -> the image the update test starts from
    local e
    for e in "${FROM_IMAGES[@]+"${FROM_IMAGES[@]}"}"; do [ "${e%%=*}" = "$1" ] && { echo "${e#*=}"; return 0; }; done
    [ "$MODE" = test ] && return 1
    echo "$MAIN/out/release-$(echo "$PREV" | tr -d .)/out/$1-sealed-hardware-release/zirah_$PREV.raw"
}

# The keys a build in this checkout needs and git doesn't hold. A development
# sealed build (the precheck, a --test build) makes development keys of its own
# when they're missing and writes their public parts over three committed files;
# in a new worktree the 0.9.9 run's precheck did that, then stopped (26 Dec
# 08:14: no Secure Boot key). So they're checked before anything starts, and
# against the committed public parts: a release checkout never makes keys.
SEALED=mkosi/mkosi.profiles/sealed
key_source() {   # FILE in a checkout -> a checkout that has it: the last release's, else the main one
    local d
    for d in "$MAIN/out/release-$(echo "$PREV" | tr -d .)" "$MAIN"; do
        [ "$d" != "$ROOT" ] && [ -f "$d/$1" ] && { echo "$d"; return 0; }
    done
    return 1
}
check_keys() {
    local bad=0 a f src dev=no helpers="" pre bld
    for a in $ARCHES; do
        pre=no bld=no
        case " $PRECHECK " in *" $a "*) [ "$MODE" = release ] && ! is_done "precheck-$a" && pre=yes ;; esac
        is_done "build-$a" || use_build_dir "$a" > /dev/null || bld=yes
        # a development build still to come here: the precheck, or a --test build
        { [ $pre = yes ] || { [ "$MODE" = test ] && [ $bld = yes ]; }; } && dev=yes
        # any build here takes the browser helpers' keys (a release build refuses to start without them)
        { [ $pre = yes ] || [ $bld = yes ]; } && helpers="$helpers $a"
    done
    local need=()
    [ $dev = no ] || for f in mkosi.key pcr-initrd.key updates-signing.key mldsa-signing.key; do need+=("$SEALED/$f"); done
    for a in $helpers; do for f in passwords downloads; do need+=("out/browser-helper-keys/$a/zirah-$f.pem"); done; done
    local miss=""
    for f in "${need[@]+"${need[@]}"}"; do
        [ -f "$f" ] && continue
        bad=1; echo "missing: $f (never committed)"
        miss="$miss$(key_source "$f" || echo -)|$(dirname "$f")|$(basename "$f")"$'\n'
    done
    [ $bad = 0 ] || {
        # one copy a folder, from the checkout that has them
        printf '%s' "$miss" | awk -F'|' -v root="$ROOT" '
            { k = $1 "|" $2; if (!(k in f)) { o[++n] = k; f[k] = "" } f[k] = f[k] " " $3 }
            END { for (i = 1; i <= n; i++) { split(o[i], p, "|")
                if (p[1] == "-") print "  not in the last release'"'"'s checkout or the main one:" f[o[i]] " (" p[2] "/)"
                else printf "  copy: (cd \x27%s/%s\x27 \&\& mkdir -p \x27%s/%s\x27 \&\& cp -p%s \x27%s/%s/\x27)\n", p[1], p[2], root, p[2], f[o[i]], root, p[2] } }'
        echo "(a development build would make new keys and write over committed files: copy them, then run again)"
        return 1
    }
    [ $dev = yes ] || return 0
    # the development keys are the ones the committed public parts belong to
    limactl shell "$VM" -- bash -c '
        cd "$1" || exit 1
        bad=0 h=$(mktemp -d)
        trap "gpgconf --homedir $h --kill all 2> /dev/null; rm -rf $h" EXIT
        same() { [ -n "$2" ] && [ "$2" = "$3" ] || { echo "$1"; bad=1; }; }
        same "mkosi.key isn'"'"'t the key of the committed mkosi.crt" \
            "$(openssl pkey -in mkosi.key -pubout 2> /dev/null)" "$(openssl x509 -in mkosi.crt -pubkey -noout 2> /dev/null)"
        same "pcr-initrd.key isn'"'"'t the key of the committed mkosi.extra/usr/lib/systemd/tpm2-pcr-public-key.pem" \
            "$(openssl pkey -in pcr-initrd.key -pubout 2> /dev/null)" "$(cat mkosi.extra/usr/lib/systemd/tpm2-pcr-public-key.pem)"
        same "mldsa-signing.key isn'"'"'t the key of the committed mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem" \
            "$(openssl pkey -in mldsa-signing.key -pubout 2> /dev/null)" "$(cat mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem)"
        fpr() { gpg --homedir "$h" --batch --show-keys --with-colons "$1" 2> /dev/null | awk -F: '"'"'$1 == "fpr" { print $10; exit }'"'"'; }
        same "updates-signing.key isn'"'"'t the key of the committed mkosi.extra/usr/lib/systemd/import-pubring.gpg" \
            "$(fpr updates-signing.key)" "$(fpr mkosi.extra/usr/lib/systemd/import-pubring.gpg)"
        exit $bad
    ' _ "$ROOT/$SEALED" < /dev/null && return 0
    echo "(copy the development keys of a checkout whose committed public parts are these, e.g. $MAIN/out/release-$(echo "$PREV" | tr -d .)/$SEALED/)"
    return 1
}

# The packages Zirah builds itself, kept in out/prebuilt/ and never committed.
# A build without one carries on with only a warning (scripts/build.sh), so a
# release checks for them first: 0.9.11's first signed arm64 build had no
# Rosenpass, obexd, X server for boxes, Windows runtime or lean MuPDF.
PREBUILT_NEED="rosenpass_*_P bluez-obexd_*zirah*_P zirah-xwayland-satellite_*_P zirah-windows-runtime_*_P
    libmupdf25.1_*zirah*_P libmupdf-dev_*zirah*_P deltachat-rpc-server_*_P zirah-rclone_*_P cage_*zirah*_P
    zirah-bluetooth-aac_*_P zirah-places_*_all zirah-dictionary-ur-ps_*_all"
check_prebuilt() {
    local bad=0 a p pat d src
    for a in $ARCHES; do
        is_done "build-$a" && continue
        use_build_dir "$a" > /dev/null && continue
        case "$a" in arm64) p=arm64 ;; x86-64) p=amd64 ;; esac
        for pat in $PREBUILT_NEED; do
            pat=${pat//_P/_$p}
            ls out/prebuilt/$pat.deb > /dev/null 2>&1 && continue
            bad=1 src=""
            for d in "$MAIN/out/release-$(echo "$PREV" | tr -d .)" "$MAIN"; do
                [ "$d" != "$ROOT" ] || continue
                src=$(ls "$d"/out/prebuilt/$pat.deb 2> /dev/null | sort -V | tail -n 1) && [ -n "$src" ] && break
            done
            if [ -n "$src" ]; then echo "missing: out/prebuilt/$pat.deb ($a); copy: cp -c -p '$src' out/prebuilt/"
            else echo "missing: out/prebuilt/$pat.deb ($a), in no other checkout: make it (scripts/build-*.sh $a)"; fi
        done
    done
    return $bad
}

do_preflight() {
    local bad=0 t
    for t in limactl qemu-system-aarch64 qemu-img python3 shasum curl; do
        command -v "$t" > /dev/null || { echo "missing: $t"; bad=1; }
    done
    case " $ARCHES " in *" x86-64 "*) for t in qemu-system-x86_64 swtpm; do command -v "$t" > /dev/null || { echo "missing: $t"; bad=1; }; done ;; esac
    limactl list "$VM" 2> /dev/null | grep -q Running || { echo "the build VM $VM isn't running (scripts/vm.sh start)"; bad=1; }
    if [ "$MODE" = release ]; then
        command -v gh > /dev/null || { echo "missing: gh"; bad=1; }
        gh auth status > /dev/null 2>&1 < /dev/null || { echo "gh isn't signed in (gh auth login, by you)"; bad=1; }
        # the key image: only whether it's open (it's yours: scripts/release-keys.sh mount)
        [ -d "/Volumes/Zirah release keys" ] || { echo "the release key image isn't open: scripts/release-keys.sh mount (you)"; bad=1; }
        # the mirror's account and key: a note, not a stop (a failed upload only
        # warns, unless a file is on the mirror only: do_mirror)
        if grep -q '^Mirror=[[:space:]]*sourceforge:' scripts/release.conf; then
            [ -n "${ZIRAH_SF_USER:-}" ] || grep -q '^SourceForgeUser=[[:space:]]*[a-z0-9]' "$MAIN/out/release-local.conf" 2> /dev/null \
                || echo "note: no SourceForge user name (SourceForgeUser=NAME in $MAIN/out/release-local.conf): the mirror upload will fail"
            [ ! -d "/Volumes/Zirah release keys" ] || [ -f "${ZIRAH_SF_KEY:-/Volumes/Zirah release keys/sourceforge/upload_ed25519}" ] \
                || echo "note: the release key image has no SourceForge upload key (scripts/release-keys.sh sourceforge-key, you): the mirror upload will fail"
        fi
        [ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "the checkout has changes that aren't committed: a release is built from a commit"; bad=1; }
        git fetch -q origin 2> /dev/null < /dev/null || git fetch -q zirah 2> /dev/null < /dev/null || true
        if git branch -r --contains HEAD 2> /dev/null | grep -q .; then echo "commit $(git rev-parse --short HEAD) is on GitHub"
        else echo "commit $(git rev-parse --short HEAD) isn't on GitHub yet: push it before the images step (the release's source)"; fi
        [ -f "$NOTES" ] || { echo "no release notes: $NOTES (or --notes FILE)"; bad=1; }
        [ -n "$PREV" ] || { echo "no last release (--prev VERSION)"; bad=1; }
        for a in $ARCHES; do
            t=$(from_image "$a") && [ -f "$t" ] || { echo "no image for $a's update test: $t (--from-image $a=RAW)"; bad=1; }
        done
        echo "Stage $(sed -n 's/^Stage=//p' scripts/release.conf), new computers follow $CHANNEL (scripts/release.conf)"
        echo "Updates from $UPDATE_URL, source at $PROJECT_URL"
    fi
    for a in $ARCHES; do
        t=$(use_build_dir "$a") || continue
        [ -f "$t/zirah_$V.raw" ] && [ -d "$t/updates/$V" ] || { echo "--use-build $a: no zirah_$V.raw and updates/$V in $t"; bad=1; }
    done
    check_keys || bad=1
    [ "$MODE" != release ] || check_prebuilt || bad=1
    echo "QEMU: $(qemu_running) machines run now (2 at most)"
    return $bad
}

# ------------------------------------------------------------------ QEMU slots (out/qemu-queue.txt)
QUEUE="$MAIN/out/qemu-queue.txt"
qemu_running() { echo $(( $(pgrep -x qemu-system-aarch64 | wc -l) + $(pgrep -x qemu-system-x86_64 | wc -l) )); }
# queue_edit ACTION NAME [TEXT]: book (Waiting -> Running when it's our turn), free
queue_edit() {
    "$PY" -I - "$QUEUE" "$1" "$2" "${3:-}" "$(qemu_running)" <<'PY'
import sys, time, os, fcntl
path, act, name, text, running = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
if not os.path.exists(path):
    sys.exit(0 if act == 'free' else 0)
# Two steps may book in the same second (26 Dec: one's os.replace found the
# other's .tmp gone): one at a time, each with a file of its own
lock = open(path + '.lock', 'a'); fcntl.flock(lock, fcntl.LOCK_EX)
tmp = '%s.tmp.%d' % (path, os.getpid())
lines = open(path).read().split('\n')
def section(title):
    i = next(k for k, l in enumerate(lines) if l.startswith(title))
    j = i + 1
    while j < len(lines) and lines[j].startswith('- '):
        j += 1
    return i, j
ri, rj = section('Running:')
running = max(running, rj - ri - 1)   # one booked a moment ago may not run yet
mine = '- %s:' % name
if act == 'free':
    lines = [l for l in lines if not l.startswith(mine)]
    open(tmp, 'w').write('\n'.join(lines)); os.replace(tmp, path); sys.exit(0)
if any(l.startswith(mine) for l in lines[ri + 1:rj]):
    sys.exit(0)
wi, wj = section('Waiting')
waiting = lines[wi + 1:wj]
first = waiting[0] if waiting else None
if running < 2 and (first is None or first.startswith(mine)):
    lines = [l for k, l in enumerate(lines) if not (wi < k < wj and l.startswith(mine))]
    ri, rj = section('Running:')
    lines.insert(rj, '%s %s, 4 GB, since %s' % (mine, text, time.strftime('%d %b %H:%M')))
    open(tmp, 'w').write('\n'.join(lines)); os.replace(tmp, path); sys.exit(0)
if not any(l.startswith(mine) for l in waiting):
    lines.insert(wj, '%s %s, 4 GB; booked %s' % (mine, text, time.strftime('%H:%M')))
    open(tmp, 'w').write('\n'.join(lines)); os.replace(tmp, path)
sys.exit(3)
PY
}
qemu_book() {   # NAME TEXT: waits for a slot
    local said=no
    while :; do
        stopped && return 1
        queue_edit book "$1" "$2"; case $? in 0) return 0 ;; 3) ;; *) echo "out/qemu-queue.txt: couldn't read it" >&2; return 1 ;; esac
        [ $said = yes ] || { echo "Waiting for a QEMU slot ($(qemu_running) running; out/qemu-queue.txt)"; said=yes; }
        sleep 30
    done
}
qemu_free() { queue_edit free "$1"; }
# a test machine: book, run, free (also when stopped)
in_qemu() {   # NAME TEXT COMMAND…
    local n=$1 t=$2 rc; shift 2
    floors "$n" || return 1
    qemu_book "$n" "$t" || return 1
    trap 'qemu_free "'"$n"'"' EXIT
    "$@"; rc=$?
    qemu_free "$n"; trap - EXIT
    return $rc
}

# ------------------------------------------------------------------ the local channel server
serve_start() {
    local dir pid
    if [ "$MODE" = test ]; then dir="$ROOT/out"; else dir="$ROOT/out/publish"; fi
    mkdir -p "$dir"
    if [ -f "$RUN/server.pid" ] && kill -0 "$(cat "$RUN/server.pid")" 2> /dev/null; then return 0; fi
    if lsof -nP -iTCP:"$PORT" -sTCP:LISTEN > /dev/null 2>&1; then
        log "port $PORT is taken by something else: --port N"; stop_run "port $PORT taken"; return 1
    fi
    "$PY" -I scripts/range-server.py --port "$PORT" --directory "$dir" --log "$RUN/logs/server.log" < /dev/null > /dev/null 2>&1 &
    pid=$!; echo $pid > "$RUN/server.pid"
    log "serving ${dir#"$ROOT"/}/ for the test machines on http://127.0.0.1:$PORT/ (pid $pid)"
}
serve_stop() { [ -f "$RUN/server.pid" ] && kill "$(cat "$RUN/server.pid")" 2> /dev/null; rm -f "$RUN/server.pid"; }
channel_url() {   # ARCH -> the BaseURL a test machine uses, {channel} left in
    if [ "$MODE" = test ]; then echo "http://10.0.2.2:$PORT/$(target "$1")/updates/{channel}"; else echo "http://10.0.2.2:$PORT/$1/{channel}"; fi
}

# ------------------------------------------------------------------ the steps
do_seed() {
    # The channels as published: the last release's out/publish/ARCH/CHANNEL,
    # as APFS copies, checked against what GitHub serves now
    local a src dst
    [ -n "$PREV_PUB" ] || PREV_PUB="$MAIN/out/release-$(echo "$PREV" | tr -d .)/out/publish"
    for a in $ARCHES; do
        src="$PREV_PUB/$a/$CHANNEL"; dst="$ROOT/out/publish/$a/$CHANNEL"
        if [ -f "$dst/.line" ]; then echo "$a/$CHANNEL is there already"
        else
            [ -f "$src/SHA256SUMS" ] || { echo "No $src/SHA256SUMS (--prev-publish DIR)"; return 1; }
            mkdir -p "$(dirname "$dst")"
            cp -cR "$src" "$dst" || return 1
            echo "$a/$CHANNEL: from $src"
        fi
        if curl -fsSL "https://github.com/$REPO/releases/download/$(gh_tag "$a")/SHA256SUMS" < /dev/null | cmp -s - "$dst/SHA256SUMS"; then
            echo "  the same SHA256SUMS as GitHub serves for $(gh_tag "$a")"
        else
            echo "  $(gh_tag "$a") on GitHub serves another SHA256SUMS than $dst: is --prev-publish the published one?"; return 1
        fi
    done
    # The add-ons' input lists of the last release (made after it), beside its .json files
    if [ -n "${ZIRAH_ADDON_LISTS:-}" ]; then
        # (a tarball of ARCH/addon-NAME_PREV.inputs, as addon-inputs-099 made for 0.9.8)
        for a in $ARCHES; do
            tar -xzf "$ZIRAH_ADDON_LISTS" -C "$ROOT/out/publish/$a/$CHANNEL" --strip-components 1 --include "$a/*.inputs" || return 1
            echo "  $a: $(ls "$ROOT/out/publish/$a/$CHANNEL"/*.inputs 2> /dev/null | wc -l | tr -d ' ') add-on input lists from $ZIRAH_ADDON_LISTS"
        done
    fi
    scripts/publish.sh check
}

do_prepare() {   # ARCH
    local a=$1 img args=()
    img=$(from_image "$a") || { echo "no image to start from"; return 1; }
    [ "$MODE" = test ] && args+=(--dev --addon none) || args+=(--baseurl "$(channel_url "$a")")
    in_qemu "$ZIRAH_BUILD_BY-prepare-$a" "$a $(basename "$img") set up for the update test" \
        "$PY" -I scripts/release-test.py prepare "$a" "$img" "$RUN/tests/update-$a" "${args[@]}"
}

do_precheck() {   # ARCH: a development build of this commit (test: the run's own build), then its checks
    local a=$1 t
    t=$(plain_target "$a")
    if [ "$MODE" = release ]; then
        floors "precheck-$a" || return 1
        scripts/build.sh "$a" sealed,hardware "$V" || return 1
        # (the checkout was clean at the start: a change now is the development build's own)
        [ -z "$(git status --porcelain --untracked-files=no)" ] || {
            echo "The development build changed committed files (new keys?): git checkout -- them, then see the preflight"
            git status --short --untracked-files=no; return 1; }
    fi
    # (the audit's build is a compile, in a slot; the rehearsal takes the audit as last built)
    if [ "$MODE" = test ]; then scripts/release-precheck.sh --as-built "$t" "$V"; else scripts/release-precheck.sh "$t" "$V"; fi
}

do_build() {   # ARCH
    local a=$1 t d log
    t=$(target "$a")
    if d=$(use_build_dir "$a"); then
        # a build made elsewhere: copies (APFS clones) of its image and update set
        mkdir -p "out/$t/updates"
        cp -c "$d/zirah_$V.raw" "out/$t/" && rm -rf "out/$t/updates/$V" && cp -cR "$d/updates/$V" "out/$t/updates/$V" || return 1
        [ -f "$d/BUILD-INFO" ] && cp "$d/BUILD-INFO" "out/$t/"
        echo "Taken from $d: $(head -n 1 "out/$t/BUILD-INFO" 2> /dev/null)"
    else
        floors "build-$a" || return 1
        if [ "$MODE" = test ]; then
            scripts/build.sh "$a" sealed "$V" || return 1
        else
            ZIRAH_UPDATE_URL="$UPDATE_URL" ZIRAH_PROJECT_URL="$PROJECT_URL" scripts/build.sh "$a" sealed,hardware "$V" --release || return 1
        fi
    fi
    [ -f "out/$t/zirah_$V.raw" ] && [ -f "out/$t/updates/$V/SHA256SUMS" ] || { echo "No out/$t/zirah_$V.raw and update set"; return 1; }
    if [ "$MODE" = release ]; then
        # (this step's output so far is its log: the release check's last line)
        if ! use_build_dir "$a" > /dev/null; then
            grep -qx "Release check of $V passed." "$RUN/logs/build-$a.log" || { echo "No \"Release check of $V passed.\" in the build's output"; return 1; }
        fi
        grep -qx "VERSION=$V" "out/$t/updates/$V/.release-info" && grep -qx "KEYS=release" "out/$t/updates/$V/.release-info" \
            || { echo "out/$t/updates/$V/.release-info isn't a release build of $V"; return 1; }
        grep -qx "DIRTY=no" "out/$t/updates/$V/.release-info" || { echo "built with uncommitted changes"; return 1; }
    fi
}

base_regex() { echo "^zirah_${V//./\\.}\\..*[^n]\$"; }   # this version's files, not its .json
do_upload_base() {   # ARCH: the big files, unseen, straight from the update set
    local a=$1
    scripts/release-github.sh channel "$(gh_tag "$a")" "$a" "$CHANNEL" || return 1
    scripts/release-github.sh send "$(gh_tag "$a")" "$ROOT/out/$(target "$a")/updates/$V" "$(base_regex)" 50000000
}

# From 0.9.12 the download is an .iso (docs/design.md, ".iso downloads")
with_iso() { [ "$(printf '%s\n' "$V" 0.9.12 | sort -V | head -n 1)" = 0.9.12 ]; }
iso_of() { echo "$RUN/iso/zirah_${V}_$1.iso"; }   # ARCH -> the .iso the tests start from
# Does a description send a file to the mirror only (an .iso of 2 GiB or more)?
mirror_only() {
    "$PY" -I -c 'import json,sys
sys.exit(0 if any((json.load(open(f)).get("iso") or {}).get("urls") for f in sys.argv[1:]) else 1)' "$(images_dir)"/zirah_*.json 2> /dev/null
}
fresh_image() { if with_iso; then iso_of "$1"; else echo "$ROOT/out/$(target "$1")/zirah_$V.raw"; fi; }

do_iso() {   # ARCH
    local a=$1 raw built
    raw="$ROOT/out/$(target "$a")/zirah_$V.raw"
    mkdir -p "$RUN/iso"
    built=$(stat -f %m "$raw")
    limactl shell "$VM" -- python3 -I "$ROOT/scripts/iso-pack.py" pack "$raw" "$(iso_of "$a")" "$V" "$a" "$built" < /dev/null
}

do_fresh() {   # ARCH
    local a=$1 args=()
    [ "$MODE" = test ] && args+=(--dev)
    in_qemu "$ZIRAH_BUILD_BY-fresh-$a" "$a fresh install of $V" \
        "$PY" -I scripts/release-test.py fresh "$a" "$(fresh_image "$a")" "$RUN/tests/fresh-$a" "$V" \
        "${args[@]+"${args[@]}"}" "${KNOWN[@]+"${KNOWN[@]}"}"
}

do_dvd() {   # ARCH: the .iso as a DVD (an installed copy, as from the stick)
    local a=$1 args=(--dvd)
    [ "$MODE" = test ] && args+=(--dev)
    in_qemu "$ZIRAH_BUILD_BY-dvd-$a" "$a install of $V from a DVD" \
        "$PY" -I scripts/release-test.py fresh "$a" "$(iso_of "$a")" "$RUN/tests/dvd-$a" "$V" \
        "${args[@]}" "${KNOWN[@]+"${KNOWN[@]}"}"
}

do_addons() {   # ARCH
    local a=$1 t only=() n
    t=$(target "$a")
    floors "addons-$a" || return 1
    [ "$ADDONS" = none ] && { echo "No add-ons in this run (--addons none)"; return 0; }
    [ -n "$ADDONS" ] && only=("--only=$(echo $ADDONS | tr ' ' ',')")
    if [ -x scripts/release-addons.sh ]; then
        scripts/release-addons.sh "$t" "$V" "$CHANNEL" --no-publish "${only[@]+"${only[@]}"}"
        return
    fi
    # without scripts/release-addons.sh: every add-on for this chip, the most needed first
    local FIRST="viruscheck nvidia-open nvidia vm office aac fonts-cjk mozc orca speech tailscale" LAST="ai-pictures" names=() d
    if [ -n "$ADDONS" ]; then names=($ADDONS)
    else
        for n in $FIRST; do names+=("$n"); done
        for d in mkosi/addons/*/addon.conf; do
            n=$(basename "$(dirname "$d")")
            case " test $FIRST $LAST " in *" $n "*) continue ;; esac
            case "$n" in lang-*|dict-*) ;; *) names+=("$n") ;; esac
        done
        for d in mkosi/addons/lang-*/addon.conf mkosi/addons/dict-*/addon.conf; do [ -f "$d" ] && names+=("$(basename "$(dirname "$d")")"); done
        names+=("$LAST")
    fi
    mkdir -p "$RUN/logs/addons-$a"
    for n in "${names[@]}"; do
        [ -f "mkosi/addons/$n/addon.conf" ] || continue
        grep -Eq "^ARCHES=.*(^|[\" ])$a([\" ]|\$)" "mkosi/addons/$n/addon.conf" || continue
        [ -f "out/$t/updates/$V/addon-${n}_$V.json" ] && { echo "$n: already there"; continue; }
        if scripts/build-addon.sh "$t" "$n" "$V" > "$RUN/logs/addons-$a/$n.log" 2>&1 < /dev/null; then echo "$n: done"
        else echo "$n: FAILED ($RUN/logs/addons-$a/$n.log)"; return 1; fi
    done
}

do_publish_add() {   # ARCH
    local a=$1
    floors "publish-add-$a" || return 1
    if [ "$MODE" = test ]; then
        limactl shell "$VM" -- sudo "$ROOT/scripts/update-set.sh" publish "$(target "$a")" "$V" "$CHANNEL" < /dev/null
    else
        scripts/publish.sh add "$(plain_target "$a")" "$V" "$CHANNEL"
    fi
}

do_upload_addons() {   # ARCH: the add-ons' new files, unseen
    local a=$1
    scripts/release-github.sh send "$(gh_tag "$a")" "$(channel_dir "$a")" '^addon-'
}

do_update() {   # ARCH
    local a=$1 args=()
    [ "$MODE" = test ] && args+=(--dev --addon none)
    in_qemu "$ZIRAH_BUILD_BY-update-$a" "$a update test to $V (local channel)" \
        "$PY" -I scripts/release-test.py update "$a" "$RUN/tests/update-$a" "$(channel_url "$a")" "$V" \
        "${args[@]+"${args[@]}"}" "${KNOWN[@]+"${KNOWN[@]}"}"
}

do_images() {
    local a t built
    floors images || return 1
    for a in $ARCHES; do
        t=$(target "$a")
        if [ "$MODE" = test ]; then
            mkdir -p "$(images_dir)"
            built=$(stat -f %m "out/$t/zirah_$V.raw")
            if with_iso; then
                cp -c "$(iso_of "$a")" "$(images_dir)/zirah_${V}_$a.iso" || return 1
                "$PY" -I scripts/image-pack.py pack "$(images_dir)/zirah_${V}_$a.iso" "$(images_dir)" "$V" "$a" "$built" "Zirah $V" || return 1
            else
                "$PY" -I scripts/image-pack.py pack "out/$t/zirah_$V.raw" "$(images_dir)" "$V" "$a" "$built" "Zirah $V" || return 1
            fi
        else
            scripts/publish.sh image "$(plain_target "$a")" "$V" || return 1
            # The .iso published is the one the tests started from (made again from the same build)
            if with_iso && ! cmp -s "$(iso_of "$a")" "$(images_dir)/zirah_${V}_$a.iso"; then
                echo "NOTE: images/v$V's $a .iso isn't byte for byte the one the tests started from (made again from the same build)"
            fi
        fi
    done
    if [ "$MODE" = test ]; then
        # unsigned: the stand-in has no key image (publish.sh image signs a real one)
        "$PY" -I scripts/image-pack.py check "$(images_dir)" || return 1
        (cd "$(images_dir)" && shasum -a 256 zirah_* | sed 's/  / */' > SHA256SUMS && : > SHA256SUMS.gpg && : > SHA256SUMS.mldsa)
    fi
}

do_upload_images() {
    local commit info
    info="$ROOT/out/$(target "${ARCHES%% *}")/updates/$V/.release-info"
    if [ "$MODE" = test ]; then commit=$(git rev-parse HEAD); else commit=$(sed -n 's/^COMMIT=//p' "$info"); fi
    # .release-info keeps a short id, and GitHub takes only a whole one (or a
    # branch) as a new release's target: "target_commitish is invalid" (26 Dec)
    commit=$(git rev-parse --verify --quiet "$commit^{commit}") || { echo "commit $commit isn't in this checkout"; return 1; }
    scripts/release-github.sh commit "$commit" || { echo "commit $commit isn't on GitHub: push it first (the release's source)"; return 1; }
    scripts/release-github.sh draft "v$V" "$commit" "$(sed -n 's/^NAME=//p' "$info" 2> /dev/null || echo "Zirah $V")" "$NOTES" || return 1
    scripts/release-github.sh send "v$V" "$(images_dir)" || return 1
    scripts/release-github.sh lists "v$V" "$(images_dir)" || return 1
    local m; m=$(scripts/release-github.sh missing "v$V" "$(images_dir)")
    [ -z "$m" ] || { echo "the draft lacks: $m"; return 1; }
    echo "The draft v$V has every file"
}

pictures() {
    local f
    : > "$RUN/pictures.txt"
    for f in "$RUN"/tests/*/pics; do [ -d "$f" ] && echo "$f" >> "$RUN/pictures.txt"; done
    cat "$RUN/pictures.txt"
}

do_gate() {
    local a s miss=0
    echo "The tests:"
    for a in $ARCHES; do
        for s in fresh $(with_iso && echo dvd) update; do
            if ! is_done "$s-$a"; then echo "  $s-$a: not done"; miss=1
            elif grep -q skipped "$RUN/done/$s-$a"; then
                echo "  $s-$a: SKIPPED"
                [ "$MODE" = test ] || miss=1
            else
                echo "  $s-$a: $(grep -h '^[0-9:]* RESULT' "$RUN/tests/$s-$a/result.txt" | tail -n 1 | cut -d' ' -f2-)"
                grep -h -E '^[0-9:]* (KNOWN|NOTE) ' "$RUN/tests/$s-$a/result.txt" | tail -n 30 | sed 's/^/      /'
            fi
        done
    done
    [ $miss = 0 ] || { echo "Not every test passed: not published."; return 1; }
    [ -f "$RUN/mirror-warning" ] && echo "The mirror: $(cat "$RUN/mirror-warning")"
    echo "Pictures of every page the tests clicked through (look at them if a page changed in $V):"
    pictures | sed 's/^/  /'
    if [ "$YES" = yes ]; then echo "Your OK to publish: --yes-publish"; return 0; fi
    echo "Waiting for your OK: run again with --yes-publish, or in a terminal answer the question."
    return 1
}

do_channels() {
    local a t d m
    for a in $ARCHES; do
        t=$(gh_tag "$a"); d=$(channel_dir "$a")
        scripts/release-github.sh channel "$t" "$a" "$CHANNEL" || return 1
        scripts/release-github.sh send "$t" "$d" || return 1
        m=$(scripts/release-github.sh missing "$t" "$d" | grep -v '^SHA256SUMS')
        [ -z "$m" ] || { echo "$t lacks: $m"; return 1; }
        scripts/release-github.sh lists "$t" "$d" || return 1
        scripts/release-github.sh unlisted "$t" "$d" > "$RUN/unlisted-$a.txt"
        echo "  $t: $(wc -l < "$RUN/unlisted-$a.txt" | tr -d ' ') files online that the new list doesn't name (kept: $RUN/unlisted-$a.txt)"
        scripts/release-github.sh serves "$t" "$d" || { echo "$t serves another SHA256SUMS"; return 1; }
        echo "  $t serves the new SHA256SUMS: computers see $V from now on"
        if [ "$MODE" = release ]; then
            u=$(printf '%s' "$UPDATE_URL" | sed "s|{arch}|$a|g; s|{channel}|$CHANNEL|g")
            curl -fsSL "${u%/}/SHA256SUMS" < /dev/null | cmp -s - "$d/SHA256SUMS" && echo "  ${u%/}/ too" \
                || echo "  NOTE: ${u%/}/SHA256SUMS isn't the new one yet (a cache?)"
        fi
    done
}

do_go_public() { scripts/release-github.sh publish "v$V"; }

do_public_check() {
    local args=(--only-version "$V") a base pid rc
    if [ "$MODE" = test ]; then
        # the stand-in, served as GitHub would: latest/… and ARCH-CHANNEL/…
        local p=$((PORT + 1))
        "$PY" -I scripts/range-server.py --port "$p" --directory "$RUN/github" < /dev/null > /dev/null 2>&1 & pid=$!
        sleep 1
        args+=("v$V as latest" "http://127.0.0.1:$p/latest/" "$(images_dir)")
        for a in $ARCHES; do args+=("$a channel" "http://127.0.0.1:$p/$(gh_tag "$a")/" "$(channel_dir "$a")"); done
        "$PY" -I scripts/release-public-check.py "${args[@]}"; rc=$?
        kill $pid 2> /dev/null
        return $rc
    fi
    base="https://github.com/$REPO/releases/"
    args+=("v$V as latest" "${base}latest/download/" "$(images_dir)")
    for a in $ARCHES; do args+=("$a channel" "${base}download/$(gh_tag "$a")/" "$(channel_dir "$a")"); done
    "$PY" -I scripts/release-public-check.py "${args[@]}" || return 1
    # The mirror serves the same SHA256SUMS (a warning only, as for its upload,
    # unless a file is there only)
    if with_iso && ! scripts/publish.sh mirror-check "$V"; then
        mirror_only && return 1
        echo "WARNING: the mirror doesn't serve v$V's SHA256SUMS yet (scripts/publish.sh mirror-check $V later)"
    fi
    return 0
}

older_releases() {
    # Releases kept: the two newest. Taking one down is never done here: ask first.
    local old
    if [ "$MODE" = test ]; then
        # the stand-in's public releases (a .public mark), as GitHub's below
        old=$(cd "$RUN/github" && for d in v*; do [ -e "$d/.public" ] && echo "$d"; done | sort -V -r | tail -n +3)
    else
        old=$(gh release list --repo "$REPO" --limit 50 --json tagName,isDraft --jq '.[] | select(.isDraft | not) | .tagName' < /dev/null \
            | grep -E '^v[0-9]' | sort -V -r | tail -n +3)
    fi
    [ -z "$old" ] && { echo "Two releases or fewer on GitHub: nothing to take down."; return; }
    echo "Older releases on GitHub (Zirah keeps two; ASK before taking one down, its tag stays):"
    for r in $old; do echo "  gh release delete $r --repo $REPO     (not run)"; done
}

# ------------------------------------------------------------------ the lanes
lane_prepare() {   # ARCH
    local a=$1
    if [ "$MODE" = test ] && ! from_image "$a" > /dev/null; then
        is_done "prepare-$a" || { echo "skipped: no --from-image $a=RAW" > "$RUN/done/prepare-$a"; log "prepare-$a: SKIPPED (no --from-image $a=RAW)"; }
        is_done "update-$a" || { echo "skipped: no --from-image $a=RAW" > "$RUN/done/update-$a"; log "update-$a: SKIPPED (no --from-image $a=RAW)"; }
        return 0
    fi
    step "prepare-$a" do_prepare "$a"
}

lane_arch() {   # ARCH
    local a=$1 jobs=()
    # the build VM, one thing at a time: x86-64 after arm64's add-ons
    if [ "$a" = x86-64 ]; then case " $ARCHES " in *" arm64 "*) wait_for addons-arm64 || return 1 ;; esac; fi
    if [ "$MODE" = release ]; then
        case " $PRECHECK " in *" $a "*) step "precheck-$a" do_precheck "$a" || return 1 ;; esac
    fi
    step "build-$a" do_build "$a" || return 1
    if [ "$MODE" = test ]; then
        # the rehearsal's build is its own development build: checked beside the rest
        case " $PRECHECK " in *" $a "*) step "precheck-$a" do_precheck "$a" & jobs+=($!) ;; esac
    fi
    step "upload-base-$a" do_upload_base "$a" & jobs+=($!)
    if with_iso; then
        step "iso-$a" do_iso "$a" || { wait "${jobs[@]}"; return 1; }
        step "dvd-$a" do_dvd "$a" & jobs+=($!)
    fi
    step "fresh-$a" do_fresh "$a" & jobs+=($!)
    step "addons-$a" do_addons "$a" || { wait "${jobs[@]}"; return 1; }
    step "publish-add-$a" do_publish_add "$a" || { wait "${jobs[@]}"; return 1; }
    step "upload-addons-$a" do_upload_addons "$a" & jobs+=($!)
    if wait_for "prepare-$a"; then
        if grep -q skipped "$RUN/done/prepare-$a"; then
            is_done "update-$a" || echo "skipped: prepare-$a was" > "$RUN/done/update-$a"
        else
            step "update-$a" do_update "$a"
        fi
    fi
    local j rc=0
    for j in "${jobs[@]}"; do wait "$j" || rc=1; done
    return $rc
}

lane_images() {
    local a
    for a in $ARCHES; do wait_for "build-$a" || return 1; done
    step images do_images || return 1
    step upload-images do_upload_images || return 1
    with_iso && step mirror do_mirror
    return 0
}

do_mirror() {
    # The rehearsal has no mirror; a real release uploads, and a failure is a
    # warning, unless a file is there only (GitHub can't take it)
    if [ "$MODE" = test ]; then echo "No mirror in a rehearsal"; return 0; fi
    if scripts/publish.sh mirror "$V"; then return 0; fi
    if mirror_only; then
        echo "The mirror upload failed, and a file is on the mirror only: not published without it"
        return 1
    fi
    echo "WARNING: the mirror upload failed; GitHub has every file, so the release goes on (scripts/publish.sh mirror $V later)"
    echo "the upload failed: scripts/publish.sh mirror $V again later" > "$RUN/mirror-warning"
    return 0
}

status() {
    echo "Zirah $V ($MODE): $RUN"
    [ -f "$RUN/STOP" ] && echo "STOPPED: $(cat "$RUN/STOP")"
    local f n
    for f in "$RUN"/done/*; do [ -f "$f" ] && echo "  done     $(basename "$f"): $(cat "$f")"; done
    for f in "$RUN"/state/*; do
        [ -f "$f" ] || continue
        n=$(cut -d' ' -f1 "$f")
        kill -0 "$n" 2> /dev/null && echo "  running  $(basename "$f") since $(cut -d' ' -f2 "$f")" || echo "  stopped  $(basename "$f")"
    done
    tail -n 8 "$RUN/steps.log" 2> /dev/null | sed 's/^/  | /'
}

# ------------------------------------------------------------------ the run
[ "$STATUS" = yes ] && { status; exit 0; }
if [ -f "$RUN/.lock" ] && kill -0 "$(cat "$RUN/.lock")" 2> /dev/null; then
    echo "This release run is running already (pid $(cat "$RUN/.lock")): scripts/release.sh $V$([ "$MODE" = test ] && echo " --test") --status" >&2; exit 1
fi
echo $$ > "$RUN/.lock"
rm -f "$RUN/STOP" "$RUN"/state/*
cleanup() { serve_stop; rm -f "$RUN/.lock"; }
trap cleanup EXIT
trap 'stop_run "stopped by hand (Ctrl-C)"; kill $(jobs -p) 2> /dev/null; exit 130' INT TERM
if [ "$MODE" = release ] && [ -z "$PREV" ]; then
    PREV=$(git tag -l 'v[0-9]*' | sed 's/^v//' | grep -E '^[0-9]+(\.[0-9]+)*$' | sort -V | awk -v v="$V" '{ if ($0 == v) exit; p = $0 } END { print p }')
fi

log "==== Zirah $V, $([ "$MODE" = test ] && echo "TEST run (development keys, nothing leaves this Mac)" || echo "release run"): $ARCHES; channel $CHANNEL$([ -n "$PREV" ] && echo ", after $PREV"); commit $(git rev-parse --short HEAD)"
rm -f "$RUN/done/space" "$RUN/done/preflight"
step space do_space || exit 1
step preflight do_preflight || exit 1
if [ "$MODE" = release ]; then step seed do_seed || exit 1; fi
serve_start || exit 1

pids=()
for a in $ARCHES; do lane_prepare "$a" & pids+=($!); done
for a in $ARCHES; do lane_arch "$a" & pids+=($!); done
lane_images & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done
if stopped; then
    log "The run stopped: $(cat "$RUN/STOP"). Fix it, then run the same command again: it goes on from there."
    exit 1
fi

if ! is_done gate; then
    if do_gate > "$RUN/logs/gate.log" 2>&1; then
        cat "$RUN/logs/gate.log"; echo "the OK: --yes-publish, $(date '+%d %b %H:%M')" > "$RUN/done/gate"; log "gate: OK to publish (--yes-publish)"
    else
        cat "$RUN/logs/gate.log"
        if grep -q "Not every test passed" "$RUN/logs/gate.log"; then stop_run "not every test passed"; exit 1; fi
        if [ -t 0 ]; then
            printf 'Type "publish" to put Zirah %s up for everyone (anything else stops here): ' "$V"
            read -r answer
            [ "$answer" = publish ] || { log "gate: not published (your answer)"; exit 1; }
            echo "the OK: typed, $(date '+%d %b %H:%M')" > "$RUN/done/gate"; log "gate: OK to publish (typed)"
        else
            log "gate: waiting for your OK: scripts/release.sh $V$([ "$MODE" = test ] && echo " --test") --yes-publish"; exit 1
        fi
    fi
fi
step channels do_channels || exit 1
step go-public do_go_public || exit 1
step public-check do_public_check || exit 1
older_releases | tee "$RUN/logs/older-releases.log"
log "==== Zirah $V is out$([ "$MODE" = test ] && echo " (a TEST run: only in ${RUN#"$ROOT"/}/github/)"). Pictures: $RUN/pictures.txt"
