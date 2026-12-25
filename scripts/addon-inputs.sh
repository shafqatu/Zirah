# Add-ons built only when their inputs change (docs/design.md): sourced by
# scripts/build-addon.sh, inside its "# --- inputs ---" blocks. Nothing here
# changes what an add-on is made of. It writes down what an add-on is made
# from (addon-NAME_VERSION.inputs, scripts/addon-inputs.py), and when that is
# the same as the last release's, it carries that release's add-on over (its
# .json names the earlier files, as scripts/publish.sh does for one that came
# out the same) instead of building it again.
#
# Environment (scripts/build-addon.sh passes it on):
#   ZIRAH_ADDON_REUSE=<folder>  the channel folder holding the last release
#                               (default: the target's channel, out/publish/
#                               ARCH/<release.conf's Channel> for a release;
#                               out/TARGET/updates/<channel>/ otherwise);
#                               ZIRAH_ADDON_REUSE=0 builds it anyway (a full
#                               build: scripts/release-addons.sh --all)
#   ZIRAH_ADDON_INPUTS_ONLY=<file>  only write the inputs list there (for
#                               the add-on of VERSION in ZIRAH_ADDON_REUSE, or
#                               the last one before it), build nothing
#   ZIRAH_ADDON_APT_CACHE=<dir> apt's lists from there, as they are (no
#                               update): a copy kept from a release, for
#                               measuring and tests
#   ZIRAH_ADDON_INPUTS_CERT / _INPUTS_MLDSA_PUB  (with _INPUTS_ONLY) the
#                               public certificate and ML-DSA key the list
#                               names, instead of the signing ones

# ---------------------------------------------------------------------------
# On the Mac, with the build lock (and a release's keys) held: ask the VM
# whether the add-on changed. Carried over: build-addon.sh ends here.
inputs_channel() {
    local base first ch
    case "$REL" in
        release) base="$ROOT/out/publish/$ARCH" ;;
        test) base="$ROOT/out/publish-test/$ARCH" ;;
        *) base="$ROOT/out/$TARGET/updates" ;;
    esac
    first=$(sed -n 's/^Channel=[[:space:]]*//p' "$ROOT/scripts/release.conf" 2> /dev/null | tail -n 1 | tr -d '[:space:]')
    for ch in ${first:-beta} beta stable; do
        if ls "$base/$ch/addon-${NAME}_"*.json > /dev/null 2>&1; then echo "$base/$ch"; return 0; fi
    done
    return 0
}

inputs_mac() {
    local mode reuse rc
    [ "$DEV" = no ] && [ "${ZIRAH_ADDON_SIMULATE:-0}" != 1 ] && [ -z "${ZIRAH_KERNEL:-}" ] && [ -z "${ZIRAH_ADDON_LEVEL:-}" ] || return 0
    reuse=${ZIRAH_ADDON_REUSE:-}
    if [ -n "${ZIRAH_ADDON_INPUTS_ONLY:-}" ]; then
        mode=only
    else
        # (forced, or a test add-on written elsewhere: built)
        [ "$reuse" != 0 ] && [ -z "${ZIRAH_ADDON_OUT:-}" ] || return 0
        mode=reuse
        [ -n "$reuse" ] || reuse=$(inputs_channel)
        [ -n "$reuse" ] && [ -d "$reuse" ] || return 0
    fi
    rc=0
    limactl shell "$VM" -- sudo env ZIRAH_ADDON_KEY="${ZIRAH_ADDON_KEY:-}" ZIRAH_ADDON_CERT="${ZIRAH_ADDON_CERT:-}" \
        ZIRAH_ADDON_OUT="${ZIRAH_ADDON_OUT:-}" ZIRAH_ADDON_KEEP="${ZIRAH_ADDON_KEEP:-0}" ZIRAH_ADDON_SIMULATE=0 \
        ZIRAH_ADDON_MLDSA_KEY="${ZIRAH_ADDON_MLDSA_KEY:-}" ZIRAH_RELEASE_VMDIR="${ZIRAH_RELEASE_VMDIR:-}" ZIRAH_KERNEL= \
        ZIRAH_ADDON_LEVEL= ZIRAH_ADDON_TEST_MARK="${ZIRAH_ADDON_TEST_MARK:-}" \
        ZIRAH_ADDON_INPUTS_MODE="$mode" ZIRAH_ADDON_REUSE="$reuse" ZIRAH_ADDON_INPUTS_ONLY="${ZIRAH_ADDON_INPUTS_ONLY:-}" \
        ZIRAH_ADDON_APT_CACHE="${ZIRAH_ADDON_APT_CACHE:-}" ZIRAH_ADDON_INPUTS_CERT="${ZIRAH_ADDON_INPUTS_CERT:-}" \
        ZIRAH_ADDON_INPUTS_MLDSA_PUB="${ZIRAH_ADDON_INPUTS_MLDSA_PUB:-}" \
        bash "$ROOT/scripts/build-addon.sh" --in-vm "$TARGET" "$NAME" "$VERSION" || rc=$?
    [ "$mode" != only ] || exit "$rc"
    case "$rc" in
        0) exit 0 ;;        # carried over
        3) return 0 ;;      # changed, or nothing to compare with: built
        130|143) exit "$rc" ;;
        *) echo "  (comparing its inputs went wrong, rc $rc: building it)"; return 0 ;;
    esac
}

