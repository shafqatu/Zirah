#!/bin/bash
# Zirah Weather's fetcher against the pretend MET server (no network):
#   run-tests.sh BUILD_DIR      (BUILD_DIR/weather/app has zirah-weather-fetch and zirah-weather-dump)
# What is sent (rounding, height, User-Agent), Expires and If-Modified-Since,
# metered networks, waiting after 429/500, offline, warnings matched to places.
set -u
B="${1:?build folder}"
HERE="$(cd "$(dirname "$0")" && pwd)"
FETCH="$B/weather/app/zirah-weather-fetch"
DUMP="$B/weather/app/zirah-weather-dump"
T=$(mktemp -d /var/tmp/wx-test.XXXXXX)
PORT=$((18000 + RANDOM % 1000))
LOG="$T/requests.log"
export HOME="$T/home" XDG_CONFIG_HOME="$T/home/.config" XDG_CACHE_HOME="$T/home/.cache"
export ZIRAH_WEATHER_SERVER="http://127.0.0.1:$PORT" ZIRAH_SEAL=off ZIRAH_PLACES_FILE="${ZIRAH_PLACES_FILE:-}"
mkdir -p "$XDG_CONFIG_HOME/zirah/weather"
pass=0; fail=0
ok() { echo "PASS $1"; pass=$((pass + 1)); }
no() { echo "FAIL $1"; fail=$((fail + 1)); }
check() { if eval "$2"; then ok "$1"; else no "$1"; fi; }
count() { grep -c "$1" "$LOG" 2>/dev/null || true; }

timeout 900 python3 -I "$HERE/pretend-met.py" "$PORT" "$LOG" &
SERVER=$!
trap 'kill $SERVER 2>/dev/null; rm -rf "$T"' EXIT
sleep 1

cat > "$XDG_CONFIG_HOME/zirah/weather/places.json" <<'EOF'
{"places": [
 {"id": 3143244, "name": "Oslo", "admin1": "Oslo", "cc": "NO", "country": "Norway", "lat": 59.91273, "lon": 10.74609, "elev": 26, "tz": "Europe/Oslo", "here": true},
 {"id": 2267057, "name": "Lisbon", "admin1": "Lisbon", "cc": "PT", "country": "Portugal", "lat": 38.72509, "lon": -9.1498, "elev": 68, "tz": "Europe/Lisbon"},
 {"id": 5128581, "name": "New York City", "admin1": "New York", "cc": "US", "country": "United States", "lat": 40.71427, "lon": -74.00597, "elev": 10, "tz": "America/New_York"},
 {"id": 1850147, "name": "Tokyo", "admin1": "Tokyo", "cc": "JP", "country": "Japan", "lat": 35.6895, "lon": 139.69171, "elev": 44, "tz": "Asia/Tokyo"}
]}
EOF

