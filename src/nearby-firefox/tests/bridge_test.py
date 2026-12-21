#!/usr/bin/env python3
"""The Nearby Share bridge against a stand-in window, speaking Firefox's framing.

    python3 bridge_test.py BUILD_DIR     (run-bridge-tests.sh builds what it needs first)

The test starts its own session bus. The harness plays Firefox: the bridge is
its child, and the test build of the bridge is told (ZIRAH_NEARBY_TEST_PARENT)
to take this interpreter for Firefox. When the window isn't open the bridge
starts it from its desktop entry (a test one, pointing at the stand-in), with
systemd-run hidden so it starts on the test bus. Made-up addresses only.
Exits non-zero on any failure.
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time

BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
HERE = os.path.join(BUILD, "nearby-firefox")
BRIDGE = os.path.join(HERE, "zirah-nearby-bridge-test")
RELEASE = os.path.join(HERE, "zirah-nearby-bridge")
FAKE = os.path.join(HERE, "zirah-nearby-window-fake")
XPI = os.path.join(HERE, "zirah-nearby.xpi")
ADDON = "nearby@zirah"
PYTHON = os.path.realpath(sys.executable)

checks = failures = 0


def check(cond, what, detail=""):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print(f"FAIL {what}" + (f"\n     {detail}" if detail else ""), flush=True)
    return cond


tmp = tempfile.mkdtemp(prefix="nbfx-")
log = os.path.join(tmp, "window.log")
apps = os.path.join(tmp, "share", "applications")
bin_dir = os.path.join(tmp, "bin")
os.makedirs(apps)
os.makedirs(bin_dir)
with open(os.path.join(apps, "org.zirah.Nearby.desktop"), "w") as f:
    f.write(f"[Desktop Entry]\nType=Application\nName=Nearby Share\nExec={FAKE} {log}\n")
# No systemd-run here: the bridge falls back to starting the window itself, on the test bus
with open(os.path.join(bin_dir, "systemd-run"), "w") as f:
    f.write("#!/bin/sh\nexit 1\n")
os.chmod(os.path.join(bin_dir, "systemd-run"), 0o755)
with open(os.path.join(tmp, "bus.conf"), "w") as f:
    f.write(f"""<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:dir={tmp}</listen>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
