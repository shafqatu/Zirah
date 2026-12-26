#!/usr/bin/env bash
# Boot a built Zirah image in QEMU on the Mac.
# Usage: scripts/run.sh [target] [--gui] [--usb]
#   target is a folder in out/: arm64, x86-64, x86-64-hardware, ...
#   --gui  open a window instead of using this terminal as a text console
#   --usb  attach the image as a USB stick instead of a VM disk, the way a
#          real PC sees it (checks that the initrd has the USB drivers)
#   arm64 images run natively with Apple's hypervisor (fast)
#   x86-64 images run in an emulated PC (slower, but it works)
# Text console: press Ctrl-A then X to quit.
# make push (scripts/push.py) puts programs compiled with make compile into a
# running development machine, through a second console (push.sock, below).
set -euo pipefail

TARGET="${1:-arm64}"
GUI=no; USB=no
for flag in "${@:2}"; do
  case "$flag" in
    --gui) GUI=yes ;;
    --usb) USB=yes ;;
    *) echo "Unknown option: $flag (use --gui and/or --usb)" >&2; exit 1 ;;
  esac
done
case "$TARGET" in
  arm64|arm64-*) ARCH=arm64 ;;
  x86-64|x86-64-*) ARCH=x86-64 ;;
  *) echo "Target must be arm64, x86-64 or one of those with a profile, like x86-64-hardware" >&2; exit 1 ;;
esac
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW="$(brew --prefix qemu 2>/dev/null || echo /opt/homebrew)/share/qemu"

IMG="$(ls -t "$ROOT/out/$TARGET"/*.raw 2>/dev/null | head -1 || true)"
if [ -z "$IMG" ]; then
  PROFILE="${TARGET#"$ARCH"}"; PROFILE="${PROFILE#-}"
  echo "No image in out/$TARGET. Run: scripts/build.sh $ARCH${PROFILE:+ $PROFILE}" >&2
  exit 1
fi
# The VM runs on its own copy of the image, made again when the image is
# newer: an APFS clone, so it's instant and takes no space until written,
# grown to 16 GB as if it were a disk. On first boot Zirah grows its system
# partition to fill it, as on a USB stick. The image itself stays as built,
# for scripts/usb.sh.
DISKFILE="$ROOT/out/$TARGET/vm-disk.img"
if [ ! -f "$DISKFILE" ] || [ "$IMG" -nt "$DISKFILE" ]; then
  rm -f "$DISKFILE"
  cp -c "$IMG" "$DISKFILE" 2>/dev/null || cp "$IMG" "$DISKFILE"
  truncate -s 16G "$DISKFILE"
fi
VARS="$ROOT/out/$TARGET/efi-vars.fd"
# The firmware keeps its settings (boot order and so on) in efi-vars.fd. A new
# image is a new machine, so start it with fresh settings.
[ -f "$VARS" ] && [ "$IMG" -nt "$VARS" ] && rm -f "$VARS"
if [ "$USB" = yes ]; then echo "Booting $IMG as a USB stick"; else echo "Booting $IMG"; fi

# bootindex=0 makes the firmware try the disk first, whatever the saved boot
# order says. romfile= drops the network card's boot ROM: no network boot, and
# on arm64 no "Image type X64 can't be loaded" message.
if [ "$USB" = yes ]; then
  DISK=(-device usb-storage,bus=xhci.0,drive=disk0,bootindex=0,removable=on)
else
  DISK=(-device virtio-blk-pci,drive=disk0,bootindex=0)
fi
# --gui boots like a real PC: the screen is the main console and the boot
# splash shows. systemd's boot stub reads these extra kernel arguments from
# QEMU's SMBIOS table (only while Secure Boot is off), so the image itself
# keeps the serial console that headless runs need. Plymouth shows only text
# while a serial console is active, unless told to ignore serial consoles.
GUI_ARGS=(-smbios "type=11,value=io.systemd.stub.kernel-cmdline-extra=console=tty0 quiet splash plymouth.ignore-serial-consoles fbcon=map:9" -serial mon:stdio)

COMMON=(-smp 4 -m 8G
  -device qemu-xhci,id=xhci
  -drive "if=none,id=disk0,format=raw,file=$DISKFILE" "${DISK[@]}"
  -netdev user,id=net0
  -device virtio-net-pci,netdev=net0,romfile=
  -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0)
# A second console for "make push" (scripts/push.py), which puts newly compiled
# programs into this machine: /dev/hvc0 inside, a socket in out/<target>/ here.
# Development images log root in on it as on the serial console; others ask.
PUSH_SOCK="$ROOT/out/$TARGET/push.sock"
rm -f "$PUSH_SOCK"
COMMON+=(-device virtio-serial-pci,id=vser
  -chardev "socket,id=push,path=$PUSH_SOCK,server=on,wait=off"
  -device virtconsole,chardev=push,bus=vser.0)

case "$ARCH" in
  arm64)
    [ -f "$VARS" ] || cp "$FW/edk2-arm-vars.fd" "$VARS"
    if [ "$GUI" = yes ]; then DISPLAY_ARGS=(-device virtio-gpu-pci -display cocoa "${GUI_ARGS[@]}")
    else DISPLAY_ARGS=(-nographic); fi
    exec qemu-system-aarch64 -machine virt,accel=hvf -cpu host \
      -drive "if=pflash,format=raw,readonly=on,file=$FW/edk2-aarch64-code.fd" \
      -drive "if=pflash,format=raw,file=$VARS" \
      "${COMMON[@]}" "${DISPLAY_ARGS[@]}"
    ;;
  x86-64)
    [ -f "$VARS" ] || cp "$FW/edk2-i386-vars.fd" "$VARS"
    if [ "$GUI" = yes ]; then DISPLAY_ARGS=(-device virtio-vga -display cocoa "${GUI_ARGS[@]}")
    else DISPLAY_ARGS=(-nographic); fi
    # No AVX2: QEMU reads an AVX2 masked load whole, past the edge Qt masks out,
    # so Qt's drawing crashed the Calculator on every start (26 Dec 2026), a
    # crash no real chip has; nor what comes only with it (Qt takes VAES to mean
    # AVX2). The same CPU as scripts/release-test.py.
    exec qemu-system-x86_64 -machine q35 -accel tcg -cpu max,avx2=off,vaes=off,vpclmulqdq=off,gfni=off \
      -drive "if=pflash,format=raw,readonly=on,file=$FW/edk2-x86_64-code.fd" \
      -drive "if=pflash,format=raw,file=$VARS" \
      "${COMMON[@]}" "${DISPLAY_ARGS[@]}"
    ;;
esac
