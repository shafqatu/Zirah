#!/bin/sh
# Runs the keyring daemon under the same sandbox as data/zirah-keyring.service.in
# (a transient user unit with a socket, on a private session bus), then: the
# PAM helper's hand-off through the socket, libsecret store/lookup, and a real
# prompt (offscreen, snapshot) under MemoryDenyWriteExecute and the syscall
# filter. Needs a running user service manager (systemctl --user).
#   tests/sandbox-check.sh BUILD_DIR
set -eu
B="$1/keyring"
RT="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
W="$RT/krsb"
systemctl --user stop krsb.socket krsb.service 2>/dev/null || true
rm -rf "$W"
mkdir -p "$W/bin" "$W/home/.local/share/zirah/keyring" "$W/io" "$W/run"
chmod 700 "$W" "$W/run" "$W/home/.local/share/zirah/keyring"
cp "$B/zirah-keyring" "$B/zirah-keyring-prompt" "$B/zirah-keyring-ss-client" "$W/bin/"
dbus-daemon --session --address="unix:path=$W/bus" --fork --print-pid > "$W/bus.pid"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$W/bus"

systemd-run --user --unit=krsb --collect \
  --socket-property=ListenStream="$W/run/zirah-keyring/control" \
  --socket-property=SocketMode=0600 --socket-property=DirectoryMode=0700 \
  -p NoNewPrivileges=yes -p RestrictAddressFamilies=AF_UNIX -p RestrictNamespaces=yes \
  -p RestrictRealtime=yes -p RestrictSUIDSGID=yes -p LockPersonality=yes -p MemoryDenyWriteExecute=yes \
  -p SystemCallArchitectures=native -p SystemCallFilter=@system-service -p SystemCallErrorNumber=EPERM \
  -p KeyringMode=private -p UMask=0077 -p LimitCORE=0 -p LimitMEMLOCK=8M \
  --setenv=HOME="$W/home" --setenv=XDG_RUNTIME_DIR="$W/run" --setenv=DBUS_SESSION_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS" \
  --setenv=ZIRAH_KEYRING_TEST=1 --setenv=ZIRAH_KEYRING_KDF=fast \
  --setenv=ZIRAH_KEYRING_PROMPTER="$W/bin/zirah-keyring-prompt" \
  --setenv=QT_QPA_PLATFORM=offscreen --setenv=ZIRAH_SNAPSHOT="$W/io/prompt.png" --setenv=ZIRAH_SNAPSHOT_DELAY=1500 \
  "$W/bin/zirah-keyring" --daemon
sleep 0.5
echo "--- hand-off through the socket (starts the service)"
# The first connection starts the service (an empty password changes nothing);
# then the login's, through the test build's stand-in for PAM's root connection
printf '' | env -i HOME="$W/home" XDG_RUNTIME_DIR="$W/run" "$W/bin/zirah-keyring" --pam-helper unlock
printf 'login-pw' | env -i HOME="$W/home" XDG_RUNTIME_DIR="$W/run" ZIRAH_KEYRING_TEST=1 ZIRAH_KEYRING_TEST_AS_ROOT=1 \
    "$W/bin/zirah-keyring" --pam-helper unlock && echo "helper ok"
for i in $(seq 50); do busctl --user --address="$DBUS_SESSION_BUS_ADDRESS" status org.freedesktop.secrets >/dev/null 2>&1 && break; sleep 0.1; done
"$W/bin/zirah-keyring" --status | head -1
echo "--- libsecret"
"$W/bin/zirah-keyring-ss-client" store me@example.com password sandboxed
"$W/bin/zirah-keyring-ss-client" lookup me@example.com password
echo "--- a network socket is refused inside the service"
journalctl --user -u krsb.service --since=-1min --no-pager | grep -i "address family" || true
echo "--- a real prompt (offscreen) inside the sandbox"
"$W/bin/zirah-keyring-ss-client" lock
"$W/bin/zirah-keyring-ss-client" lookup me@example.com password || true
ls -la "$W/io/prompt.png" && echo "prompt rendered"
ls -la "$W/home/.local/share/zirah/keyring"
echo "--- the service's view"
systemctl --user show krsb.service -p ActiveState -p SubState -p NRestarts -p ExecMainStatus
journalctl --user -u krsb.service --since=-2min --no-pager | tail -15
systemctl --user stop krsb.socket krsb.service 2>/dev/null || true
kill "$(cat "$W/bus.pid")" 2>/dev/null || true