""")
daemon = subprocess.Popen(["dbus-daemon", "--config-file", os.path.join(tmp, "bus.conf"), "--print-address", "--nofork"],
                          stdout=subprocess.PIPE, text=True)
address = daemon.stdout.readline().strip()
config = os.path.join(tmp, "config")
os.makedirs(os.path.join(config, "zirah"))
with open(os.path.join(config, "zirah", "shell.json"), "w") as f:
    json.dump({"theme": "Glass"}, f)
env = dict(os.environ, DBUS_SESSION_BUS_ADDRESS=address, XDG_DATA_DIRS=os.path.join(tmp, "share"),
           XDG_DATA_HOME=os.path.join(tmp, "nothing"), XDG_CONFIG_HOME=config, PATH=bin_dir + ":/usr/bin:/bin",
           ZIRAH_NEARBY_TEST_PARENT=PYTHON)
env.pop("XDG_ACTIVATION_TOKEN", None)


def frame(obj):
    data = json.dumps(obj).encode()
    return struct.pack("=I", len(data)) + data


def read_frame(stream, timeout=None):
    if timeout is not None:
        import select
        if not select.select([stream], [], [], timeout)[0]:
            return None
    head = stream.read(4)
    if len(head) != 4:
        return None
    return json.loads(stream.read(struct.unpack("=I", head)[0]))


def ask(message, program=BRIDGE, addon=ADDON, raw=None, timeout=30):
    """Start the bridge, write one message (with an id), read one answer, close the port."""
    if isinstance(message, dict):
        message = dict(message, id=7)
    p = subprocess.Popen([program, "/usr/lib/mozilla/native-messaging-hosts/org.zirah.nearby.json", addon],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    try:
        p.stdin.write(raw if raw is not None else frame(message))
        p.stdin.flush()
    except BrokenPipeError:
        pass   # refused before reading
    answer = read_frame(p.stdout)
    if isinstance(answer, dict) and isinstance(message, dict):
        check(answer.pop("id", None) == 7, "the answer carries the request's id", f"{answer}")
    try:
        p.stdin.close()
    except BrokenPipeError:
        pass
    try:
        p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()
    return answer, p.returncode


def composed():
    try:
        with open(log) as f:
            return [json.loads(line) for line in f if line.strip()]
    except FileNotFoundError:
        return []


try:
    # Wrong add-on, or not Firefox's child (the release build): refused before reading
    answer, rc = ask({"type": "send", "url": "https://example.com/"}, addon="other@example.com")
    check(answer is None and rc == 2, "another add-on is refused", f"{answer} {rc}")
    answer, rc = ask({"type": "send", "url": "https://example.com/"}, program=RELEASE)
    check(answer is None and rc == 2, "the release bridge runs only under Firefox", f"{answer} {rc}")

    # hello: the desktop's look, for the toolbar button
    answer, rc = ask({"type": "hello"})
    check(answer and answer.get("ok") is True and answer.get("look", {}).get("theme") == "Glass", "hello brings the theme", f"{answer}")

    # A port kept open hears a theme change (Mono: the button turns grey)
    p = subprocess.Popen([BRIDGE, "/usr/lib/mozilla/native-messaging-hosts/org.zirah.nearby.json", ADDON],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    p.stdin.write(frame({"type": "hello", "id": 1}))
    p.stdin.flush()
    first = read_frame(p.stdout)
    time.sleep(0.5)
    with open(os.path.join(config, "zirah", "shell.json"), "w") as f:
        json.dump({"theme": "Mono"}, f)
    event = read_frame(p.stdout, timeout=10)
    p.stdin.close()
    p.wait(timeout=10)
    check(first and first.get("id") == 1 and event == {"event": "theme", "look": dict(first["look"], theme="Mono")},
          "a theme change reaches the add-on", f"{first} {event}")

    # Addresses that aren't sent (nothing starts)
    for bad in ["file:///etc/passwd", "javascript:alert(1)", "https://alex:secret@example.com/", "ftp://example.com/x",
                "https://example.com/" + "a" * 9000, "", "not a link"]:
        answer, rc = ask({"type": "send", "url": bad, "title": "x"})
        check(answer == {"ok": False, "error": "Only web addresses (http or https) can be sent."}, f"refused: {bad[:40]!r}", f"{answer}")
    answer, rc = ask({"type": "other", "url": "https://example.com/"})
    check(answer and answer.get("ok") is False, "an unknown request is refused", f"{answer}")
    check(composed() == [], "nothing reached a window so far", f"{composed()}")

    # Window not open: the bridge starts it (from its desktop entry) and hands the link over
    answer, rc = ask({"type": "send", "url": "https://example.com/recipes/bread?x=1#top",
                      "title": "Bread\u0007 recipe \n for  Sam Lee"})
    check(answer == {"ok": True}, "sent while the window was closed", f"{answer} rc={rc}")
    got = composed()
    check(got == [{"text": "https://example.com/recipes/bread?x=1#top", "title": "Bread recipe for Sam Lee"}],
          "the window got the address and a one-line title", f"{got}")

    # Window open now: straight to it; a link from a page without a title
    answer, rc = ask({"type": "send", "url": "http://example.com/a%20b", "title": ""})
    check(answer == {"ok": True}, "sent to the open window", f"{answer}")
    got = composed()
    check(len(got) == 2 and got[1] == {"text": "http://example.com/a%20b", "title": ""}, "address encoded, no title", f"{got}")

    # A long title is cut to 300 characters
    answer, rc = ask({"type": "send", "url": "https://example.com/", "title": "T" * 1000})
    got = composed()
    check(answer == {"ok": True} and len(got[-1]["title"]) == 300, "long titles are cut", f"{answer} {len(got[-1]['title'])}")

    # Not JSON at all
    answer, rc = ask(None, raw=struct.pack("=I", 5) + b"hello")
    check(answer and answer.get("ok") is False, "garbage is answered with ok: false", f"{answer}")

    # The window was started for the first link: told so (its own sheet takes it)
    with open(os.path.join(tmp, "window.args")) as f:
        started = f.read().split()
    check(started == ["--page", "send", "--compose-next"], "the window was started for the link", f"{started}")

    # The add-on package
    import zipfile
    with zipfile.ZipFile(XPI) as z:
        names = sorted(z.namelist())
        manifest = json.loads(z.read("manifest.json"))
    check(names == ["background.js", "icons/nearby.svg", "look.js", "manifest.json"], "the .xpi holds the add-on", f"{names}")
    check(manifest["browser_specific_settings"]["gecko"]["id"] == ADDON, "the add-on's id")
    check(sorted(manifest["permissions"]) == ["activeTab", "menus", "nativeMessaging"], "only three permissions", f"{manifest['permissions']}")
finally:
    subprocess.run(["pkill", "-f", FAKE], check=False)
    daemon.terminate()
    daemon.wait()
    shutil.rmtree(tmp, ignore_errors=True)

print(f"{checks - failures}/{checks} checks passed", flush=True)
sys.exit(1 if failures else 0)