# ---------------------------------------------------------------------------
# In the VM, as root, after build-addon.sh mounted the version's /usr
INPUTS_PY="$ROOT/scripts/addon-inputs.py"
INPUTS_PRE=""
INPUTS_LOOP=""

inputs_cleanup() {
    if [ -n "$INPUTS_LOOP" ]; then
        umount "$W/inputs/prev" 2> /dev/null || umount -l "$W/inputs/prev" 2> /dev/null || true
        losetup -d "$INPUTS_LOOP" 2> /dev/null || true
        INPUTS_LOOP=""
    fi
}

inputs_fail() {   # MESSAGE: reuse: build it after all; only: fail; a build: go on (return 1)
    case "${ZIRAH_ADDON_INPUTS_MODE:-}" in
        only) echo "$1" >&2; exit 1 ;;
        reuse) echo "  $1: building it"; exit 3 ;;
    esac
    return 1
}

# What the add-on will be made from, but its own files (inputs_tree gives
# those), in $W/inputs/meta; then, when asked, only the list, or the reuse
inputs_plan() {
    [ "$DEV" = no ] && [ -n "$LEVEL" ] && [ -z "${ZIRAH_KERNEL:-}" ] && [ -z "${ZIRAH_ADDON_LEVEL:-}" ] || {
        [ -z "${ZIRAH_ADDON_INPUTS_MODE:-}" ] || inputs_fail "No inputs list for a development image, a kernel test or another level"
        return 0
    }
    trap 'inputs_cleanup; cleanup' EXIT
    if [ -z "${ZIRAH_ADDON_INPUTS_MODE:-}" ]; then
        # (a build: inputs that can't be listed never stop it)
        inputs_gather || { INPUTS_PRE=""; echo "  (couldn't list its inputs: no inputs list, the next version builds it again)"; }
        return 0
    fi
    inputs_gather || inputs_fail "Couldn't list the inputs of $NAME"
    case "${ZIRAH_ADDON_INPUTS_MODE:-}" in
        only) inputs_only ;;
        reuse) inputs_reuse ;;
    esac
}

