#!/bin/bash
# The Printer drivers add-on's last step before packing (scripts/build-addon.sh
# runs it with R, the throwaway root with the drivers installed, and UUP,
# /usr's upper layer): the list of printers its drivers know, which Printers
# & Scanners matches a printer against before anything is downloaded.
#
# CUPS itself says which drivers it has: a cupsd of its own, inside the root,
# on a socket in the root's /run (a tmpfs), with no printers and an empty
# settings folder, is asked once (lpinfo -l -m), then stopped. The list
# (printers.py) goes into the add-on as /usr/share/zirah/printers/free-drivers.tsv,
# over the copy in the image (mkosi/mkosi.extra), which Printers & Scanners
# reads while the add-on isn't here; the two are compared, and a difference
# is shown (copy the new list into mkosi.extra: Debian changed a driver).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$here/../../.." && pwd)
D=/run/zirah-printer-list
rm -rf "$R$D"
mkdir -p "$R$D/root" "$R$D/spool" "$R$D/cache" "$R$D/state" "$R$D/tmp"
chmod 755 "$R$D" "$R$D/root"
chown root:lp "$R$D/spool" "$R$D/cache" "$R$D/state" 2>/dev/null || chroot "$R" chown root:lp "$D/spool" "$D/cache" "$D/state"
chmod 0770 "$R$D/spool" "$R$D/cache" "$R$D/state"
chmod 1777 "$R$D/tmp"
cat > "$R$D/cupsd.conf" <<EOF
Listen $D/cups.sock
LogLevel warn
Browsing No
<Location />
  Order allow,deny
  Allow all
</Location>
<Policy default>
  <Limit All>
    Order deny,allow
  </Limit>
</Policy>
EOF
cat > "$R$D/cups-files.conf" <<EOF
ServerRoot $D/root
RequestRoot $D/spool
CacheDir $D/cache
StateDir $D/state
TempDir $D/tmp
ErrorLog $D/error_log
AccessLog $D/access_log
PageLog $D/page_log
EOF
chmod 644 "$R$D/cupsd.conf" "$R$D/cups-files.conf"
chroot "$R" /usr/sbin/cupsd -f -c "$D/cupsd.conf" -s "$D/cups-files.conf" &
cups=$!
trap 'kill "$cups" 2>/dev/null || true; wait "$cups" 2>/dev/null || true' EXIT
for _ in $(seq 1 60); do [ -S "$R$D/cups.sock" ] && break; sleep 1; done
[ -S "$R$D/cups.sock" ] || { echo "  cupsd didn't start in the root:" >&2; cat "$R$D/error_log" >&2 2>/dev/null || true; exit 1; }
# (an emulated root lists Gutenprint's thousands of models slowly)
if ! chroot "$R" timeout 900 lpinfo -h "$D/cups.sock" -l -m > "$R$D/models.txt" 2> "$R$D/lpinfo.err"; then
    echo "  lpinfo -m failed:" >&2; cat "$R$D/lpinfo.err" "$R$D/error_log" >&2 2>/dev/null || true; exit 1
fi
kill "$cups" 2>/dev/null || true
wait "$cups" 2>/dev/null || true
trap - EXIT
# (what CUPS listed, beside the build's log: why a printer is or isn't in the list)
cp "$R$D/models.txt" "$(dirname "$UUP")/printer-models.txt" 2>/dev/null || true
mkdir -p "$UUP/share/zirah/printers"
python3 -I "$here/printers.py" "$R$D/models.txt" "$UUP/share/zirah/printers/free-drivers.tsv"
chmod 644 "$UUP/share/zirah/printers/free-drivers.tsv"
rm -rf "$R$D"
shipped="$ROOT/mkosi/mkosi.extra/usr/share/zirah/printers/free-drivers.tsv"
if ! cmp -s "$shipped" "$UUP/share/zirah/printers/free-drivers.tsv"; then
    echo "  NOTE: the image's list of printers the free drivers know ($shipped) differs from this add-on's:"
    diff "$shipped" "$UUP/share/zirah/printers/free-drivers.tsv" 2>/dev/null | head -n 20 | sed 's/^/    /' || true
    # (kept for copying into the image: the build folder's log folder)
    cp "$UUP/share/zirah/printers/free-drivers.tsv" "$(dirname "$UUP")/free-drivers.tsv.new" 2>/dev/null || true
fi

# HP's udev rules: foo2zjs's firmware loaders for the LaserJet 1000–1022 and
# P1005–P1505 (left out of the list: they need HP's firmware, which isn't
# here) and hpmud's call of hp-config_usb_printer (HPLIP's own tools, which
# aren't here either) would only fail each time such a printer is plugged
# in. hpmud's rule that gives HP's printers and scanners to the lp group stays.
rm -f "$UUP/lib/udev/rules.d/85-hplj10xx.rules" "$UUP"/lib/udev/hplj10* "$UUP"/lib/udev/hpljP1*
sed -i '/hp-config_usb_printer/d' "$UUP/lib/udev/rules.d/56-hpmud.rules"
grep -q hp-config_usb_printer "$UUP/lib/udev/rules.d/56-hpmud.rules" && { echo "  56-hpmud.rules still calls hp-config_usb_printer" >&2; exit 1; }
echo "  udev: foo2zjs's firmware loaders and hpmud's hp-config_usb_printer call left out"
