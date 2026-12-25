#!/usr/bin/env bash
# Manage the Lima VM that builds Zirah images (macOS only).
# Usage: scripts/vm.sh {create|start|stop|shell|status|slots|delete}
set -euo pipefail

VM=ferrix-build
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

command -v limactl >/dev/null || { echo "Lima is not installed. Run: brew install lima" >&2; exit 1; }

case "${1:-}" in
  create)
    # Mount this repository (wherever it lives) into the VM at the same path.
    limactl create --tty=false --name="$VM" \
      --set ".mounts = [{\"location\": \"$ROOT\", \"writable\": true}]" \
      "$ROOT/build/lima-zirah.yaml"
    limactl start "$VM"
    limactl shell "$VM" -- mkosi --version
    ;;
  start)  limactl start "$VM" ;;
  stop)   limactl stop "$VM" ;;
  shell)  limactl shell --workdir "$ROOT" "$VM" ;;
  status) limactl list "$VM" ;;
  slots)
    # The compile slots' script (build/vm/zirah-slot.sh -> /var/tmp/zirah-slot.sh,
    # and its pgrep for dev.sh): put in only while no compile holds a slot,
    # holding all four meanwhile, so none starts halfway; the old copy is kept
    # beside it (.before-DATE). Exit 75: a compile runs, try again later.
    limactl shell "$VM" -- sh -eu -c '
      src=$1
      exec 3> /var/tmp/zirah-compile-1.lock 4> /var/tmp/zirah-compile-2.lock \
           5> /var/tmp/zirah-compile-3.lock 6> /var/tmp/zirah-compile-4.lock
      for fd in 3 4 5 6; do
        flock -n $fd || { echo "A compile holds a slot: try again when it ends" >&2; exit 75; }
      done
      when=$(date +%Y%m%d-%H%M)
      if cmp -s "$src/zirah-slot.sh" /var/tmp/zirah-slot.sh && cmp -s "$src/zirah-slot-pgrep" /var/tmp/zirah-slot-bin/pgrep; then
        echo "The VM has these already"; exit 0
      fi
      [ -f /var/tmp/zirah-slot.sh ] && cp -p /var/tmp/zirah-slot.sh /var/tmp/zirah-slot.sh.before-$when
      [ -f /var/tmp/zirah-slot-bin/pgrep ] && cp -p /var/tmp/zirah-slot-bin/pgrep /var/tmp/zirah-slot-bin/.pgrep.before-$when
      mkdir -p /var/tmp/zirah-slot-bin
      install -m 755 "$src/zirah-slot.sh" /var/tmp/zirah-slot.sh.new && mv -f /var/tmp/zirah-slot.sh.new /var/tmp/zirah-slot.sh
      install -m 755 "$src/zirah-slot-pgrep" /var/tmp/zirah-slot-bin/.pgrep.new && mv -f /var/tmp/zirah-slot-bin/.pgrep.new /var/tmp/zirah-slot-bin/pgrep
      echo "Put in /var/tmp/zirah-slot.sh and /var/tmp/zirah-slot-bin/pgrep (the old ones: .before-$when)"
    ' sh "$ROOT/build/vm" < /dev/null
    ;;
  delete) limactl delete --force "$VM" ;;
  *)
    echo "Usage: $0 {create|start|stop|shell|status|slots|delete}" >&2
    exit 1
    ;;
esac
