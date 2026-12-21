#!/bin/bash
# Zirah's test programs as Intel programs (make tests-intel; APP="keyring windows" for some),
# under emulation in the build VM. `make tests` runs them as ARM programs, and that hides
# faults only an Intel or AMD PC has: the order a call's arguments are worked out in, char's
# sign, code only compiled there. In 0.9.2 both the saved passwords and every 32-bit Windows
# program failed on PCs, and no ARM test could see it.
#
# It needs the folders of an earlier x86-64 image build in the VM (make image-pc or a release
# build), and takes the place of an image build while it runs. The first run compiles
# everything (about an hour), a later one only what changed (about 8 minutes).
#
# What the emulator itself can't do, and so fails here only: the Go part of Help from a friend
# (friend), travel mode (travel, travel-kills) and two checks of keyring that look at a
# program's own path. --pack makes test-results/pack.tgz of the last two, to run in a real
# Intel machine (scripts/run.sh).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
VM="${ZIRAH_VM:-ferrix-build}"; PACK=
[ "${1:-}" = --pack ] && { PACK=1; shift; }
exec limactl shell "$VM" -- sudo PACK=$PACK bash -euo pipefail -c '
ROOT=$1; shift
pgrep -f "^/usr/bin/python3 /usr/bin/mkosi" > /dev/null && { echo "An image build is running in the VM: try again when it ends" >&2; exit 1; }
V=/var/tmp/ferrix; W=$V/x86-64-tests
for t in x86-64-sealed-hardware x86-64-hardware x86-64-sealed; do [ -e $V/$t/mkosi.conf ] && { TREE=$V/$t; break; }; done
for t in x86-64-hardware x86-64-sealed-hardware x86-64-sealed; do [ -d $V/$t/mkosi.builddir ] && { BUILT=$V/$t/mkosi.builddir; break; }; done
[ -n "${TREE:-}" ] && [ -n "${BUILT:-}" ] || { echo "There is no x86-64 image build in the VM yet: make image-pc" >&2; exit 1; }
mkdir -p $W/out
rsync -a --delete --exclude mkosi.builddir --exclude mkosi.cache --exclude mkosi.output --exclude src --exclude out --exclude etc/zirah-pcr $TREE/ $W/
rsync -a --delete $TREE/src/ $W/src/    # with the dates the programs were compiled from
rsync -rlpgoD --checksum --delete --chown=root:root "$ROOT/src/" $W/src/
# (what some tests read outside src/)
mkdir -p $W/src/.beside/mkosi/mkosi.extra/etc/zirah
install -m 644 "$ROOT/mkosi/mkosi.extra/etc/zirah/wayfire.ini" $W/src/.beside/mkosi/mkosi.extra/etc/zirah/
rsync -a --chown=root:root "$ROOT/scripts" $W/src/.beside/
rm -rf $W/mkosi.images $W/mkosi.postinst.chroot $W/mkosi.finalize* $W/mkosi.profiles
install -m 755 "$ROOT/scripts/intel-tests-build.sh" $W/mkosi.build.chroot
sed -i -e "/^Dependencies=initrd/d" -e "/^Initrds=/d" -e "s/^Format=disk/Format=none/" -e "s/^Bootable=yes/Bootable=no/" $W/mkosi.conf
cd $W
mkosi --architecture=x86-64 --build-directory=$BUILT --output-directory=$W/out --environment=ONLY_TESTS="$(echo "$*" | tr " " ,)" --environment=PACK="$PACK" -f build 2>&1 | grep --line-buffered -E "^\[[0-9:]+\]|error|FAILED|‣"
R=$(ls -d $BUILT/*/test-results); bad=
for f in $R/*.said; do
  n=$(basename $f .said); grep -q " passed" $f && continue
  case $n in
    friend|travel|travel-kills) echo "  $n: not judged here (the emulator), see the top of scripts/intel-tests.sh" ;;
    keyring) if grep -E "^FAIL" $R/keyring.log | grep -qvE "runsProgramAt|programAt"; then bad="$bad $n"; else echo "  keyring: passed, but for the two checks the emulator hides"; fi ;;
    *) bad="$bad $n" ;;
  esac
done
[ -z "$bad" ] || { echo "FAILED:$bad. The logs: $R in the VM" >&2; exit 1; }
echo "All the others passed"
' _ "$ROOT" "$@" < /dev/null
