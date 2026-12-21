#!/usr/bin/env bash
# Zirah's update files (sealed Zirah): what systemd-sysupdate on a Zirah
# computer downloads (mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/sysupdate.d).
# Runs inside the build VM, as root (scripts/build.sh calls it after a sealed
# build; run it by hand to publish).
#
#   update-set.sh make TARGET VERSION [--security] [--note KIND:TITLE:TEXT]...
#       out/TARGET/updates/VERSION/: /usr, its verity hashes and their
#       signature (the partition files mkosi split out, xz-compressed), the
#       UKI (.efi.xz), zirah_VERSION.json (size, security fix, what's new),
#       SHA256SUMS, SHA256SUMS.gpg and SHA256SUMS.mldsa. For smaller updates
#       (docs/design.md, "Smaller updates") /usr and the UKI are there plain
#       as well, each with its piece list (.pieces, scripts/pieces.py): a
#       computer downloads only the pieces it doesn't have, as byte ranges.
#   update-set.sh publish TARGET VERSION CHANNEL
#       Adds VERSION to out/TARGET/updates/CHANNEL/ (stable or beta), the
#       folder a server serves (BaseURL/CHANNEL/; it must answer byte ranges:
#       scripts/range-server.py), writes what each version costs to download
#       from each earlier one (zirah-sizes.json) and signs its SHA256SUMS.
#   update-set.sh withdraw TARGET VERSION CHANNEL
#       Takes VERSION out of that channel again.
#   update-set.sh sign TARGET VERSION
#       Signs out/TARGET/updates/VERSION/'s SHA256SUMS again (after
#       scripts/build-addon.sh added a system add-on to it).
#   update-set.sh withdraw-addon TARGET VERSION CHANNEL NAME
#       Takes only the add-on NAME for VERSION out of that channel (an update
#       whose add-on isn't ready yet: the computers that have the add-on wait
#       for it before they switch).
#
# System add-ons (docs/design.md, "System add-ons") travel with their version:
# addon-NAME_VERSION.raw.xz and addon-NAME_VERSION.json in the same folder,
# listed in the same signed SHA256SUMS; publish adds them with the version.
#
# Every SHA256SUMS gets two signatures (docs/design.md, "Release builds, keys
# and publishing"): SHA256SUMS.gpg (GnuPG, ed25519), which systemd-sysupdate
# checks, and SHA256SUMS.mldsa (ML-DSA-65, context "zirah-updates"), which
# zirah-updated checks as well before a version may start.
#
# Signing uses Zirah's DEVELOPMENT keys, mkosi/mkosi.profiles/sealed/
# updates-signing.key and mldsa-signing.key (made by scripts/build.sh, never
# committed); their public parts are what the image trusts
# (mkosi.extra/usr/lib/systemd/import-pubring.gpg and
# mkosi.extra/usr/lib/zirah/mldsa.d/zirah.pem). A release build
# (scripts/build.sh … --release) passes its own keys, which it keeps on a
# tmpfs: ZIRAH_UPDATES_KEY, ZIRAH_MLDSA_KEY and ZIRAH_GNUPG_TMP (where the
# throwaway keyring goes); release folders (out/*-release*/) refuse the
# development keys, and are published with scripts/publish.sh, not here.
# ZIRAH_MKOSI_OUTPUT: where mkosi's output is (default /var/tmp/ferrix/TARGET/mkosi.output).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KEY="${ZIRAH_UPDATES_KEY:-$ROOT/mkosi/mkosi.profiles/sealed/updates-signing.key}"
MLKEY="${ZIRAH_MLDSA_KEY:-$ROOT/mkosi/mkosi.profiles/sealed/mldsa-signing.key}"
cmd="${1:-}"; target="${2:-}"; version="${3:-}"
[ -n "$cmd" ] && [ -n "$target" ] && [ -n "$version" ] || { sed -n '2,45p' "$0" >&2; exit 1; }
[[ "$version" =~ ^[0-9]+(\.[0-9]+)*$ ]] || { echo "Version: digits and dots, like 0.1.1" >&2; exit 1; }
UPDATES="$ROOT/out/$target/updates"
# --- release ---
case "$target" in
    *-release|*-release-test)
        [ -n "${ZIRAH_UPDATES_KEY:-}" ] && [ -n "${ZIRAH_MLDSA_KEY:-}" ] \
            || { echo "out/$target is a release folder: it's signed only with the release keys (scripts/build.sh … --release)" >&2; exit 1; }
        case "$cmd" in publish|withdraw|withdraw-addon) echo "Release versions are published with scripts/publish.sh" >&2; exit 1 ;; esac ;;
esac
# --- end release ---