# 1. First run: every place once, rounded, with its height and the app's name
timeout 120 "$FETCH" --why look --nowcast 2> "$T/run1.err"
check "four forecasts asked" '[ "$(count locationforecast)" = 4 ]'
check "coordinates rounded to 2 decimals" '! grep locationforecast "$LOG" | grep -qE "lat=-?[0-9]+\.[0-9]{3}|lon=-?[0-9]+\.[0-9]{3}"'
check "Oslo sent as 59.91, 10.75 with altitude 26" 'grep -q "lat=59.91&lon=10.75&altitude=26" "$LOG"'
check "User-Agent is the app and project only" '[ "$(grep -v "\"ua\": \"Zirah-Weather/[0-9A-Za-z.~+-]* https://github.com/shafqatu/Zirah\"" "$LOG" | grep -c .)" = 0 ]'
check "Expires kept (30 minutes from the pretend server)" 'python3 -I "$HERE/check-expires.py" "$XDG_CACHE_HOME/zirah/weather/forecast-59.91_10.75.json"'
check "radar asked for Oslo only" '[ "$(count nowcast)" = 1 ]'
check "MeteoAlarm asked by country (norway, portugal)" 'grep -q "legacy-atom-norway" "$LOG" && grep -q "legacy-atom-portugal" "$LOG"'
check "NWS asked for the state only" 'grep -q "\"query\": \"area=NY\"" "$LOG" && ! grep -q "point=" "$LOG"'
check "no warnings asked for Japan" '! grep -qi "japan" "$LOG"'
check "the words of the Oslo warning fetched (CAP), not of Troms" 'grep -q "feeds-norway/0001-oslo" "$LOG" && ! grep -q "0002-troms" "$LOG"'
check "NWS zones fetched for the unnamed alert" 'grep -q "/zones/forecast/NYZ075" "$LOG"'
"$DUMP" > "$T/dump1.json"
check "all four places have a forecast" '[ "$(python3 -I -c "import json,sys; print(sum(p[\"loaded\"] for p in json.load(open(sys.argv[1]))))" "$T/dump1.json")" = 4 ]'
check "nine days" 'python3 -I -c "import json,sys; d=json.load(open(sys.argv[1])); sys.exit(0 if all(len(p[\"days\"]) >= 9 for p in d) else 1)" "$T/dump1.json"'
check "Oslo: a yellow wind warning in English from MET Norway" 'python3 -I -c "import json,sys; o=json.load(open(sys.argv[1]))[0]; w=o[\"warnings\"]; sys.exit(0 if len(w)==1 and w[0][\"level\"]==\"yellow\" and w[0][\"event\"]==\"Strong wind\" and \"22 m/s\" in w[0][\"description\"] and \"MET Norway\" in w[0][\"issuer\"] else 1)" "$T/dump1.json"'
check "Lisbon and Tokyo: no warnings" 'python3 -I -c "import json,sys; d=json.load(open(sys.argv[1])); sys.exit(0 if not d[1][\"warnings\"] and not d[3][\"warnings\"] else 1)" "$T/dump1.json"'
check "New York City: the coastal flood statement (zone outline)" 'python3 -I -c "import json,sys; w=json.load(open(sys.argv[1]))[2][\"warnings\"]; sys.exit(0 if len(w)==1 and w[0][\"source\"]==\"nws\" else 1)" "$T/dump1.json"'
check "Oslo: a sentence about rain" 'python3 -I -c "import json,sys; r=json.load(open(sys.argv[1]))[0][\"rain\"]; print(\"   \", r); sys.exit(0 if \"ain\" in r else 1)" "$T/dump1.json"'
check "Oslo: radar sentence" 'python3 -I -c "import json,sys; r=json.load(open(sys.argv[1]))[0][\"nowcast\"]; print(\"   \", r); sys.exit(0 if r else 1)" "$T/dump1.json"'

# 2. Again at once: nothing (Expires, and never twice in ten minutes)
: > "$LOG"
timeout 120 "$FETCH" --why refresh --nowcast 2> "$T/run2.err"
check "second run asks MET nothing before Expires" '[ "$(count api.met.no)" = 0 ]'

# 3. Expired: asks with If-Modified-Since and takes the 304
python3 -I - "$XDG_CACHE_HOME/zirah/weather" <<'PY'
import glob, json, sys, time
for f in glob.glob(sys.argv[1] + '/forecast-*.json'):
    o = json.load(open(f)); o['expires'] = time.time() - 60; o['checked'] = time.time() - 1200; json.dump(o, open(f, 'w'))
PY
: > "$LOG"
timeout 120 "$FETCH" --why use 2> "$T/run3.err"
check "expired: four asked again" '[ "$(count locationforecast)" = 4 ]'
check "with If-Modified-Since" '[ "$(grep locationforecast "$LOG" | grep -c "\"ims\": \"[A-Z]")" = 4 ]'
check "answered 304 Not Modified" '[ "$(grep locationforecast "$LOG" | grep -c "\"status\": 304")" = 4 ]'
check "the 304 keeps the forecast" 'python3 -I -c "import json,sys,glob; fs=glob.glob(sys.argv[1]+\"/forecast-*.json\"); sys.exit(0 if all(len(json.load(open(f))[\"series\"])>50 for f in fs) else 1)" "$XDG_CACHE_HOME/zirah/weather"'

