#!/bin/sh
# Pictures of Task Manager's views in the six looks, day and night, without
# a screen (ZIRAH_SNAPSHOT), from the build machine's own processes: to
# compare with the design's boards (TaskManagerA, TaskManagerViews) and with
# USB Maker. The sorts and the grouping come from taskmanager.conf, as the
# app keeps them.
#   ninja zirah-task-manager
#   dbus-run-session -- sh src/taskmanager/tests/snapshots.sh BUILD_DIR OUT_DIR ["Frosted Glass …"] ["running services …"]
set -eu
B="$1"
OUT="$2"
THEMES="${3:-Frosted Glass Gel Unix_Classic Gray_Classic Mono}"
ONLY="${4:-}"   # only these shots ("running since"), or all
W="$(mktemp -d /var/tmp/tmshots.XXXXXX)"
mkdir -p "$W/home" "$W/config/zirah" "$OUT"
trap 'rm -rf "$W"' EXIT

shot() {   # theme night name sort up grouped args…
    theme="$1"; night="$2"; name="$3"; sort="$4"; up="$5"; grouped="$6"; shift 6
    if [ -n "$ONLY" ]; then case " $ONLY " in *" $name "*) ;; *) return 0 ;; esac; fi
    printf '{"theme":"%s","dark":%s}\n' "$(echo "$theme" | tr _ ' ')" "$night" > "$W/config/zirah/shell.json"
    printf '[running]\nsort=%s\nup=%s\ngrouped=%s\n[services]\nsort=look\ngrouped=true\n[since]\nsort=share\ngrouped=false\n' \
        "$sort" "$up" "$grouped" > "$W/config/zirah/taskmanager.conf"
    when=day; [ "$night" = true ] && when=night
    env HOME="$W/home" XDG_CONFIG_HOME="$W/config" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        ZIRAH_SNAPSHOT="$OUT/$theme-$when-$name.png" ZIRAH_SNAPSHOT_DELAY=6500 \
        "$B/taskmanager/zirah-task-manager" "$@" 2>>"$W/app.log" || true
}

for theme in $THEMES; do
    for night in false true; do
        shot "$theme" "$night" running busy false true
        shot "$theme" "$night" services busy false true --services
        shot "$theme" "$night" since busy false true --since
        shot "$theme" "$night" performance busy false true --performance
    done
    # every order of Running now, one list (the lit column), and Search
    for s in name cpu mem swap net gpu power kind; do shot "$theme" false "sort-$s" "$s" false false; done
    shot "$theme" false sort-power-up power true false
    shot "$theme" false sort-kind-up kind true true
    shot "$theme" false search busy false true --find sound
done
grep -v "^qt.qpa" "$W/app.log" | sort | uniq -c | sort -rn | head -20 || true
ls "$OUT" | wc -l