# SHA256SUMS of a folder's update files, signed (detached, binary) with the
# update key in a throwaway keyring
sign_folder() {
    local dir="$1" home
    (cd "$dir" && find . -maxdepth 1 -type f \( -name 'zirah_*.xz' -o -name 'zirah_*.json' -o -name 'addon-*.xz' -o -name 'addon-*.json' \
                                                -o -name 'zirah_*.raw' -o -name 'zirah_*.efi' -o -name 'addon-*.raw' -o -name '*.pieces' \
                                                -o -name 'zirah-sizes.json' \) -printf '%f\n' | sort \
        | xargs -r sha256sum > SHA256SUMS.new && mv SHA256SUMS.new SHA256SUMS)
    home=$(mktemp -d -p "${ZIRAH_GNUPG_TMP:-/tmp}"); chmod 700 "$home"
    gpg --homedir "$home" --batch --quiet --import "$KEY"
    gpg --homedir "$home" --batch --yes --detach-sign --output "$dir/SHA256SUMS.gpg" "$dir/SHA256SUMS"
    gpgconf --homedir "$home" --kill all 2>/dev/null || true
    rm -rf "$home"
    # The post-quantum signature beside it (ML-DSA-65; the context string
    # keeps it from being taken for an add-on's signature)
    [ -s "$MLKEY" ] || { echo "No ML-DSA key $MLKEY (a sealed scripts/build.sh makes the development one)" >&2; exit 1; }
    openssl pkeyutl -sign -inkey "$MLKEY" -rawin -in "$dir/SHA256SUMS" -out "$dir/SHA256SUMS.mldsa.new" \
        -pkeyopt context-string:zirah-updates
    mv "$dir/SHA256SUMS.mldsa.new" "$dir/SHA256SUMS.mldsa"
}

