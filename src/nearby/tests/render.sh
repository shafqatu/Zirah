#!/bin/bash
# render.sh THEME OUTDIR PAGE... : Nearby Share's window from sample data, headless (build VM),
# for the design checks. PAGE: send received devices who who-everyone how send-sheet
# link-window (Firefox's link in the small window) link-sheet (in the window's own sheet)
set -u
T="$1"; O="$2"; shift 2
B=${NEARBY_BUILD:-/var/tmp/ferrix-dev-nearby}
S=$(cd "$(dirname "$0")/../../.." && pwd)
H=/tmp/nb-home-${T// /}
rm -rf "$H"; mkdir -p "$H/.config/zirah" "$H/Downloads/Nearby/Trip" "$H/Pictures" "$H/Documents" "$O"
# The same backdrop pictures USB Maker uses, so the two can be compared
case "$T" in Frosted) W=wall-frosted.jpg;; Glass) W=wall-glass.jpg;; Gel) W=wall-gel.jpg;; "Unix Classic") W=wall-unix.jpg;; "Gray Classic") W=wall-gray.jpg;; *) W=wall-mono.png;; esac
printf '{"theme":"%s","wallpapers":{"%s":"%s"}}' "$T" "$T" "$S/usb-maker/ui/look/$W" > "$H/.config/zirah/shell.json"
R=$S/branding/wallpapers/renders
cp "$S/usb-maker/ui/look/wall-frosted.jpg" "$H/Downloads/Nearby/Cove at dusk.jpg"
cp "$R/gel-ripple.jpg" "$H/Downloads/Nearby/Rock pools.jpg"
cp "$R/glass-ribbon.jpg" "$H/Downloads/Nearby/Lighthouse.jpg"
cp "$S/usb-maker/ui/look/wall-gel.jpg" "$H/Downloads/Nearby/Harbour.jpg"
cp "$S/usb-maker/ui/look/wall-glass.jpg" "$H/Downloads/Nearby/Beach walk.jpg"
head -c 54525952 /dev/zero > "$H/Downloads/Nearby/setup.exe" 2>/dev/null || true
cp "$S/usb-maker/ui/look/wall-unix.jpg" "$H/Pictures/Beach.jpg"
cp "$R/gel-droplets.jpg" "$H/Pictures/Cliffs.jpg"
printf 'Trip plan' > "$H/Documents/Trip plan.pdf"
now=$(date +%s)
python3 - "$H" "$now" > "$H/sample.json" <<'PY'
import json, sys
H, now = sys.argv[1], int(sys.argv[2])
D = H + "/Downloads/Nearby/"
sam = {"alias": "Sam’s phone", "model": "Samsung", "type": "mobile", "platform": "Android", "kind": "phone",
       "fingerprint": "7F3A91C24B0ED512AA90C3E1F0B7D2649E02A6B4D3C148F5C04D1E77A9F02B63", "key": "7F3A 91C2 4B0E D512", "proven": True, "known": True}
office = {"alias": "Office PC", "model": "Windows", "type": "desktop", "platform": "Windows", "kind": "computer",
          "fingerprint": "5B19E2C80F4A77D19E026AB4D3C148F57F3A91C24B0ED512AA90C3E1F0B7D264", "key": "5B19 E2C8 0F4A 77D1", "proven": True, "known": True}
galaxy = {"alias": "Galaxy", "model": "Samsung", "type": "mobile", "platform": "Android", "kind": "phone",
          "fingerprint": "02B9E4F077C31A8D", "key": "02B9 E4F0 77C3 1A8D", "proven": True, "known": False}
def days(*vals):
    import datetime
    out = {}
    for i, v in enumerate(vals):
        out[(datetime.date.today() - datetime.timedelta(days=len(vals) - 1 - i)).isoformat()] = v
    return out