inputs_gather() {   # (each step checked: called where set -e doesn't count)
    local d="$W/inputs" s set unsure="" aptc=() x n
    rm -rf "$d" && mkdir -p "$d/root/var/lib/dpkg" "$d/root/var/cache/apt/archives" || return 1
    # apt as the build uses it, with the version's package database (read only)
    cp "$DPKG_SRC/status" "$d/root/var/lib/dpkg/status" || return 1
    [ -z "${ZIRAH_ADDON_APT_CACHE:-}" ] || CACHE=$ZIRAH_ADDON_APT_CACHE
    write_apt_conf "$d/root" || return 1
    if [ -z "${ZIRAH_ADDON_APT_CACHE:-}" ]; then
        "${APT[@]}" update > "$d/update.log" 2>&1 || { tail -n 20 "$d/update.log" >&2; inputs_fail "apt-get update failed" || unsure="$unsure;apt-get update failed"; }
    fi
    for x in "${APT[@]}"; do
        case "$x" in apt-get) aptc+=(apt-cache) ;; -y) ;; *) aptc+=("$x") ;; esac
    done
    # What each throwaway root gets, exactly as apt would install it now
    for s in p k b; do
        case "$s" in
            p) set="$PACKAGES" ;;
            k) set=""; [ -z "${DKMS_PACKAGES// /}" ] || set="linux-headers-$KVER $DKMS_PACKAGES" ;;
            b) set=""; [ ! -f "$ADD/build.sh" ] || set="$BUILD_PACKAGES" ;;
        esac
        [ -n "${set// /}" ] || continue
        # shellcheck disable=SC2086
        "${APT[@]}" install -s $set > "$d/sim-$s.txt" 2>&1 || unsure="$unsure;apt-get install -s ($s) failed"
    done
    # Their records (what they depend on, their source), from apt's lists
    : > "$d/show.txt"
    n=$(cat "$d"/sim-?.txt 2> /dev/null | sed -n 's/^Inst \([^ ]*\) \(\[[^]]*\] \)\?(\([^ ]*\) .*/\1=\3/p' | sort -u)
    if [ -n "$n" ]; then
        # shellcheck disable=SC2086
        "${aptc[@]}" show --no-all-versions $n > "$d/show.txt" 2> "$d/show.log" || unsure="$unsure;apt-cache show failed"
    fi
    [ -z "$GPU_LIST" ] || "${aptc[@]}" policy nvidia-driver > "$d/policy-nvidia-driver.txt" 2>&1 || unsure="$unsure;apt-cache policy nvidia-driver failed"
    # The build VM's tools that write the add-on, and the kernel it runs
    dpkg-query -W -f '${Package} ${Version}\n' systemd-repart systemd erofs-utils libcryptsetup12 cryptsetup-bin util-linux fdisk \
        openssl libssl3t64 python3 python3.13-minimal dpkg apt kmod qemu-user qemu-user-static coreutils findutils tar > "$d/tools.txt" 2> /dev/null || true
    echo "vm-kernel $(uname -r)" >> "$d/tools.txt"
    # The certificates it's signed with (their public parts; others only for
    # a list made to be kept beside a release's add-ons, never to compare)
    local crt=$CRT mlpub="" cfp mfp=none
    if [ "${ZIRAH_ADDON_INPUTS_MODE:-}" = only ]; then
        crt=${ZIRAH_ADDON_INPUTS_CERT:-$CRT}; mlpub=${ZIRAH_ADDON_INPUTS_MLDSA_PUB:-}
    fi
    cfp=$(openssl x509 -in "$crt" -outform DER | sha256sum | cut -d' ' -f1) || return 1
    if [ -n "$mlpub" ]; then
        mfp=$(openssl pkey -pubin -in "$mlpub" -outform DER | sha256sum | cut -d' ' -f1) || return 1
    elif [ "$MLKEY" != none ]; then
        mfp=$(openssl pkey -in "$MLKEY" -pubout -outform DER -passin pass: | sha256sum | cut -d' ' -f1) || return 1
    fi
    {
        echo "dir=$d"; echo "root=$ROOT"; echo "name=$NAME"; echo "arch=$ARCH"; echo "level=$LEVEL"; echo "kernel=$KVER"
        echo "debian=$(cat "$ETC_SRC/debian_version" 2> /dev/null || true)"
        echo "status=$DPKG_SRC/status"; echo "dpkg=$DPKG_SRC"; echo "etc=$ETC_SRC"; echo "base_usr=$W/base-usr"
        echo "cert=$cfp"; echo "mldsa=$mfp"
        [ "$NAME" != test ] || [ -z "${ZIRAH_ADDON_TEST_MARK:-}" ] || echo "mark=${ZIRAH_ADDON_TEST_MARK//[^a-z0-9]/}"
        echo "inputs=${INPUTS:-}"; echo "base_inputs=${BASE_INPUTS:-}"
        echo "unsure=${unsure#;}"
    } > "$d/meta" || return 1
    INPUTS_PRE="$d/meta"
}

