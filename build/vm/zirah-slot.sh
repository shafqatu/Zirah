#!/bin/sh
# Zirah 0.9.6: run a compile in one of four slots, so at most four compiles
# (2 jobs each) run in the build VM at once (8 GB + 4 GB swap, 8 CPUs). None while an image
# build (mkosi) or a system add-on's build (scripts/build-addon.sh) runs.
# This is the VM's /var/tmp/zirah-slot.sh; the repository keeps it in
# build/vm/, and "scripts/vm.sh slots" puts it there (only while no compile
# holds a slot).
#   zirah-slot.sh --try CMD...  run CMD if it's this command's turn and a slot
#                               is free, else exit 75 at once. out/vm-slot.sh
#                               on the Mac retries, so waiting holds no ssh
#                               session. Turns go in order of first asking
#                               (/var/tmp/zirah-slot-queue, one file a worktree:
#                               line 1 = when it first asked, line 2 = the
#                               command); a command that stops asking for
#                               3 minutes loses its place.
#   zirah-slot.sh CMD...        old way: waits here, holding an ssh session;
#                               don't use it any more
# An image build stops compiles (memory); the light package builds don't
# (xwayland-satellite, the AAC add-on: 2 jobs at nice 19, emulated).
# The slot is held by this shell, not by the command: anything the command
# leaves running (a test's helper script) must not keep the slot (22 Dec)
run() { "$@" 9>&-; exit $?; }
image_build() {
  for p in $(pgrep -x mkosi); do
    ps -o args= -p "$p" | grep -q 'mkosi/xwayland-satellite\|ferrix-aac' || return 0
  done
  # An add-on's build runs no mkosi: scripts/build-addon.sh in the VM, and
  # the add-on's own programs (mkosi/addons/NAME/build.sh, in a chroot).
  # On 25 Dec 2026 a compile got a slot beside the ai-pictures add-on's.
  pgrep -f 'scripts/build-addon\.sh --in-vm|mkosi/addons/[^/ ]+/build\.sh' > /dev/null && return 0
  return 1
}
Q=/var/tmp/zirah-slot-queue
try=0; [ "$1" = --try ] && { try=1; shift; }
if [ $try = 1 ]; then
  mkdir -p "$Q"
  # one place in line per worktree (out/NAME-096), so a session that swaps
  # its queued command for a smaller one keeps its place
  id=$(printf '%s\n' "$*" | grep -o 'out/[A-Za-z0-9._-]*-096' | head -n 1 | tr / _)
  [ -n "$id" ] || id=$(printf '%s\n' "$*" | md5sum | cut -c1-16)
  t="$Q/$id"
  [ -f "$t" ] || printf '%s\n%s\n' "$(date +%s)" "$*" > "$t"
  touch "$t"
  # while paused (a VM restart may take minutes) nobody loses their place
  [ -e /var/tmp/zirah-slot-pause ] || find "$Q" -type f -mmin +3 -delete
  # the coordinator holds new compiles (e.g. before restarting the VM):
  # /var/tmp/zirah-slot-pause holds the reason; places in line are kept
  if [ -e /var/tmp/zirah-slot-pause ]; then
    echo "zirah-slot: paused: $(head -n 1 /var/tmp/zirah-slot-pause); waiting" >&2; exit 75
  fi
  if image_build; then
    echo "zirah-slot: an image or add-on build runs; waiting" >&2; exit 75
  fi
  free=0
  for n in 1 2 3 4; do flock -n /var/tmp/zirah-compile-$n.lock true && free=$((free + 1)); done
  mine=$(head -n 1 "$t")
  ahead=0
  for f in "$Q"/*; do
    [ "$f" = "$t" ] && continue
    w=$(head -n 1 "$f" 2> /dev/null) || continue
    [ -n "$w" ] || continue
    if [ "$w" -lt "$mine" ] || { [ "$w" -eq "$mine" ] && [ "$f" \< "$t" ]; }; then ahead=$((ahead + 1)); fi
  done
  if [ "$ahead" -ge "$free" ]; then
    echo "zirah-slot: $ahead waiting ahead of you, $free slot(s) free; waiting" >&2; exit 75
  fi
  for n in 1 2 3 4; do
    exec 9> /var/tmp/zirah-compile-$n.lock
    if flock -n 9; then
      rm -f "$t"
      # dev.sh refuses to compile while any mkosi runs; this pgrep lets
      # it ignore the light package builds, as image_build() does
      PATH=/var/tmp/zirah-slot-bin:$PATH; export PATH
      run "$@"
    fi
  done
  echo "zirah-slot: all four compile slots busy; waiting" >&2
  exit 75
fi
while image_build; do sleep 30; done
for n in 1 2 3 4; do
  exec 9> /var/tmp/zirah-compile-$n.lock
  flock -n 9 && run "$@"
done
exec 9> /var/tmp/zirah-compile-4.lock
flock 9
run "$@"
