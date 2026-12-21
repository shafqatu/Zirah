#!/bin/sh
# Pictures of every state of the design, in the themes, without a screen:
# a keyring daemon on a private bus with the design's made-up items, and
# Passwords drawn offscreen (ZIRAH_SNAPSHOT). The keyring's prompt is played
# by zirah-passwords-tests (it answers with the test login password).
#   ninja zirah-keyring zirah-passwords zirah-passwords-tests
#   dbus-run-session -- sh src/passwords/tests/snapshots.sh BUILD_DIR OUT_DIR ["Frosted Glass …"] ["passkeys export …"]
set -eu
B="$1"
OUT="$2"
THEMES="${3:-Frosted Glass Unix_Classic Mono Gel Gray_Classic}"
ONLY="${4:-}"   # only these views ("passkeys export"), or all
W="$(mktemp -d /var/tmp/pwshots.XXXXXX)"
mkdir -p "$W/home" "$W/run" "$W/config/zirah" "$W/apphome" "$OUT"
chmod 700 "$W/run"

# The keyring's real five minutes (broker.h: 300 s), so the corner card says what people see;
# each shot's answer file renews it if a long run outlasts it.
env HOME="$W/home" XDG_RUNTIME_DIR="$W/run" ZIRAH_KEYRING_TEST=1 ZIRAH_KEYRING_KDF=fast ZIRAH_KEYRING_GRACE_SECONDS=300 \
    ZIRAH_KEYRING_PROMPTER="$B/passwords/zirah-passwords-tests" ZIRAH_TEST_ANSWERS="$W/answers" ZIRAH_TEST_PROMPT_LOG="$W/prompts.log" \
    "$B/keyring/zirah-keyring" --daemon &
DAEMON=$!
trap 'kill $DAEMON 2>/dev/null; rm -rf "$W"' EXIT
for i in $(seq 100); do busctl --address="$DBUS_SESSION_BUS_ADDRESS" status org.zirah.Keyring >/dev/null 2>&1 && break; sleep 0.05; done
printf 'login-pw' | env -i HOME="$W/home" XDG_RUNTIME_DIR="$W/run" ZIRAH_KEYRING_TEST=1 ZIRAH_KEYRING_TEST_AS_ROOT=1 "$B/keyring/zirah-keyring" --pam-helper unlock
# One answer for each passkey's Save sheet (ZIRAH_SEED_PASSKEYS: the board's three made-up passkeys)
printf 'password login-pw\n%.0s' 1 2 3 4 5 6 > "$W/answers"
ZIRAH_SEED_PASSKEYS=1 "$B/passwords/zirah-passwords-tests" --seed

shot() {   # theme name view extra-args…
    theme="$1"; name="$2"; shift 2
    if [ -n "$ONLY" ]; then case " $ONLY " in *" $name "*) ;; *) return 0 ;; esac; fi
    printf '{"theme":"%s"}\n' "$(echo "$theme" | tr _ ' ')" > "$W/config/zirah/shell.json"
    printf '[window]\nwidth=1260\nheight=840\nmaximized=false\n' > "$W/config/zirah/passwords.conf"
    echo "password login-pw" > "$W/answers"
    env HOME="$W/apphome" XDG_CONFIG_HOME="$W/config" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
        ZIRAH_SNAPSHOT="$OUT/$theme-$name.png" ZIRAH_SNAPSHOT_DELAY=2500 \
        "$B/passwords/zirah-passwords" "$@" 2>>"$W/app.log" || true
}

for theme in $THEMES; do
    shot "$theme" all --view all --select Gitforge
    shot "$theme" passkeys --view passkeys --select "Fieldnote Roastery"
    shot "$theme" codes --view codes --select Gitforge
    shot "$theme" security --view security --select "Riverfront Council"
    shot "$theme" deleted --view deleted
    shot "$theme" new --view new --fill
    shot "$theme" export --view export --fill
    shot "$theme" import --view import --fill
    shot "$theme" notes --view notes --select "Bike lock combination"
    shot "$theme" wifi --view wifi
    shot "$theme" shown --view all --select Gitforge --reveal
    shot "$theme" edit --view edit --select "Riverfront Council"
    shot "$theme" file --view export-file --fill
    shot "$theme" locked --view locked
done
grep -v "^qt.qpa\|propert" "$W/app.log" | sort | uniq -c | sort -rn | head -20 || true
echo "prompts shown: $(wc -l < "$W/prompts.log")"
ls "$OUT" | wc -l