# 4. Metered: the first place only
python3 -I - "$XDG_CACHE_HOME/zirah/weather" <<'PY'
import glob, json, sys, time
for f in glob.glob(sys.argv[1] + '/forecast-*.json'):
    o = json.load(open(f)); o['expires'] = time.time() - 60; o['checked'] = time.time() - 4 * 3600; json.dump(o, open(f, 'w'))
PY
: > "$LOG"
ZIRAH_WEATHER_METERED=1 timeout 120 "$FETCH" --why use --nowcast 2> "$T/run4.err"
check "metered: one forecast (the first place)" '[ "$(count locationforecast)" = 1 ] && grep -q "lat=59.91" "$LOG"'
check "metered: no radar" '[ "$(count nowcast)" = 0 ]'

# 5. MET says slow down (429): it waits
curl -s "$ZIRAH_WEATHER_SERVER/control/mode?m=slow" > /dev/null
: > "$LOG"
timeout 120 "$FETCH" --why use 2> "$T/run5.err"
check "429 answered" 'grep -q "\"status\": 429" "$LOG"'
: > "$LOG"
timeout 120 "$FETCH" --why use 2> "$T/run6.err"
check "after 429: no new asks while waiting" '[ "$(count api.met.no)" = 0 ]'

# 6. No network: offline noted
curl -s "$ZIRAH_WEATHER_SERVER/control/mode?m=silent" > /dev/null
python3 -I - "$XDG_CACHE_HOME/zirah/weather" <<'PY'
import glob, json, sys, time
for f in glob.glob(sys.argv[1] + '/forecast-*.json'):
    o = json.load(open(f)); o.pop('waitUntil', None); o['expires'] = time.time() - 60; o['checked'] = time.time() - 4 * 3600; json.dump(o, open(f, 'w'))
PY
timeout 200 "$FETCH" --why use 2> "$T/run7.err"
check "offline noted in state.json" 'python3 -I -c "import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))[\"offline\"] else 1)" "$XDG_CACHE_HOME/zirah/weather/state.json"'
check "offline: stops after the first place" '[ "$(grep -c "forecast for" "$T/run7.err")" = 1 ]'
"$DUMP" > "$T/dump2.json"
check "offline: the old forecast is still there" '[ "$(python3 -I -c "import json,sys; print(sum(p[\"loaded\"] for p in json.load(open(sys.argv[1]))))" "$T/dump2.json")" = 4 ]'

# 7. Only one fetcher at a time
curl -s "$ZIRAH_WEATHER_SERVER/control/mode?m=normal" > /dev/null
exec 9> "$XDG_CACHE_HOME/zirah/weather/.lock"; flock -n 9
timeout 30 "$FETCH" --why use 2> "$T/run8.err"
check "a second fetcher steps aside" 'grep -q "another fetch is running" "$T/run8.err"'
exec 9>&-

# 8. Refused (nothing listens there): gives up at once, says so plainly
python3 -I - "$XDG_CACHE_HOME/zirah/weather" <<'PY'
import glob, json, sys, time
for f in glob.glob(sys.argv[1] + '/forecast-*.json'):
    o = json.load(open(f)); o.pop('waitUntil', None); o['expires'] = time.time() - 60; o['checked'] = time.time() - 4 * 3600; json.dump(o, open(f, 'w'))
PY
START=$(date +%s)
ZIRAH_WEATHER_SERVER=http://127.0.0.1:1 timeout 120 "$FETCH" --why use 2> "$T/run9.err"
check "refused: gives up within 10 s" '[ $(( $(date +%s) - START )) -le 10 ]'
check "refused: says it couldn't reach MET Norway" 'grep -q "reach MET Norway" "$T/run9.err"'
check "gzip answers unpacked (forecasts kept)" 'python3 -I "$HERE/check-series.py" "$XDG_CACHE_HOME/zirah/weather"'

# 9. Only the three services, by https
check "no request outside the three services" '! grep -vqE "\"path\": \"/(api.met.no|feeds.meteoalarm.org|api.weather.gov|control)/" "$LOG"'

echo "weather fetch tests: $pass passed, $fail failed"
[ "$fail" = 0 ]
