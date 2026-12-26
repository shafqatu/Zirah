#!/bin/bash
# The memory checker's run (0.9.8): Zirah's programs and tests built with
# AddressSanitizer + UndefinedBehaviorSanitizer, then
#   1. every test program (as make tests runs them), and
#   2. every program opened and closed again: started offscreen, each with a
#      home, session bus and runtime folder of its own and NO network, asked
#      after a few seconds to quit as when a person closes it (scripts/asan/
#      quit.cpp), and any memory fault it hit on the way reported.
# Run it from the checkout on the Mac:  out/vm-slot.sh "$PWD/scripts/asan-check.sh" [tests|apps|all]
# (make asan-check). The build folder is /var/tmp/ferrix-dev-asan in the VM;
# its programs never go into a test machine or an image.
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WHAT=${1:-all}
DIR=${ZIRAH_ASAN_DIR:-/var/tmp/ferrix-dev-asan}
JOBS=${ZIRAH_JOBS:-4}
# (no vptr check: it needs the type information of Qt's private classes,
# which Qt doesn't export, so the shell, greeter and Passwords wouldn't link)
SAN="-fsanitize=address,undefined -fno-sanitize=vptr -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
export CXXFLAGS="$SAN" CFLAGS="$SAN" LDFLAGS="-fsanitize=address,undefined"
export ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:abort_on_error=1:detect_stack_use_after_return=1:check_initialization_order=1:strict_init_order=1:verify_asan_link_order=0
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
failed=0

# Every program first (-k 0: one that doesn't build is named, not a stop),
# so the tests that start one (Clocks' agent) find it. The static helpers
# (box doors, browser shim) can't take the memory checker and are left out.
echo "== Building everything with the memory checker in $DIR"
if [ ! -f "$DIR/build.ninja" ]; then ZIRAH_DEV_DIR="$DIR" ZIRAH_JOBS="$JOBS" "$ROOT/scripts/dev.sh" --in-vm compile src/ui > /dev/null 2>&1 || true; fi
(cd "$DIR" && nice ninja --quiet -k 0 -j "$JOBS" > "$DIR/asan-build.log" 2>&1) ||
    echo "   not built with the memory checker: $(grep '^FAILED:' "$DIR/asan-build.log" | sed 's|.*/||' | paste -sd' ')"

if [ "$WHAT" = tests ] || [ "$WHAT" = all ]; then
    echo "== The test programs, with the memory checker"
    # dev.sh's own test run, in a build folder of its own: its first set-up
    # takes the flags above (cmake reads CXXFLAGS once, at the start)
    # (Passwords' tests need a keyring with test hooks, built in a folder of
    # dev.sh's own without these flags: left to make tests)
    mapfile -t names < <(cd "$DIR" 2>/dev/null && ninja -t targets all | sed -n 's/^zirah-\([a-z0-9-]*\)-tests: .*/\1/p' | sort -u | grep -vx passwords)
    ZIRAH_DEV_DIR="$DIR" ZIRAH_JOBS="$JOBS" "$ROOT/scripts/dev.sh" --in-vm tests "${names[@]}" || failed=1
fi

if [ "$WHAT" = apps ] || [ "$WHAT" = all ]; then
    echo "== Every program opened and closed, with the memory checker"
    quit="$DIR/asan-quit.so"
    g++ -shared -fPIC -O1 -o "$quit" "$ROOT/scripts/asan/quit.cpp" $(pkg-config --cflags --libs Qt6Core) || exit 1
    out="$DIR/asan-apps"; rm -rf "$out"; mkdir -p "$out"
    asan=$(gcc -print-file-name=libasan.so)
    mapfile -t progs < <(find "$DIR" -path "$DIR/qtpriv" -prune -o -path "$DIR/asan-apps" -prune -o \
        -type f -perm -u+x -name 'zirah-*' ! -name '*-tests' ! -name '*.so*' -print | sort)
    echo "   ${#progs[@]} programs"
    one() {
        local bin=$1 n home r
        n=$(basename "$bin"); home=$(mktemp -d)
        # No network for any of them (a new network namespace with only "lo"),
        # as this user, not root. And a process namespace of its own: what it
        # leaves running is named (exit 126) and then goes with it (sh is
        # the namespace's first process), never kept running for hours in
        # the VM (zirah-desktop-keeper's child, 26 Dec 2026). What is ending
        # anyway gets 3 s first (dbus-run-session only asks its bus to go)
        # (the memory checker and the quit helper go into the program only,
        # not into sh, timeout or dbus-run-session: the helper asks one
        # without Qt to quit with SIGTERM)
        (cd "$home" && sudo -n unshare -n -p -f --kill-child --mount-proc setpriv --reuid="$(id -u)" --regid="$(id -g)" --init-groups -- \
            env HOME="$home" XDG_RUNTIME_DIR="$home" QT_QPA_PLATFORM=offscreen \
                sh -c 'timeout -s KILL 30 dbus-run-session -- env ZIRAH_QUIT_AFTER_MS=4000 LD_PRELOAD="$1" \
                        ASAN_OPTIONS="$2" UBSAN_OPTIONS="$3" "$0"; r=$?
                    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do left=
                        for p in /proc/[0-9]*; do [ "${p#/proc/}" = 1 ] && continue; c= s=
                            { while read -r k v; do case $k in Name:) c=$v;; State:) s=$v; break;; esac; done < "$p/status"; } 2>/dev/null
                            case $s in Z*|"") ;; *) left="$left $c";; esac; done
                        [ -z "$left" ] && break; sleep 0.2; done
                    [ -z "$left" ] || { echo "== left running:$left" >&2; r=126; }; exit $r' \
                "$bin" "$asan:$quit" "$ASAN_OPTIONS:log_path=$out/$n.asan" "$UBSAN_OPTIONS:log_path=$out/$n.ubsan") > "$out/$n.log" 2>&1 < /dev/null
        r=$?
        echo "$r" > "$out/$n.exit"
        rm -rf "$home"
    }
    for bin in "${progs[@]}"; do
        while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n || true; done
        one "$bin" &
    done
    wait
    bad=0
    for bin in "${progs[@]}"; do
        n=$(basename "$bin")
        if compgen -G "$out/$n.asan*" > /dev/null || compgen -G "$out/$n.ubsan*" > /dev/null; then
            bad=$((bad + 1))
            echo "   FAULT  $n: $(cat "$out/$n".asan* "$out/$n".ubsan* 2>/dev/null | grep -m1 -e 'ERROR: AddressSanitizer' -e 'runtime error' | cut -c1-150)"
        elif [ "$(cat "$out/$n.exit")" = 125 ]; then
            echo "   slow   $n: still there 15 s after it was asked to quit"
        elif [ "$(cat "$out/$n.exit")" = 126 ]; then
            echo "   left   $n: left$(sed -n 's/^== left running://p' "$out/$n.log" | tail -1) running after it ended"
        fi
    done
    echo "   $bad of ${#progs[@]} programs hit a memory fault; logs in $out"
    [ "$bad" = 0 ] || failed=1
fi
exit $failed
