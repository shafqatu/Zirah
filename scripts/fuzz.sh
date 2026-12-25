#!/bin/bash
# Fuzz tests (src/fuzz): builds the fuzz-* programs with ASan + UBSan and runs
# each for a while, keeping any input that made one fail.
#
#   From the checkout on the Mac:  ../vm-slot.sh "$PWD/scripts/fuzz.sh" [SECONDS] [NAME…]
#   (make fuzz SECONDS=300 NAME=nearby-protocol does the same)
#
# With clang in the VM (clang-19), ZIRAH_FUZZ_ENGINE=libfuzzer uses libFuzzer
# (coverage-guided, far better); without it, gcc and src/fuzz/driver.cpp.
# Build folders: /var/tmp/ferrix-fuzz-<engine>; findings in its findings/<name>/.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SECONDS_EACH=${1:-120}
shift || true
ENGINE=${ZIRAH_FUZZ_ENGINE:-driver}
JOBS=${ZIRAH_JOBS:-6}
DIR=${ZIRAH_FUZZ_DIR:-/var/tmp/ferrix-fuzz-$ENGINE}
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g -O1"
cc=(); [ "$ENGINE" = libfuzzer ] && cc=(-DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19) && SAN="$SAN -fsanitize=fuzzer-no-link"
if [ ! -f "$DIR/build.ninja" ]; then
    echo "Setting up $DIR"
    mkdir -p "$DIR"
    cmake -G Ninja -S "$ROOT/src" -B "$DIR" -DCMAKE_BUILD_TYPE=RelWithDebInfo "${cc[@]}" \
        -DZIRAH_ONLY=fuzz -DZIRAH_HARDEN=OFF -DZIRAH_FUZZ_ENGINE="$ENGINE" \
        -DCMAKE_CXX_FLAGS="$SAN" -DCMAKE_C_FLAGS="$SAN" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" \
        > "$DIR/configure.log" 2>&1 || { tail -30 "$DIR/configure.log" >&2; exit 1; }
fi
(cd "$DIR" && cmake . > /dev/null && nice ninja --quiet -j "$JOBS" fuzz-all) || { echo "fuzz: the build failed" >&2; exit 1; }

export ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:allocator_may_return_null=0:max_allocation_size_mb=2048:handle_abort=1
# abort_on_error: a UBSan stop then goes through the driver's SIGABRT
# handler, which keeps the input (UBSan has no death callback of its own)
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:abort_on_error=1
export QT_QPA_PLATFORM=offscreen QT_LOGGING_RULES="*.debug=false;*.warning=false"
failed=0
while IFS='=' read -r name corpus; do
    [ -n "$name" ] || continue
    if [ $# -gt 0 ] && ! printf '%s\n' "$@" | grep -qx "$name"; then continue; fi
    out="$DIR/findings/$name"; mkdir -p "$out"
    log="$out/last-run.log"
    echo "== fuzz-$name for ${SECONDS_EACH} s"
    if [ "$ENGINE" = libfuzzer ]; then
        work="$DIR/corpus/$name"; mkdir -p "$work"
        "$DIR/fuzz/fuzz-$name" -max_total_time="$SECONDS_EACH" -timeout=10 -rss_limit_mb=2048 -artifact_prefix="$out/" "$work" "$corpus" > "$log" 2>&1 && r=0 || r=$?
    else
        "$DIR/fuzz/fuzz-$name" -seconds="$SECONDS_EACH" -timeout=10 -out="$out" "$corpus" > "$log" 2>&1 && r=0 || r=$?
    fi
    if [ "$r" = 0 ]; then tail -1 "$log"; else
        failed=1
        echo "   FAILED (exit $r): $(grep -m1 -e 'ERROR: AddressSanitizer' -e 'runtime error' -e 'took too long' -e 'deadly signal' "$log" || true)"
        grep -m1 -e 'input is kept in' -e 'Test unit written to' "$log" || true
        echo "   log: $log"
    fi
done < "$DIR/fuzz/targets.txt"
exit $failed
