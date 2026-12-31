#!/usr/bin/env bash
# The helpers behind the Makefile ("make help" lists every command):
#
#   scripts/dev.sh compile [FOLDER...]   compile src/ in the build VM, or only
#                                        these folders of it (notes, files, shell…)
#   scripts/dev.sh tests [NAME...]       build and run the test programs
#                                        (zirah-NAME-tests; all of them without NAMEs)
#   scripts/dev.sh clean                 delete the quick-check build folder (asks first)
#   scripts/dev.sh status                what's built, what's out of date, what's running
#   scripts/dev.sh doctor                is this Mac and the build VM ready
#   scripts/dev.sh space                 free space, and what takes it
#   scripts/dev.sh iso TARGET VERSION    out/TARGET/zirah_VERSION_<arch>.iso from that
#                                        sealed build's stick image (scripts/iso-pack.py)
#
# compile and tests are the quick loop: an image build (scripts/build.sh) takes
# 10 minutes or more, compiling one app after a change a minute or two. They
# build in the VM's /var/tmp/ferrix-dev (ZIRAH_DEV_DIR), with the image's CMake
# settings but without debugging information (smaller and quicker), under nice
# with 2 jobs (ZIRAH_JOBS), and never while an image build runs: the VM has
# 8 GB, and the two together have run out of memory. scripts/lint.sh checks the
# QML against the modules in that folder.
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEV="${ZIRAH_DEV_DIR:-/var/tmp/ferrix-dev}"
JOBS="${ZIRAH_JOBS:-2}"
# What an image is made from (scripts/build.sh: a development image is built
# again only when one of these changed since out/<target>/.sources-built)
SOURCES="src mkosi branding packages scripts/build.sh"

# ---------- inside the build VM ----------

no_image_build() {
  if pgrep -x mkosi > /dev/null; then
    echo "An image build is running in the VM (make status says whose). Compile when it ends: the VM's memory isn't enough for both." >&2
    exit 1
  fi
}

