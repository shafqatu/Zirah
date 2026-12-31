#!/usr/bin/env bash
# GitHub releases for scripts/release.sh (docs/design.md, "One command for a
# release"): uploads that survive a slow or broken connection, checked by
# GitHub's own SHA-256 of each file. Nothing is ever deleted here.
#
#   release-github.sh have TAG              what TAG has: "name sha256:…" lines
#   release-github.sh send TAG DIR [REGEX] [MINBYTES]
#                                           the files DIR/SHA256SUMS names (matching
#                                           REGEX, at least MINBYTES) that TAG lacks
#                                           or has with another digest (not the lists;
#                                           not a file of 2 GiB or more, which GitHub
#                                           can't take: the mirror has it)
#   release-github.sh lists TAG DIR         SHA256SUMS.gpg and .mldsa, then SHA256SUMS
#                                           (from then on computers see what it names)
#   release-github.sh missing TAG DIR       the files of DIR/SHA256SUMS TAG lacks
#   release-github.sh unlisted TAG DIR      what TAG has that DIR/SHA256SUMS doesn't name
#   release-github.sh channel TAG ARCH CH   makes the channel's release if it isn't there
#                                           (never "Latest")
#   release-github.sh commit COMMIT         is COMMIT on GitHub? (a release's source)
#   release-github.sh draft TAG COMMIT TITLE NOTES
#                                           a draft release TAG at COMMIT, if there's none
#   release-github.sh serves TAG DIR        does TAG's download address give DIR's SHA256SUMS?
#   release-github.sh publish TAG           the draft goes public, as Latest
#
# ZIRAH_REPO: OWNER/NAME (shafqatu/Zirah). ZIRAH_FAKE_GITHUB=FOLDER: nothing
# goes to GitHub; FOLDER/TAG/ stands for each release (scripts/release.sh --test).
set -uo pipefail
REPO=${ZIRAH_REPO:-shafqatu/Zirah}
FAKE=${ZIRAH_FAKE_GITHUB:-}
cmd=${1:-}; shift || true

sha() { shasum -a 256 "$1" | cut -c1-64; }
size() { stat -f %z "$1"; }
GITHUB_MAX=2147483647   # GitHub's largest release file (under 2 GiB); bigger ones: the mirror only