status = {
  "mode": "known", "everyoneUntil": 0, "listening": True, "looking": True, "visible": True, "needsCode": False,
  "network": {"id": "wlan0/aa", "name": "Home", "trusted": True}, "hereUntil": 0,
  "name": "Alex’s computer", "saveDir": H + "/Downloads/Nearby", "key": "C04D 1E77 A9F0 2B63", "why": "",
  "peers": [
    dict(sam, id="SAM", address="192.168.1.21", lastSeen=now - 20),
    {"id": "TAB", "alias": "Sam Lee’s tablet", "model": "iPad", "type": "mobile", "platform": "iOS", "kind": "tablet", "key": "C04D 1E77", "proven": True, "known": False,
     "job": {"id": "j1", "peer": "TAB", "alias": "Sam Lee’s tablet", "state": "sending", "count": 3, "total": 14200000, "sent": 8800000}},
    dict(office, id="OFF", address="192.168.1.30", lastSeen=now - 60, job={"id": "j2", "peer": "OFF", "alias": "Office PC", "state": "done", "count": 2, "total": 6300000, "sent": 6300000}),
    {"id": "LAP", "alias": "Alex’s laptop", "model": "macOS", "type": "desktop", "platform": "macOS", "kind": "computer", "key": "9E02 6AB4", "proven": True, "known": True,
     "job": {"id": "j3", "peer": "LAP", "alias": "Alex’s laptop", "state": "asking", "count": 1, "total": 3100000, "sent": 0}}],
  "jobs": [],
  "incoming": [],
  "known": [dict(sam, autoAccept=True, lastSeen=now - 120, network="Home", days=days(2e6, 0, 8e6, 30e6, 4e6, 0, 1e6, 0, 0, 22e6, 6e6, 9e6)),
            {"alias": "Sam Lee’s tablet", "model": "iPad", "type": "mobile", "fingerprint": "C04D1E77A9F02B637F3A91C24B0ED512", "autoAccept": False, "lastSeen": now - 30, "days": days(0, 1e6, 3e6, 0, 0, 2e6, 0, 0, 5e6, 1e6, 0, 4e6)},
            dict(office, autoAccept=False, lastSeen=now - 9000, network="Office", days=days(5e6, 9e6, 2e6, 7e6, 0, 0, 3e6, 8e6, 6e6, 1e6, 2e6, 4e6)),
            {"alias": "Alex’s laptop", "model": "macOS", "type": "desktop", "fingerprint": "9E026AB4D3C148F5C04D1E77", "autoAccept": True, "lastSeen": now - 10, "days": days(1e6, 2e6, 0, 0, 3e6, 9e6, 1e6, 0, 2e6, 0, 5e6, 3e6)}],
  "notKept": [dict(galaxy, lastSeen=now - 5400)],
  "history": [
    {"id": "h0", "dir": "out", "time": now - 7200, "peer": office, "items": [{"name": "Trip plan.pdf", "size": 6300000}, {"name": "Tickets.pdf", "size": 800000}], "got": 7100000, "status": "done"},
    {"id": "h1", "dir": "in", "time": now - 5400, "peer": galaxy, "items": [{"name": "setup.exe", "path": D + "setup.exe", "size": 54525952, "mime": "application/x-msdownload", "program": True}], "got": 54525952, "status": "done", "network": "Home"},
    {"id": "h2", "dir": "in", "time": now - 3600, "peer": office, "text": "The spare keys are under the blue pot by the door. Tide times: https://example.org/tide-times", "status": "done", "network": "Home"},
    {"id": "h3", "dir": "out", "time": now - 1500, "peer": sam, "text": "Here’s the cottage: https://example.com/cottages/12", "status": "done"},
    {"id": "h4", "dir": "in", "time": now - 600, "peer": sam, "network": "Home", "status": "done", "got": 86000000,
     "items": [{"name": n, "path": D + n, "size": 4100000, "mime": "image/jpeg"} for n in ["Cove at dusk.jpg", "Rock pools.jpg", "Lighthouse.jpg", "Harbour.jpg", "Beach walk.jpg"]]}]}
pending = [{"path": H + "/Pictures/Beach.jpg", "name": "Beach.jpg", "size": 4100000, "mime": "image/jpeg", "image": True},
           {"path": H + "/Pictures/Cliffs.jpg", "name": "Cliffs.jpg", "size": 3800000, "mime": "image/jpeg", "image": True},
           {"path": H + "/Documents/Trip plan.pdf", "name": "Trip plan.pdf", "size": 6300000, "mime": "application/pdf", "image": False}]
print(json.dumps({"status": status, "pending": pending, "code": ""}))
PY
for page in "$@"; do
  sample="$H/sample.json"
  case "$page" in
    who-everyone)
      python3 -c "import json,sys; d=json.load(open('$sample')); d['status']['mode']='everyone'; d['status']['everyoneUntil']=$now+581; d['code']='419273'; d['page']='who'; json.dump(d, open('$H/s2.json','w'))"
      sample="$H/s2.json"; p=who ;;
    link-window|link-sheet)
      p=send ;;
    *) p=$page ;;
  esac
  compose=""
  case "$page" in
    link-window) compose=$'https://example.com/recipes/bread\tSam Lee\'s bread recipe' ;;
    link-sheet) compose=$'https://example.com/recipes/bread\tSam Lee\'s bread recipe\there' ;;
  esac
  out="$O/${T// /}-$page.png"
  HOME="$H" XDG_CONFIG_HOME="$H/.config" QT_QPA_PLATFORM=offscreen QML_IMPORT_PATH=$B/qml ZIRAH_NEARBY_SAMPLE="$sample" ZIRAH_NEARBY_PAGE="$p" \
    ZIRAH_NEARBY_SAMPLE_COMPOSE="$compose" \
    ZIRAH_SNAPSHOT="$out" ZIRAH_SNAPSHOT_DELAY=1500 timeout 25 $B/nearby/zirah-nearby 2>&1 | grep -iE "qml|warning|error|TypeError|ReferenceError" | sort -u | head -20
  echo "$out"
done