# configure DIR [CMAKE OPTION...]: set up a build folder, the first time only
configure() {
  local dir=$1; shift
  [ -f "$dir/build.ninja" ] && return 0
  mkdir -p "$dir"
  local ma priv extra=()
  ma=$(gcc -dumpmachine)
  # The lock screen (src/lock) uses QtWaylandClient's private headers. Image
  # builds install them (BuildPackages=); the VM may not have them, so they're
  # unpacked from Debian's package into the build folder, not installed.
  if ! compgen -G "/usr/include/$ma/qt6/QtWaylandClient/*/QtWaylandClient/private" > /dev/null; then
    priv="$DEV/qtpriv"
    if ! compgen -G "$priv/usr/include/$ma/qt6/QtWaylandClient/*/QtWaylandClient/private" > /dev/null; then
      # Another build folder in the VM may already have them: copy those, no download
      local have
      for have in /var/tmp/ferrix-dev*/qtpriv; do
        [ "$have" != "$priv" ] || continue
        if compgen -G "$have/usr/include/$ma/qt6/QtWaylandClient/*/QtWaylandClient/private" > /dev/null; then
          echo "Copying Qt's Wayland private headers for the lock screen from $have (no download)"
          rm -rf "$priv"; cp -a "$have" "$priv"
          break
        fi
      done
    fi
    if ! compgen -G "$priv/usr/include/$ma/qt6/QtWaylandClient/*/QtWaylandClient/private" > /dev/null; then
      echo "Unpacking Qt's Wayland private headers for the lock screen into $priv (Debian's qt6-wayland-private-dev, about 190 KB; nothing is installed)"
      rm -rf "$priv"; mkdir -p "$priv"
      (cd "$priv" && apt-get download -q qt6-wayland-private-dev > /dev/null && dpkg-deb -x qt6-wayland-private-dev_*.deb . && rm -f ./*.deb)
    fi
    extra+=("-DZIRAH_QT_PRIVATE_INCLUDE=$priv/usr/include/$ma/qt6")
  fi
  echo "Setting up $dir (the first time only)"
  if ! cmake -G Ninja -S "$ROOT/src" -B "$dir" -DCMAKE_BUILD_TYPE=Release \
       -DCMAKE_INSTALL_PREFIX=/usr "${extra[@]}" "$@" > "$dir/configure.log" 2>&1; then
    tail -30 "$dir/configure.log" >&2
    echo "CMake failed; the whole log is $dir/configure.log in the VM" >&2
    exit 1
  fi
}

took() { local s=$((SECONDS - $1)); if [ $s -ge 60 ]; then echo "$((s / 60)) min $((s % 60)) s"; else echo "$s s"; fi; }

# build DIR TARGET...: compile, showing only warnings and errors
build() {
  local dir=$1; shift
  (cd "$dir" && nice ninja --quiet -j "$JOBS" "$@" 2>&1 | tee "$dir/compile.log")
}

vm_compile() {
  no_image_build
  configure "$DEV"
  local targets=() f start=$SECONDS
  for f in "$@"; do
    f=${f%/}; f=${f#src/}
    [ -f "$ROOT/src/$f/CMakeLists.txt" ] || { echo "src/$f isn't a program folder (make apps lists them)" >&2; exit 1; }
    targets+=("$f/all")
  done
  echo "Compiling ${*:-all of src/} in $DEV, $JOBS at a time (only warnings and errors are shown)"
  if ! build "$DEV" "${targets[@]}"; then
    echo "Compiling FAILED after $(took $start); the log is $DEV/compile.log in the VM" >&2
    exit 1
  fi
  echo "Compiled ${*:-everything} in $(took $start), no errors"
}

# Passwords' tests play the keyring's prompt themselves, which only a keyring
# built with test hooks allows (src/keyring/testhooks.h). An image must never
# have those, so these tests build in a folder of their own, never in $DEV,
# whose programs may be copied into a test machine.
HOOKS_DIR="$DEV-hooks"
HOOKS_TESTS=" passwords "

# one_test NAME RESULTS: run one test program; what to say about it goes to RESULTS/NAME.said,
# and RESULTS/NAME.fine is made when it passed
one_test() {
  local n=$1 results=$2 dir bin home log s=$SECONDS args=()
  dir=$DEV; [ "${HOOKS_TESTS/ $n /}" != "$HOOKS_TESTS" ] && dir=$HOOKS_DIR
  bin=$(find "$dir" -path "$dir/qtpriv" -prune -o -name "zirah-$n-tests" -type f -perm -u+x -print -quit)
  if [ -z "$bin" ]; then
    printf '  %-12s FAILED: no zirah-%s-tests was built\n' "$n" "$n" > "$results/$n.said"
    return
  fi
  # Each in an empty home of its own, offscreen, with its own session bus
  home=$(mktemp -d); log="$DEV/test-logs/$n.log"
  : > "$log"
  case "$n" in
    # Cast's other mode checks a pretend Cast device (docs/design.md, "Cast")
    cast) args=(units) ;;
    # Mail's tests read made-up signed and encrypted messages, made here
    mail) sh "$ROOT/src/mail/tests/make-samples.sh" "$home/samples" > "$log" 2>&1 && args=("$home/samples") ;;
  esac
  if (cd "$home" && HOME="$home" XDG_RUNTIME_DIR="$home" QT_QPA_PLATFORM=offscreen \
      timeout 1200 dbus-run-session -- "$bin" "${args[@]}") >> "$log" 2>&1 < /dev/null; then
    {
      printf '  %-12s passed (%s)\n' "$n" "$(took $s)"
      # A test that left itself out (a tool isn't here) isn't one that passed: how many, and why
      grep '^SKIP' "$log" | sed 's/^[^(]*([^)]*) *//' | sort | uniq -c | sed 's/^ *\([0-9]*\) /               \1 left out: /' || true
    } > "$results/$n.said"
    touch "$results/$n.fine"
  else
    { printf '  %-12s FAILED (%s); the end of %s:\n' "$n" "$(took $s)" "$log"; tail -15 "$log" | sed 's/^/      /'; } > "$results/$n.said"
  fi
  rm -rf "$home"
}