# The files of an add-on image (plain or .xz) in OUT, one path a line; its
# extension-release in OUT.release
inputs_tree() {   # RAW OUT
    local raw=$1 dev
    inputs_cleanup
    case "$raw" in
        *.xz) xz -dc "$raw" > "$W/inputs/prev.raw" || return 1; raw="$W/inputs/prev.raw" ;;
    esac
    sha256sum "$raw" | cut -d' ' -f1 > "$2.sha256"
    INPUTS_LOOP=$(losetup -r -P --show -f "$raw") || return 1
    udevadm settle 2> /dev/null || true
    dev=$(lsblk -lno PATH,FSTYPE "$INPUTS_LOOP" | awk '$2 == "erofs" { print $1 }' | head -n 1)
    [ -n "$dev" ] || return 1
    mkdir -p "$W/inputs/prev"
    mount -o ro -t erofs "$dev" "$W/inputs/prev" || return 1
    python3 -I "$INPUTS_PY" tree "$W/inputs/prev" > "$2"
    cat "$W/inputs/prev/usr/lib/extension-release.d/extension-release.$NAME" > "$2.release" 2> /dev/null || : > "$2.release"
    # Its signatures, for inputs_reuse: the signature partition's JSON
    python3 -I - "$raw" "$2.sig" <<'PY' || : > "$2.sig"
import json, subprocess, sys
SIG = {"6db69de6-29f4-4758-a7a5-962190f00ce3", "41092b05-9fc8-4523-994f-2def0408b176",
       "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a", "e7bb33fb-06cf-4e81-8273-e543b413e2e2"}
t = json.loads(subprocess.run(["sfdisk", "-J", sys.argv[1]], capture_output=True, check=True).stdout)["partitiontable"]
p = [p for p in t["partitions"] if p["type"].lower() in SIG]
if len(p) != 1:
    sys.exit(1)
with open(sys.argv[1], "rb") as f:
    f.seek(p[0]["start"] * t.get("sectorsize", 512))
    open(sys.argv[2], "wb").write(f.read(p[0]["size"] * t.get("sectorsize", 512)).rstrip(b"\0"))
PY
    inputs_cleanup
    rm -f "$W/inputs/prev.raw"
}

# The image of an add-on version in a channel folder: its plain file, or its .xz
inputs_image() {   # DIR IMAGE
    if [ -f "$1/addon-${NAME}_$2.raw" ]; then echo "$1/addon-${NAME}_$2.raw"
    elif [ -f "$1/addon-${NAME}_$2.raw.xz" ]; then echo "$1/addon-${NAME}_$2.raw.xz"; fi
}

# ZIRAH_ADDON_INPUTS_ONLY: the list for VERSION, with the files of VERSION's
# add-on in the channel (or of the last one before it)
inputs_only() {
    local d="$W/inputs" pv img raw
    read -r pv img < <(python3 -I "$INPUTS_PY" previous "${ZIRAH_ADDON_REUSE:-/nonexistent}" "$NAME" "$VERSION" --or-same) || true
    raw=""
    [ -z "${img:-}" ] || raw=$(inputs_image "$ZIRAH_ADDON_REUSE" "$img")
    if [ -n "$raw" ]; then
        inputs_tree "$raw" "$d/tree.txt" || { echo "Couldn't read $raw" >&2; exit 1; }
        echo "tree=$d/tree.txt" >> "$d/meta"
    fi
    python3 -I "$INPUTS_PY" make "$d/meta" > "$ZIRAH_ADDON_INPUTS_ONLY"
    echo "Inputs of $NAME for $VERSION ($([ -n "$raw" ] && echo "files of $img" || echo "no add-on to take its files from")): $ZIRAH_ADDON_INPUTS_ONLY"
    exit 0
}