# --- the stand-in (--test)
fake_have() {
    local f
    [ -d "$FAKE/$1" ] || return 0
    for f in "$FAKE/$1"/*; do
        [ -f "$f" ] || continue
        case "$f" in *.sha256) continue ;; esac
        # the digest as GitHub keeps it, worked out once per file
        [ "$f.sha256" -nt "$f" ] 2> /dev/null || sha "$f" > "$f.sha256"
        echo "$(basename "$f") sha256:$(cat "$f.sha256")"
    done
}
fake_up() {   # TAG FILE
    mkdir -p "$FAKE/$1"
    cp -c "$2" "$FAKE/$1/$(basename "$2")" 2> /dev/null || cp "$2" "$FAKE/$1/$(basename "$2")"
}

# --- GitHub
release_id() {
    gh api "repos/$REPO/releases?per_page=100" --jq ".[] | select(.tag_name == \"$1\") | .id" < /dev/null
}
have() {   # TAG -> "name sha256:…" of what GitHub keeps (drafts too)
    [ -n "$FAKE" ] && { fake_have "$1"; return 0; }
    local id i
    for i in $(seq 1 60); do
        if id=$(release_id "$1") && [ -n "$id" ] \
            && gh api --paginate "repos/$REPO/releases/$id/assets?per_page=100" \
                --jq '.[] | select(.state == "uploaded") | "\(.name) \(.digest // "-")"' < /dev/null; then
            return 0
        fi
        echo "  no answer from GitHub about $1, again in a minute" >&2; sleep 60
    done
    return 1
}
digest() {   # TAG NAME -> sha256:… as GitHub keeps it
    have "$1" 2> /dev/null | awk -v n="$2" '$1 == n { print $2 }'
}
# How many bytes PID has sent (macOS's nettop; nothing when it can't tell)
sent_by() { nettop -P -L 1 -p "$1" -J bytes_out -x 2> /dev/null | awk -F, 'NR == 2 && $2 ~ /^[0-9]+$/ { print $2 }'; }
up() {   # TAG FILE: one file, for as long as it keeps moving (120 tries)
    [ -n "$FAKE" ] && { fake_up "$1" "$2"; return; }
    local tag=$1 f=$2 want cap i pid waited rc name b last still sz
    name=$(basename "$f")
    want=$(sha "$f")
    sz=$(size "$f")
    # A try ends when nothing more went out for 10 minutes; at the latest
    # after 1 Mbit/s's time (2 Mbit/s's when nettop can't tell). A fixed
    # 8 Mbit/s's cut slow lines off unfinished, each try from the start
    # again, and none ever finished (1 Jan 2027: 11 Mbit/s up, three at once)
    for i in $(seq 1 120); do
        gh release upload "$tag" "$f" --repo "$REPO" --clobber < /dev/null > /dev/null 2>&1 & pid=$!
        waited=0 last=0 still=0 cap=$(( 600 + sz / 125000 ))
        while kill -0 $pid 2> /dev/null; do
            sleep 5; waited=$((waited + 5))
            [ $((waited % 60)) -eq 0 ] || { [ $waited -ge $cap ] && { kill $pid 2> /dev/null; break; }; continue; }
            b=$(sent_by $pid)
            if [ -z "$b" ]; then cap=$(( 300 + sz / 250000 ))
            elif [ "$b" -gt "$last" ]; then last=$b; still=0
            else still=$((still + 60)); fi
            # GitHub sometimes keeps a finished upload's answer for minutes:
            # once it's all sent (or nettop can't tell), look at GitHub's copy,
            # and go on once it's whole
            if { [ -z "$b" ] || [ "$b" -ge "$sz" ]; } && [ "$(digest "$tag" "$name")" = "sha256:$want" ]; then
                kill $pid 2> /dev/null; wait $pid 2> /dev/null
                echo "  $name: GitHub has it whole (no answer came)"; return 0
            fi
            [ $still -ge 600 ] && { echo "  $name: nothing went out for 10 minutes $(date +%T)"; kill $pid 2> /dev/null; break; }
            [ $waited -ge $cap ] && { kill $pid 2> /dev/null; break; }
        done
        wait $pid 2> /dev/null; rc=$?
        [ $rc -eq 0 ] && return 0
        [ "$(digest "$tag" "$name")" = "sha256:$want" ] && { echo "  $name: GitHub has it whole"; return 0; }
        echo "  try $i failed: $name $(date +%T)"; sleep 60
    done
    return 1
}
# Big files go up side by side, ZIRAH_UPLOAD_JOBS (4) at once: one connection
# to GitHub got about 3 Mbit/s of a line that took 11 with three (1 Jan 2027)
BIG=100000000
JOBS=${ZIRAH_UPLOAD_JOBS:-4}
alive() { local c=0 p; for p in "$@"; do kill -0 "$p" 2> /dev/null && c=$((c + 1)); done; echo $c; }
send() {   # TAG DIR [REGEX] [MINBYTES]
    local t=$1 d=$2 pat=${3:-.} min=${4:-0} h n=0 bad=0 sum f k pids=() names=()
    [ -f "$d/SHA256SUMS" ] || { echo "No $d/SHA256SUMS" >&2; return 1; }
    h=$(have "$t") || return 1
    while read -r sum f; do
        f=${f#\*}
        [[ $f =~ $pat ]] || continue
        case "$f" in SHA256SUMS*) continue ;; esac
        [ "$(size "$d/$f")" -ge "$min" ] || continue
        if [ "$(size "$d/$f")" -gt $GITHUB_MAX ]; then echo "  $t: $f is 2 GiB or more: on the mirror only"; continue; fi
        # (not printf | grep -q: with pipefail, grep stopping at an early line
        # of a list over a pipe's 64 KiB kills printf, and a file it has reads
        # as missing; a channel's list passed 64 KiB in 0.9.12)
        grep -qxF "$f sha256:$sum" <<< "$h" && continue
        if [ "$(size "$d/$f")" -ge $BIG ]; then
            while [ "$(alive ${pids[@]+"${pids[@]}"})" -ge "$JOBS" ]; do sleep 5; done
            echo "  $t: $f ($(( $(size "$d/$f") / 1000000 )) MB) $(date +%T)"
            up "$t" "$d/$f" < /dev/null & pids+=($!); names+=("$f")
            continue
        fi
        up "$t" "$d/$f" || { echo "FAILED to upload $f to $t"; bad=1; continue; }
        n=$((n + 1)); [ $((n % 25)) -eq 0 ] && echo "  $n sent $(date +%T)"
    done < "$d/SHA256SUMS"
    for k in ${pids[@]+"${!pids[@]}"}; do
        if wait "${pids[$k]}"; then n=$((n + 1)); else echo "FAILED to upload ${names[$k]} to $t"; bad=1; fi
    done
    echo "  $t: $n files sent $(date +%T)"
    return $bad
}
missing() {   # TAG DIR
    local h sum f
    h=$(have "$1") || return 1
    while read -r sum f; do
        f=${f#\*}
        [ "$(size "$2/$f")" -gt $GITHUB_MAX ] && continue   # the mirror's only
        grep -qxF "$f sha256:$sum" <<< "$h" || echo "$f"
    done < "$2/SHA256SUMS"
}

case "$cmd" in
have) have "$1" ;;
send) send "$@" ;;
missing) missing "$1" "$2" ;;
lists)
    t=$1 d=$2
    up "$t" "$d/SHA256SUMS.gpg" && up "$t" "$d/SHA256SUMS.mldsa" && up "$t" "$d/SHA256SUMS" ;;
unlisted)
    have "$1" | cut -d' ' -f1 | while read -r f; do
        case "$f" in SHA256SUMS*) continue ;; esac
        grep -q " \*\?$f\$" "$2/SHA256SUMS" || echo "$f"
    done ;;
channel)
    t=$1 arch=$2 ch=$3
    if [ -n "$FAKE" ]; then mkdir -p "$FAKE/$t"; exit 0; fi
    gh release view "$t" --repo "$REPO" > /dev/null 2>&1 < /dev/null && exit 0
    gh release create "$t" --repo "$REPO" --target main --latest=false --title "Zirah $arch $ch" \
        --notes "Zirah updates for $arch, channel $ch. Installed computers download from here." < /dev/null ;;
commit)
    if [ -n "$FAKE" ]; then git cat-file -e "$1^{commit}"; exit; fi
    gh api "repos/$REPO/commits/$1" --silent < /dev/null ;;
draft)
    t=$1 commit=$2 title=$3 notes=$4
    if [ -n "$FAKE" ]; then
        mkdir -p "$FAKE/$t"; [ -f "$FAKE/$t/.public" ] || printf 'draft\ncommit %s\ntitle %s\n' "$commit" "$title" > "$FAKE/$t/.draft"; exit 0
    fi
    if gh release view "$t" --repo "$REPO" > /dev/null 2>&1 < /dev/null; then
        [ "$(gh release view "$t" --repo "$REPO" --json isDraft --jq .isDraft < /dev/null)" = true ] \
            || { echo "$t is already public: not changed" >&2; exit 1; }
        exit 0
    fi
    gh release create "$t" --repo "$REPO" --draft --target "$commit" --title "$title" --notes-file "$notes" < /dev/null ;;
serves)
    t=$1 d=$2
    if [ -n "$FAKE" ]; then cmp -s "$FAKE/$t/SHA256SUMS" "$d/SHA256SUMS"; exit; fi
    # GitHub's downloads can give the list it had for a while after an
    # upload (x86-64-beta, 0.9.12: still the old one after 5 s): up to 5 min
    for i in $(seq 1 30); do
        sleep 10
        curl -fsSL "https://github.com/$REPO/releases/download/$t/SHA256SUMS" < /dev/null | cmp -s - "$d/SHA256SUMS" && exit 0
    done
    exit 1 ;;
publish)
    t=$1
    if [ -n "$FAKE" ]; then
        rm -f "$FAKE/$t/.draft"; date > "$FAKE/$t/.public"; ln -sfn "$t" "$FAKE/latest"; exit 0
    fi
    gh release edit "$t" --repo "$REPO" --draft=false --latest < /dev/null ;;
*) sed -n '2,25p' "$0" >&2; exit 2 ;;
esac