vm_tests() {
  no_image_build
  configure "$DEV"
  local names=() n plain=() hooked=() start=$SECONDS
  for n in "$@"; do n=${n#zirah-}; names+=("${n%-tests}"); done
  if [ ${#names[@]} = 0 ]; then
    mapfile -t names < <(cd "$DEV" && ninja -t targets all | sed -n 's/^zirah-\([a-z0-9-]*\)-tests: .*/\1/p' | sort -u)
  fi
  for n in "${names[@]}"; do
    if [ "${HOOKS_TESTS/ $n /}" != "$HOOKS_TESTS" ]; then hooked+=("$n"); else plain+=("zirah-$n-tests"); fi
  done
  echo "Building ${#names[@]} test programs: ${names[*]}"
  if [ ${#plain[@]} -gt 0 ] && ! build "$DEV" "${plain[@]}"; then
    echo "Compiling the tests FAILED; the log is $DEV/compile.log in the VM" >&2
    exit 1
  fi
  if [ ${#hooked[@]} -gt 0 ]; then
    configure "$HOOKS_DIR" -DZIRAH_KEYRING_TEST_HOOKS=ON "-DZIRAH_ONLY=keyring;passwords"
    if ! build "$HOOKS_DIR" zirah-keyring zirah-passwords zirah-passwords-tests; then
      echo "Compiling the tests FAILED; the log is $HOOKS_DIR/compile.log in the VM" >&2
      exit 1
    fi
  fi
  mkdir -p "$DEV/test-logs"
  # Side by side (each has a home, a bus and a runtime folder of its own), the long ones first
  local jobs=${ZIRAH_TEST_JOBS:-3} results long=() rest=()
  results=$(mktemp -d)
  for n in "${names[@]}"; do case "$n" in travel-kills|travel|passwords) long+=("$n") ;; *) rest+=("$n") ;; esac; done
  for n in "${long[@]}" "${rest[@]}"; do
    while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do wait -n || true; done
    one_test "$n" "$results" &
  done
  wait
  local failed=()
  for n in "${names[@]}"; do
    cat "$results/$n.said" 2>/dev/null || printf '  %-12s FAILED: it said nothing\n' "$n"
    [ -e "$results/$n.fine" ] || failed+=("$n")
  done
  rm -rf "$results"
  if [ ${#failed[@]} -gt 0 ]; then
    echo "${#failed[@]} of ${#names[@]} FAILED: ${failed[*]} ($(took $start))" >&2
    exit 1
  fi
  echo "All ${#names[@]} passed ($(took $start))"
}

if [ "${1:-}" = --in-vm ]; then
  shift
  cmd="${1:-}"; shift || true
  case "$cmd" in
    compile) vm_compile "$@" ;;
    tests) vm_tests "$@" ;;
    clean)
      sudo rm -rf --one-file-system "$DEV" "$HOOKS_DIR"
      sudo fstrim / > /dev/null || true
      echo "Deleted $DEV and $HOOKS_DIR; their space is back on the Mac" ;;
    *) echo "unknown: $cmd" >&2; exit 1 ;;
  esac
  exit 0
fi

# ---------- on the Mac ----------

vm_state() { limactl list --format '{{.Status}}' "$VM" 2> /dev/null || echo Missing; }

need_vm() {
  command -v limactl > /dev/null || { echo "Lima isn't installed (brew install lima), so there's no build VM" >&2; exit 1; }
  case "$(vm_state)" in
    Running) ;;
    Stopped) echo "The build VM is stopped: make vm-start" >&2; exit 1 ;;
    *) echo "There's no build VM yet: make vm-create" >&2; exit 1 ;;
  esac
}

in_vm() {
  need_vm
  limactl shell --workdir "$ROOT" "$VM" -- env ZIRAH_DEV_DIR="$DEV" ZIRAH_JOBS="$JOBS" \
    "$ROOT/scripts/dev.sh" --in-vm "$@"
}

free_gb() { df -g "$1" | awk 'NR == 2 { print $4 }'; }
vm_free_gb() { limactl shell "$VM" -- df -BG --output=avail / 2> /dev/null | awk 'NR == 2 { sub("G", ""); print $1 }'; }