# Reuse: the same list as the last release's add-on in the channel, and that
# add-on is right for this version (level, chip, kernel, today's keys), so
# it's carried over. Exit 0 carried over, 3 to build it.
inputs_reuse() {
    local d="$W/inputs" ch=$ZIRAH_ADDON_REUSE pv img raw rel want rh fp ml
    read -r pv img < <(python3 -I "$INPUTS_PY" previous "$ch" "$NAME" "$VERSION") || true
    [ -n "${pv:-}" ] || inputs_fail "No earlier $NAME in ${ch#"$ROOT"/}"
    [ -f "$ch/addon-${NAME}_$pv.inputs" ] || inputs_fail "No inputs list for $NAME $pv (built before lists were kept)"
    raw=$(inputs_image "$ch" "$img")
    [ -n "$raw" ] || inputs_fail "$pv's add-on files ($img) aren't in ${ch#"$ROOT"/}"
    inputs_tree "$raw" "$d/tree.txt" || inputs_fail "Couldn't read ${raw#"$ROOT"/}"
    echo "tree=$d/tree.txt" >> "$d/meta"
    python3 -I "$INPUTS_PY" make "$d/meta" > "$d/inputs.txt" || inputs_fail "Couldn't list $NAME's inputs"
    if ! python3 -I "$INPUTS_PY" same "$ch/addon-${NAME}_$pv.inputs" "$d/inputs.txt" > "$d/same.txt"; then
        echo "Inputs of $NAME changed since $pv:"
        cat "$d/same.txt"
        exit 3
    fi
    # The same inputs. The add-on itself must still be right for this version:
    # its image the one the .json describes, made for this level, chip and
    # kernel, and signed with the keys this version's add-ons are signed with
    # (scripts/publish.sh checks all of it again, release keys and all)
    [ "$(cat "$d/tree.txt.sha256")" = "$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["rawSha256"])' "$ch/addon-${NAME}_$pv.json")" ] \
        || inputs_fail "${raw#"$ROOT"/} isn't the image addon-${NAME}_$pv.json describes"
    rel="$d/tree.txt.release"
    for want in "ID=zirah" "SYSEXT_LEVEL=$LEVEL" "ARCHITECTURE=$ARCH" "ZIRAH_ADDON_NAME=$NAME"; do
        grep -qx "$want" "$rel" || inputs_fail "$NAME $img's extension-release lacks $want"
    done
    if [ -n "$DKMS_PACKAGES" ]; then
        grep -qx "ZIRAH_ADDON_KERNEL=$KVER" "$rel" || inputs_fail "$NAME $img's modules aren't for $KVER"
    fi
    rh=$(sed -n 's/.*"rootHash" *: *"\([0-9a-f]*\)".*/\1/p' "$d/tree.txt.sig")
    fp=$(sed -n 's/.*"certificateFingerprint" *: *"\([0-9a-f]*\)".*/\1/p' "$d/tree.txt.sig")
    [ -n "$rh" ] && [ "$fp" = "$(openssl x509 -in "$CRT" -outform DER | sha256sum | cut -d' ' -f1)" ] \
        || inputs_fail "$NAME $img isn't signed with this version's Secure Boot key"
    printf '%s' "$rh" > "$d/rh"
    sed -n 's/.*"signature" *: *"\([A-Za-z0-9+\/=]*\)".*/\1/p' "$d/tree.txt.sig" | base64 -d > "$d/rs" 2> /dev/null || true
    openssl smime -verify -binary -inform DER -in "$d/rs" -content "$d/rh" -nointern -certfile "$CRT" -CAfile "$CRT" -purpose any -out /dev/null > /dev/null 2>&1 \
        || inputs_fail "$NAME $img's root hash signature doesn't verify"
    if [ "$MLKEY" != none ]; then
        ml=$(sed -n 's/.*"zirahMlDsa65" *: *"\([A-Za-z0-9+\/=]*\)".*/\1/p' "$d/tree.txt.sig")
        printf '%s' "$ml" | base64 -d > "$d/ml" 2> /dev/null || true
        openssl pkey -in "$MLKEY" -pubout -passin pass: > "$d/ml.pub" 2> /dev/null
        [ -n "$ml" ] && openssl pkeyutl -verify -pubin -inkey "$d/ml.pub" -rawin -in "$d/rh" -sigfile "$d/ml" -pkeyopt context-string:zirah-addon > /dev/null 2>&1 \
            || inputs_fail "$NAME $img's ML-DSA signature isn't this version's key's"
    fi
    # Carried over: this version's .json names those files, with its list
    python3 -I "$INPUTS_PY" carry "$ch/addon-${NAME}_$pv.json" "$DEST/addon-${NAME}_$VERSION.json" "$VERSION" "$LEVEL" "$KVER" \
        || inputs_fail "Couldn't write addon-${NAME}_$VERSION.json"
    cp "$d/inputs.txt" "$DEST/addon-${NAME}_$VERSION.inputs"
    rm -f "$DEST/addon-${NAME}_$VERSION.raw" "$DEST/addon-${NAME}_$VERSION.raw.xz" "$DEST/addon-${NAME}_$VERSION.raw.pieces"
    # (debian-check: the Debian packages it carries, as a build writes them)
    if [ -z "${ZIRAH_ADDON_OUT:-}" ] && [ -f "$d/sim-p.txt" ]; then
        mkdir -p "$ROOT/out/$TARGET/packages"
        python3 -I "$INPUTS_PY" record "$d/show.txt" "$d/sim-p.txt" > "$ROOT/out/$TARGET/packages/addon-${NAME}_$VERSION.txt"
    fi
    if [ -z "${ZIRAH_ADDON_OUT:-}" ]; then
        ${UPD_ENV[@]+"${UPD_ENV[@]}"} "$ROOT/scripts/update-set.sh" sign "$TARGET" "$VERSION" > /dev/null
    fi
    echo "Add-on $NAME for $VERSION: its inputs are the same as $pv's, so it's carried over without building (the files of $img)"
    exit 0
}