case "$cmd" in
make)
    shift 3
    security=false; notes=()
    while [ $# -gt 0 ]; do
        case "$1" in
            --security) security=true ;;
            --note) notes+=("$2"); shift ;;
            *) echo "Unknown option $1" >&2; exit 1 ;;
        esac
        shift
    done
    OUTPUT="${ZIRAH_MKOSI_OUTPUT:-/var/tmp/ferrix/$target/mkosi.output}"
    dest="$UPDATES/$version"
    rm -rf "$dest"; mkdir -p "$dest"
    n=0
    # /usr also as .xz only up to the stepping stone (scripts/release.conf;
    # ZIRAH_USR_XZ=0 or 1 decides instead): computers too old for the piece
    # list find a new version by that file alone. With no stone, plain only.
    stone=$(sed -n 's/^SteppingStone=[[:space:]]*//p' "$ROOT/scripts/release.conf" 2> /dev/null | tail -n 1 | tr -d '[:space:]')
    usr_xz=1
    if [ -n "${ZIRAH_USR_XZ:-}" ]; then
        usr_xz=$ZIRAH_USR_XZ
    elif [ -z "$stone" ] || [ "$(printf '%s\n%s\n' "$version" "$stone" | sort -V | tail -n 1)" != "$stone" ]; then
        usr_xz=0
    fi
    # The partition files: zirah_<version>.usr-<arch>[-verity[-sig]].<uuid>.raw
    # (repart's SplitName=%t.%U); the UUID in the name is the partition's,
    # which sysupdate gives the partition it writes.
    for f in "$OUTPUT/zirah_$version".usr-*.raw; do
        [ -f "$f" ] || continue
        n=$((n + 1))
        case "$f" in *-verity.*|*-verity-sig.*) ;; *) [ "$usr_xz" = 1 ] || continue ;; esac
        xz -T0 -3 -c "$f" > "$dest/$(basename "$f").xz"
    done
    [ "$n" = 3 ] || { echo "Expected 3 partition files for $version in $OUTPUT, found $n" >&2; exit 1; }
    [ -f "$OUTPUT/zirah_$version.efi" ] || { echo "No UKI zirah_$version.efi in $OUTPUT" >&2; exit 1; }
    xz -T0 -3 -c --check=crc64 "$OUTPUT/zirah_$version.efi" > "$dest/zirah_$version.efi.xz"
    # Smaller updates: /usr and the start file plain too, each with its piece
    # list (the verity data and its signature always come whole). /usr's
    # partition is 4 GiB and its erofs about 1.5 GB: the plain file stops at
    # its last piece that isn't zeros (--trim; the list says how long the whole
    # partition is, and the computer adds the zeros back before writing it)
    for f in "$OUTPUT/zirah_$version".usr-*.raw "$OUTPUT/zirah_$version.efi"; do
        case "$f" in *-verity.*|*-verity-sig.*) continue ;; esac
        case "$f" in
            *.usr-*) cp --sparse=always "$f" "$dest/$(basename "$f")"
                     python3 -I "$ROOT/scripts/pieces.py" make --trim "$dest/$(basename "$f")" > /dev/null ;;
            *)       cp --sparse=never "$f" "$dest/$(basename "$f")"
                     python3 -I "$ROOT/scripts/pieces.py" make "$dest/$(basename "$f")" > /dev/null ;;
        esac
    done
    # The whole download, for Control Panel: every .xz, and /usr plain when
    # it doesn't come as .xz (what a computer whose pieces didn't check out
    # downloads)
    size=$(du -cb "$dest"/*.xz | tail -1 | cut -f1)
    if [ "$usr_xz" != 1 ]; then
        for f in "$dest/zirah_$version".usr-*.raw; do
            case "$f" in *-verity.*|*-verity-sig.*) continue ;; esac
            size=$((size + $(stat -c %s "$f")))
        done
    fi
    # The start file's SHA-256 as it lands on the ESP (uncompressed): with it
    # in this signed list zirah-updated checks the start file systemd-sysupdate
    # wrote against both signatures (it pins /usr through usrhash=)
    ukisum=$(sha256sum "$OUTPUT/zirah_$version.efi" | cut -d' ' -f1)
    # What the update is, for Control Panel: its download size, whether it
    # carries a security fix, and what's new (KIND is security, feature or fixes)
    {
        printf '{"version":"%s","size":%s,"security":%s,"built":%s,"ukiSha256":"%s","notes":[' "$version" "$size" "$security" "$(date +%s)" "$ukisum"
        first=1
        for note in ${notes[@]+"${notes[@]}"}; do
            IFS=: read -r kind title text <<< "$note"
            [ $first = 1 ] || printf ','
            first=0
            printf '{"kind":"%s","title":"%s","text":"%s"}' "$kind" "${title//\"/\\\"}" "${text//\"/\\\"}"
        done
        printf ']}\n'
    } > "$dest/zirah_$version.json"
    python3 -c 'import json,sys; json.load(open(sys.argv[1]))' "$dest/zirah_$version.json"
    sign_folder "$dest"
    echo "Update set $version: $(du -sh "$dest" | cut -f1) in out/$target/updates/$version/"
    ;;
sign)
    [ -d "$UPDATES/$version" ] || { echo "No update set $version" >&2; exit 1; }
    sign_folder "$UPDATES/$version"
    echo "Signed out/$target/updates/$version/SHA256SUMS: $(grep -c . "$UPDATES/$version/SHA256SUMS") files"
    ;;
withdraw-addon)
    channel="${4:-}"; name="${5:-}"
    case "$channel" in stable|beta) ;; *) echo "Channel: stable or beta" >&2; exit 1 ;; esac
    [[ "$name" =~ ^[a-z0-9-]+$ ]] || { echo "Add-on name: lower-case letters, digits and -" >&2; exit 1; }
    dir="$UPDATES/$channel"
    rm -f "$dir/addon-${name}_$version".json
    # (its files too, unless a later version's .json still names them)
    python3 -I "$ROOT/scripts/pieces.py" tidy "$dir" > /dev/null
    python3 -I "$ROOT/scripts/pieces.py" sizes "$dir" > /dev/null
    sign_folder "$dir"
    echo "$channel no longer offers the add-on $name for $version"
    ;;
publish|withdraw)
    channel="${4:-}"
    case "$channel" in stable|beta) ;; *) echo "Channel: stable or beta" >&2; exit 1 ;; esac
    dir="$UPDATES/$channel"
    mkdir -p "$dir"
    # (add-on files a later version's .json still names stay: scripts/pieces.py)
    python3 -I "$ROOT/scripts/pieces.py" withdraw "$dir" "$version" > /dev/null
    if [ "$cmd" = publish ]; then
        [ -d "$UPDATES/$version" ] || { echo "No update set $version (update-set.sh make first)" >&2; exit 1; }
        for f in "$UPDATES/$version"/zirah_* "$UPDATES/$version"/addon-*; do
            [ -f "$f" ] || continue
            rm -f "$dir/$(basename "$f")"
            ln "$f" "$dir/" 2>/dev/null || cp "$f" "$dir/"
        done
        # As scripts/publish.sh add: unchanged add-ons carried over, small ones .xz only
        stone=$(sed -n 's/^SteppingStone=[[:space:]]*//p' "$ROOT/scripts/release.conf" 2> /dev/null | tail -n 1 | tr -d '[:space:]')
        python3 -I "$ROOT/scripts/pieces.py" carry "$dir" "$version" "$stone" 20000000
    fi
    # What each version costs to download from each earlier one in the channel
    # (Control Panel shows it before downloading, also on a metered connection)
    python3 -I "$ROOT/scripts/pieces.py" sizes "$dir" > /dev/null
    sign_folder "$dir"
    echo "$channel now offers: $(find "$dir" -name 'zirah_*.efi.xz' -printf '%f\n' | sed 's/^zirah_//; s/\.efi\.xz$//' | sort -V | paste -sd' ')"
    ;;
*) sed -n '2,45p' "$0" >&2; exit 1 ;;
esac
