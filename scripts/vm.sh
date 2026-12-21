#!/usr/bin/env bash
# Manage the Lima VM that builds Zirah images (macOS only).
# Usage: scripts/vm.sh {create|start|stop|shell|status|delete}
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
  delete) limactl delete --force "$VM" ;;
  *)
    echo "Usage: $0 {create|start|stop|shell|status|delete}" >&2
    exit 1
    ;;
esac