# After a build: the list, with the add-on's own files, beside it (a list
# that can't be made never stops the build: the next version builds it again)
inputs_record() {
    [ -n "$INPUTS_PRE" ] || return 0
    inputs_record_list || {
        rm -f "$DEST/addon-${NAME}_$VERSION.inputs.new" "$DEST/addon-${NAME}_$VERSION.inputs"
        echo "  (no inputs list: the next version builds it again)"
    }
}

inputs_record_list() {
    local d="$W/inputs" rec
    python3 -I "$INPUTS_PY" tree "$W/tree" > "$d/tree.txt" || return 1
    echo "tree=$d/tree.txt" >> "$d/meta"
    # The packages apt really installed must be the ones it said it would
    # (else the list can't be trusted: unsure, so the next version is built)
    rec="$ROOT/out/$TARGET/packages/addon-${NAME}_$VERSION.txt"
    if [ -z "${ZIRAH_ADDON_OUT:-}" ] && [ -f "$d/sim-p.txt" ] && [ -f "$rec" ]; then
        if ! python3 -I "$INPUTS_PY" record "$d/show.txt" "$d/sim-p.txt" | cmp -s - "$rec"; then
            sed -i 's/^unsure=\(.*\)$/unsure=\1;apt installed other packages than it said it would/' "$d/meta" || return 1
            echo "  (apt installed other packages than its plan: the inputs list says unsure)"
        fi
    fi
    python3 -I "$INPUTS_PY" make "$d/meta" > "$DEST/addon-${NAME}_$VERSION.inputs.new" || return 1
    mv "$DEST/addon-${NAME}_$VERSION.inputs.new" "$DEST/addon-${NAME}_$VERSION.inputs"
}