status() {
  cd "$ROOT"
  echo "Images in out/, newest first:"
  local info d t n arch prof
  for info in $(/bin/ls -t out/*/BUILD-INFO 2> /dev/null); do
    d=$(dirname "$info"); t=$(basename "$d")
    printf '  %-32s %s\n' "$t" "$(head -1 "$info")"
    # Only folders scripts/build.sh made carry its stamp
    [ -f "$d/.sources-built" ] || continue
    # shellcheck disable=SC2086
    if [ -z "$(find $SOURCES -newer "$d/.sources-built" -print 2> /dev/null | head -1)" ]; then
      printf '  %-32s up to date with the folder\n' ""
      continue
    fi
    # shellcheck disable=SC2086
    n=$(find $SOURCES -type f -newer "$d/.sources-built" 2> /dev/null | grep -c . || true)
    if [ "$n" = 0 ]; then
      printf '  %-32s files were added or removed since\n' ""
    else
      # shellcheck disable=SC2086
      printf '  %-32s %s files changed since, the latest %s\n' "" "$n" \
        "$(find $SOURCES -type f -newer "$d/.sources-built" -print0 2> /dev/null | xargs -0 /bin/ls -t 2> /dev/null | head -2 | paste -sd ' ' -)"
    fi
    # arm64-sealed-hardware → make image ARCH=arm64 PROFILE=sealed,hardware
    arch=${t%%-[a-z]*}
    prof=${t#"$arch"}; prof=${prof#-}; prof=${prof//-/,}
    printf '  %-32s again: make image ARCH=%s%s\n' "" "$arch" "${prof:+ PROFILE=$prof}"
  done
  echo
  if [ -f out/.build.lock/owner ]; then
    echo "Image build running now: $(cut -d' ' -f2- out/.build.lock/owner)"
  else
    echo "No image build running"
  fi
  local q
  q=$( (pgrep -x qemu-system-aarch64; pgrep -x qemu-system-x86_64) 2> /dev/null | grep -c . || true)
  echo "QEMU machines running on this Mac: $q (at most 2 at a time)"
  local st
  st=$(vm_state)
  if [ "$st" = Running ]; then
    local busy
    busy=$(limactl shell "$VM" -- bash -c 'pgrep -x mkosi > /dev/null && echo "an image build (mkosi)"; pgrep -x ninja > /dev/null && echo "a compile (ninja)"' 2> /dev/null | paste -sd ',' - || true)
    echo "Build VM: running${busy:+, busy with $busy}; $(vm_free_gb) GB free inside"
  else
    echo "Build VM: $st"
  fi
  echo "This Mac: $(free_gb /) GB free"
}

ok() { printf '  ok    %s\n' "$1"; }
bad() { printf '  FIX   %s\n' "$1"; problems=$((problems + 1)); }

doctor() {
  problems=0
  echo "This Mac:"
  local c
  for c in limactl qemu-system-aarch64 qemu-system-x86_64 brew python3; do
    if command -v "$c" > /dev/null; then ok "$c"; else bad "$c is missing (brew install lima qemu)"; fi
  done
  local f
  f=$(free_gb /)
  if [ "$f" -ge 12 ]; then ok "$f GB free"; else bad "only $f GB free: keep at least 12 (make space)"; fi
  echo "Build VM ($VM):"
  case "$(vm_state)" in
    Running)
      ok "running"
      local v s
      v=$(limactl shell "$VM" -- mkosi --version 2> /dev/null || true)
      if [ -n "$v" ]; then ok "$v"; else bad "mkosi doesn't answer in the VM"; fi
      f=$(vm_free_gb)
      if [ "${f:-0}" -ge 5 ]; then ok "$f GB free"; else bad "only ${f:-?} GB free: keep at least 5 (make space)"; fi
      s=$(limactl shell "$VM" -- swapon --noheadings --show=NAME 2> /dev/null || true)
      if [ -n "$s" ]; then ok "swap on ($s)"; else bad "no swap: make vm-start turns it on"; fi ;;
    Stopped) bad "stopped: make vm-start" ;;
    *) bad "not made yet: make vm-create" ;;
  esac
  echo "Zirah USB Maker (only to build it):"
  for c in cargo node; do
    if command -v "$c" > /dev/null; then ok "$c"; else printf '  --    %s not installed\n' "$c"; fi
  done
  if [ "$problems" = 0 ]; then echo "Ready."; else echo "$problems to fix."; exit 1; fi
}

space() {
  cd "$ROOT"
  echo "This Mac: $(free_gb /) GB free (keep at least 12). Biggest in out/:"
  du -sk out/* out/.[!.]* 2> /dev/null | sort -rn | head -10 \
    | awk '{ printf "  %7.1f GB  %s\n", $1 / 1048576, $2 }'
  if [ "$(vm_state)" = Running ]; then
    echo "Build VM: $(vm_free_gb) GB free (keep at least 5). Biggest build folders:"
    limactl shell "$VM" -- sudo bash -c 'du -sk /var/tmp/ferrix/* /var/tmp/ferrix-dev* 2> /dev/null' \
      | sort -rn | head -10 | awk '{ printf "  %7.1f GB  %s\n", $1 / 1048576, $2 }'
    echo "make clean-dev deletes the quick-check folder; make vm-trim gives space freed in the VM back to the Mac."
  fi
}

iso() {   # TARGET VERSION
  local t=$1 v=$2 a raw
  [ -n "$t" ] && [ -n "$v" ] || { echo "make iso TARGET=arm64-sealed VERSION=0.9.12"; exit 1; }
  case "$t" in arm64*) a=arm64 ;; x86-64*) a=x86-64 ;; *) echo "TARGET: a sealed target in out/ (arm64-sealed, x86-64-sealed-hardware…)"; exit 1 ;; esac
  raw="$ROOT/out/$t/zirah_$v.raw"
  [ -f "$raw" ] || { echo "No $raw: make image-sealed VERSION=$v first"; exit 1; }
  need_vm
  limactl shell "$VM" -- python3 -I "$ROOT/scripts/iso-pack.py" pack "$raw" "$ROOT/out/$t/zirah_${v}_$a.iso" "$v" "$a" "$(stat -f %m "$raw")" < /dev/null
}

case "${1:-}" in
  compile|tests) in_vm "$@" ;;
  iso) iso "${2:-}" "${3:-}" ;;
  clean)
    need_vm
    printf 'Delete the quick-check build folders %s and %s-hooks in the build VM? The next make compile builds everything again. [y/N] ' "$DEV" "$DEV"
    read -r a
    case "$a" in y|Y|yes) in_vm clean ;; *) echo "Kept." ;; esac ;;
  status) status ;;
  doctor) doctor ;;
  space) space ;;
  *) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
